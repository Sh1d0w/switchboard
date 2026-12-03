package store

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/rand"
	"crypto/sha256"
	"database/sql"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

// Credentials (provider keys, project secrets, Git connection secrets) are stored encrypted
// with AES-256-GCM under a key kept in its own file beside the database, so a copy of the
// database alone (a backup, a synced folder) reveals none of them. Each value is bound to
// its column and its row ("secrets.value/<project>/<name>"), so values can't be swapped
// between places, nor one project's secret moved into another's row. A value also names the
// key that sealed it (enc2:<key id>:…), so a key that doesn't fit says so.
//
// enc1 (bound to the column only) is still read, and rewritten as enc2 when the key loads.

const (
	sealedPrefix = "enc2:"
	legacyPrefix = "enc1:"
)

// LoadVaultKey reads the key file, creating it (owner-only, written atomically) when there
// is none yet.
func LoadVaultKey(path string) ([]byte, error) {
	b, err := os.ReadFile(path)
	if err == nil {
		if len(b) != 32 {
			return nil, fmt.Errorf("vault key %s is damaged (want 32 bytes, got %d)", path, len(b))
		}
		return b, nil
	}
	if !errors.Is(err, os.ErrNotExist) {
		return nil, err
	}
	b = make([]byte, 32)
	if _, err := rand.Read(b); err != nil {
		return nil, err
	}
	tmp, err := os.CreateTemp(filepath.Dir(path), ".vault-key-*")
	if err != nil {
		return nil, err
	}
	defer os.Remove(tmp.Name())
	if _, err := tmp.Write(b); err != nil {
		tmp.Close()
		return nil, err
	}
	if err := tmp.Sync(); err != nil {
		tmp.Close()
		return nil, err
	}
	if err := tmp.Close(); err != nil {
		return nil, err
	}
	// Link, not rename: never replaces a key file that appeared meanwhile.
	if err := os.Link(tmp.Name(), path); err != nil {
		return nil, err
	}
	return b, nil
}

