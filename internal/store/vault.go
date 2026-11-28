package store

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/rand"
	"encoding/base64"
	"errors"
	"fmt"
	"os"
	"strings"
)

// Credentials (provider keys, project secrets, Git connection secrets) are stored encrypted
// with AES-256-GCM under a key kept in its own file beside the database, so a copy of the
// database alone (a backup, a synced folder) reveals none of them. Each value is bound to
// its column, so values can't be swapped between places.

const sealedPrefix = "enc1:"

// LoadVaultKey reads the key file, creating it (owner-only) on first use.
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
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return nil, err
	}
	if _, err := f.Write(b); err != nil {
		f.Close()
		return nil, err
	}
	return b, f.Close()
}

// UseVaultKey turns on encryption and encrypts any values still stored in the clear.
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
	// Deleted and replaced values are overwritten on disk from now on.
	if _, err := s.db.Exec(`PRAGMA secure_delete=ON`); err != nil {
		return err
	}
	sealed := 0
	for _, c := range []struct{ table, col string }{{"providers", "api_key"}, {"secrets", "value"}, {"connections", "secret"}} {
		n, err := s.sealColumn(c.table, c.col)
		if err != nil {
			return fmt.Errorf("encrypting %s.%s: %w", c.table, c.col, err)
		}
		sealed += n
	}
	if sealed > 0 { // rewrite the file, so the old clear values are gone from it and its log
		if _, err := s.db.Exec(`PRAGMA wal_checkpoint(TRUNCATE)`); err != nil {
			return err
		}
		if _, err := s.db.Exec(`VACUUM`); err != nil {
			return err
		}
	}
	return nil
}

func (s *Store) sealColumn(table, col string) (int, error) {
	rows, err := s.db.Query(`SELECT rowid, ` + col + ` FROM ` + table + ` WHERE ` + col + ` != '' AND ` + col + ` NOT LIKE '` + sealedPrefix + `%'`)
	if err != nil {
		return 0, err
	}
	type plain struct {
		rowid int64
		v     string
	}
	var todo []plain
	for rows.Next() {
		var p plain
		if err := rows.Scan(&p.rowid, &p.v); err != nil {
			rows.Close()
			return 0, err
		}
		todo = append(todo, p)
	}
	rows.Close()
	for _, p := range todo {
		if _, err := s.db.Exec(`UPDATE `+table+` SET `+col+`=? WHERE rowid=?`, s.seal(table+"."+col, p.v), p.rowid); err != nil {
			return 0, err
		}
	}
	return len(todo), nil
}

// seal encrypts a value for a column ("table.col"); empty stays empty. Without a key (tests)
// values are stored as they are.
func (s *Store) seal(where, v string) string {
	if s.aead == nil || v == "" {
		return v
	}
	nonce := make([]byte, s.aead.NonceSize())
	_, _ = rand.Read(nonce)
	return sealedPrefix + base64.StdEncoding.EncodeToString(s.aead.Seal(nonce, nonce, []byte(v), []byte(where)))
}

func (s *Store) unseal(where, v string) (string, error) {
	enc, ok := strings.CutPrefix(v, sealedPrefix)
	if !ok {
		return v, nil // stored before encryption (encrypted on the next start)
	}
	if s.aead == nil {
		return "", fmt.Errorf("%s is encrypted but the vault key isn't loaded", where)
	}
	b, err := base64.StdEncoding.DecodeString(enc)
	if err != nil || len(b) < s.aead.NonceSize() {
		return "", fmt.Errorf("%s: damaged encrypted value", where)
	}
	out, err := s.aead.Open(nil, b[:s.aead.NonceSize()], b[s.aead.NonceSize():], []byte(where))
	if err != nil {
		return "", fmt.Errorf("%s: can't decrypt (wrong vault key?)", where)
	}
	return string(out), nil
}
