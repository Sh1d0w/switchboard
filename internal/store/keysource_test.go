package store

import (
	"bytes"
	"encoding/base64"
	"encoding/hex"
	"os"
	"path/filepath"
	"testing"
)

// The vault key comes from a systemd credential first, then a command, then the file; each
// gives 32 bytes, raw, hex or base64, and anything else is refused.
func TestFindVaultKey(t *testing.T) {
	dir := t.TempDir()
	file := filepath.Join(dir, "vault.key")
	key := bytes.Repeat([]byte{7}, 32)

	t.Setenv("CREDENTIALS_DIRECTORY", "")
	k, src, err := FindVaultKey(file, "")
	if err != nil || src != KeyFile || len(k) != 32 {
		t.Fatalf("file: %v %v", src, err)
	}
	k, src, err = FindVaultKey(file, "printf %s "+hex.EncodeToString(key))
	if err != nil || src != KeyCommand || !bytes.Equal(k, key) {
		t.Fatalf("command (hex): %v %v", src, err)
	}
	if _, _, err := FindVaultKey(file, "echo too-short"); err == nil {
		t.Fatal("a short key from the command was taken")
	}
	if _, _, err := FindVaultKey(file, "exit 3"); err == nil {
		t.Fatal("a failing command was ignored")
	}
	creds := t.TempDir()
	if err := os.WriteFile(filepath.Join(creds, "vault.key"), []byte(base64.StdEncoding.EncodeToString(key)+"\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	t.Setenv("CREDENTIALS_DIRECTORY", creds)
	k, src, err = FindVaultKey(file, "exit 3") // (the credential wins: the command isn't run)
	if err != nil || src != KeyCredential || !bytes.Equal(k, key) {
		t.Fatalf("credential (base64): %v %v", src, err)
	}
}
