package main

import (
	"bytes"
	"os"
	"path/filepath"
	"testing"

	"switchboard/internal/store"
)

// A key from a credential or command opens the data; after a restore of a backup sealed
// with another key, the restored data/vault.key is used instead (and said so); with neither
// opening it the server refuses to start.
func TestOpenVaultAfterRestore(t *testing.T) {
	dir := t.TempDir()
	db := filepath.Join(dir, "switchboard.db")
	restored := bytes.Repeat([]byte{1}, 32) // the backup's key, now in data/vault.key
	outside := bytes.Repeat([]byte{2}, 32)  // the credential's key
	st, err := store.Open(db)
	if err != nil {
		t.Fatal(err)
	}
	if err := st.UseVaultKey(restored); err != nil {
		t.Fatal(err)
	}
	if _, err := st.CreateProvider("p", "openai-compatible", "http://x/v1", "sk-sealed"); err != nil {
		t.Fatal(err)
	}
	st.Close()
	os.WriteFile(filepath.Join(dir, "vault.key"), restored, 0o600)

	open := func(key []byte) ([]byte, store.KeySource, error) {
		st, err := store.Open(db)
		if err != nil {
			t.Fatal(err)
		}
		defer st.Close()
		return openVault(st, dir, key, store.KeyCredential)
	}
	k, src, err := open(outside)
	if err != nil || src != store.KeyFile || !bytes.Equal(k, restored) {
		t.Fatalf("after a restore: %v %v", src, err)
	}
	if k, src, err := open(restored); err != nil || src != store.KeyCredential || !bytes.Equal(k, restored) {
		t.Fatalf("the same key in both places: %v %v", src, err)
	}
	os.WriteFile(filepath.Join(dir, "vault.key"), bytes.Repeat([]byte{3}, 32), 0o600)
	if _, _, err := open(outside); err == nil {
		t.Fatal("started with a key that opens nothing")
	}
	os.Remove(filepath.Join(dir, "vault.key"))
	if _, _, err := open(outside); err == nil {
		t.Fatal("started with a key that opens nothing (no file)")
	}
}
