package store

import (
	"bytes"
	"context"
	"encoding/base64"
	"encoding/hex"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

// ---------- where the vault key comes from ----------

// The vault key seals every credential in the database. Kept beside the database (the
// default, data/vault.key), a copy of the data directory opens everything. Two ways keep it
// elsewhere, without a library for each kind of key store:
//
//   - a systemd credential: the unit loads it with LoadCredentialEncrypted=vault.key:…,
//     sealed to this computer's TPM2 (systemd-creds encrypt --with-key=tpm2), and the server
//     reads $CREDENTIALS_DIRECTORY/vault.key. The disk alone doesn't open it.
//   - a command (-vault-key-command) that prints the key: a cloud KMS's CLI, a vault agent,
//     anything that can hand over 32 bytes.
//
// The key is 32 bytes, given raw, hex or base64.

// KeySource is where the vault key came from: file, credential or command.
type KeySource string

const (
	KeyFile       KeySource = "file"
	KeyCredential KeySource = "credential"
	KeyCommand    KeySource = "command"
)

// credentialName is the systemd credential the unit passes the key as.
const credentialName = "vault.key"

// FindVaultKey loads the vault key: from the systemd credential when the unit passes one,
// else from command when it's given, else from the file (made on first start).
func FindVaultKey(file, command string) ([]byte, KeySource, error) {
	if dir := os.Getenv("CREDENTIALS_DIRECTORY"); dir != "" {
		path := filepath.Join(dir, credentialName)
		if b, err := os.ReadFile(path); err == nil {
			k, err := parseKey(b)
			if err != nil {
				return nil, "", fmt.Errorf("the vault key credential (%s): %w", path, err)
			}
			return k, KeyCredential, nil
		}
	}
	if command != "" {
		ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
		defer cancel()
		cmd := exec.CommandContext(ctx, "/bin/sh", "-c", command)
		var out, errb bytes.Buffer
		cmd.Stdout, cmd.Stderr = &out, &errb
		if err := cmd.Run(); err != nil {
			return nil, "", fmt.Errorf("-vault-key-command failed: %v: %s", err, strings.TrimSpace(errb.String()))
		}
		k, err := parseKey(out.Bytes())
		if err != nil {
			return nil, "", fmt.Errorf("-vault-key-command: %w", err)
		}
		return k, KeyCommand, nil
	}
	k, err := LoadVaultKey(file)
	return k, KeyFile, err
}

func parseKey(b []byte) ([]byte, error) {
	if len(b) == 32 {
		return b, nil
	}
	s := strings.TrimSpace(string(b))
	if k, err := hex.DecodeString(s); err == nil && len(k) == 32 {
		return k, nil
	}
	if k, err := base64.StdEncoding.DecodeString(s); err == nil && len(k) == 32 {
		return k, nil
	}
	return nil, fmt.Errorf("want a 32-byte key (raw, hex or base64), got %d bytes", len(b))
}