// UseVaultKey turns on encryption and encrypts any values still stored in the clear. It
// refuses a key that can't open what is already encrypted (a lost or swapped vault.key),
// rather than run with credentials nobody can read.
func (s *Store) UseVaultKey(key []byte) error {
	block, err := aes.NewCipher(key)
	if err != nil {
		return err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return err
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	s.aead = gcm
	sum := sha256.Sum256(key)
	s.keyID = hex.EncodeToString(sum[:4])
	for _, c := range sealedColumns {
		var row, v string
		err := s.db.QueryRow(`SELECT `+c.key+`, `+c.col+` FROM `+c.table+` WHERE `+c.col+` LIKE 'enc_:%' LIMIT 1`).Scan(&row, &v)
		if errors.Is(err, sql.ErrNoRows) {
			continue
		}
		if err != nil {
			return err
		}
		if _, err := s.unseal(c.table+"."+c.col+"/"+row, v); err != nil {
			s.aead = nil
			return fmt.Errorf("vault.key doesn't open the stored credentials (was it replaced or lost? restore it from a backup): %v", err)
		}
	}
	// Anything to encrypt? Then the file needs rewriting afterwards, even after a crash.
	for _, c := range sealedColumns {
		var n int
		if err := s.db.QueryRow(`SELECT COUNT(*) FROM ` + c.table + ` WHERE ` + c.col + ` != '' AND ` + c.col + ` NOT LIKE 'enc_:%'`).Scan(&n); err != nil {
			return err
		}
		if n > 0 {
			if _, err := s.db.Exec(`INSERT INTO settings(key,value) VALUES('vault_scrubbed','0') ON CONFLICT(key) DO UPDATE SET value='0'`); err != nil {
				return err
			}
			break
		}
	}
	sealed := 0
	for _, c := range sealedColumns {
		n, err := s.sealColumn(c.table, c.col, c.key)
		if err != nil {
			return fmt.Errorf("encrypting %s.%s: %w", c.table, c.col, err)
		}
		sealed += n
	}
	// Rewrite the file once values were encrypted, so the old clear ones are gone from it
	// and its log; a crash before that finished is caught on the next start.
	var scrubbed string
	_ = s.db.QueryRow(`SELECT value FROM settings WHERE key='vault_scrubbed'`).Scan(&scrubbed)
	if sealed > 0 || scrubbed != "1" {
		if _, err := s.db.Exec(`PRAGMA wal_checkpoint(TRUNCATE)`); err != nil {
			return err
		}
		if _, err := s.db.Exec(`VACUUM`); err != nil {
			return err
		}
		if _, err := s.db.Exec(`PRAGMA wal_checkpoint(TRUNCATE)`); err != nil { // the rewritten pages, into the file
			return err
		}
		if _, err := s.db.Exec(`INSERT INTO settings(key,value) VALUES('vault_scrubbed','1') ON CONFLICT(key) DO UPDATE SET value='1'`); err != nil {
			return err
		}
	}
	return nil
}

// The sealed columns, with what names their row (its primary key, which never changes).
var sealedColumns = []struct{ table, col, key string }{{"providers", "api_key", "id"}, {"secrets", "value", "project_id || '/' || name"},
	{"connections", "secret", "id"}, {"mcp_servers", "client", "id"}, {"mcp_servers", "credential", "id"},
	{"sso_config", "client_secret", "id"}, {"user_sso", "refresh", "user_id"}}

// sealColumn seals what a column still holds in the clear or as enc1, as enc2.
func (s *Store) sealColumn(table, col, key string) (int, error) {
	rows, err := s.db.Query(`SELECT rowid, ` + key + `, ` + col + ` FROM ` + table + ` WHERE ` + col + ` != '' AND ` + col + ` NOT LIKE '` + sealedPrefix + `%'`)
	if err != nil {
		return 0, err
	}
	type plain struct {
		rowid  int64
		row, v string
	}
	var todo []plain
	for rows.Next() {
		var p plain
		if err := rows.Scan(&p.rowid, &p.row, &p.v); err != nil {
			rows.Close()
			return 0, err
		}
		todo = append(todo, p)
	}
	rows.Close()
	for _, p := range todo {
		where := table + "." + col + "/" + p.row
		v, err := s.unseal(where, p.v)
		if err != nil {
			return 0, err
		}
		if _, err := s.db.Exec(`UPDATE `+table+` SET `+col+`=? WHERE rowid=?`, s.seal(where, v), p.rowid); err != nil {
			return 0, err
		}
	}
	return len(todo), nil
}

// seal encrypts a value for its place: "table.col/<primary key>" (a setting: "settings.<key>",
// which names its row already). Empty stays empty. Without a key (tests) values are stored as
// they are.
func (s *Store) seal(where, v string) string {
	if s.aead == nil || v == "" {
		return v
	}
	nonce := make([]byte, s.aead.NonceSize())
	_, _ = rand.Read(nonce)
	return sealedPrefix + s.keyID + ":" + base64.StdEncoding.EncodeToString(s.aead.Seal(nonce, nonce, []byte(v), []byte(where)))
}

func (s *Store) unseal(where, v string) (string, error) {
	enc, aad := "", where
	if rest, ok := strings.CutPrefix(v, sealedPrefix); ok {
		kid, body, ok := strings.Cut(rest, ":")
		if !ok {
			return "", fmt.Errorf("%s: damaged encrypted value", where)
		}
		if s.aead != nil && kid != s.keyID {
			return "", fmt.Errorf("%s: sealed with another vault key (%s, this one is %s)", where, kid, s.keyID)
		}
		enc = body
	} else if rest, ok := strings.CutPrefix(v, legacyPrefix); ok {
		enc = rest
		aad, _, _ = strings.Cut(where, "/") // enc1 was bound to the column only
	} else {
		return v, nil // stored before encryption (encrypted on the next start)
	}
	if s.aead == nil {
		return "", fmt.Errorf("%s is encrypted but the vault key isn't loaded", where)
	}
	b, err := base64.StdEncoding.DecodeString(enc)
	if err != nil || len(b) < s.aead.NonceSize() {
		return "", fmt.Errorf("%s: damaged encrypted value", where)
	}
	out, err := s.aead.Open(nil, b[:s.aead.NonceSize()], b[s.aead.NonceSize():], []byte(aad))
	if err != nil {
		return "", fmt.Errorf("%s: can't decrypt (wrong vault key, or moved from another row?)", where)
	}
	return string(out), nil
}

// SealedSetting reads a setting stored encrypted with SetSealedSetting ("" when unset).
func (s *Store) SealedSetting(key string) (string, error) {
	v := s.Setting(key)
	if v == "" {
		return "", nil
	}
	return s.unseal("settings."+key, v)
}

// SetSealedSetting stores a credential among the settings, encrypted like the other secrets
// and bound to its key; "" removes it.
func (s *Store) SetSealedSetting(key, value string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if value == "" {
		_, err := s.db.Exec(`DELETE FROM settings WHERE key=?`, key)
		return err
	}
	_, err := s.db.Exec(`INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value`, key, s.seal("settings."+key, value))
	return err
}
