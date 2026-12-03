package main

import (
	"bytes"
	"fmt"
	"log"
	"os"
	"path/filepath"

	"switchboard/internal/store"
)

// openVault opens the stored credentials with the vault key found (store.FindVaultKey).
// When it comes from a systemd credential or a command, data/vault.key should be gone; one
// that's there is either a copy of the same key, or the key of a backup restored here. The
// restored one opens the data and the configured one doesn't: the server then runs on the
// file and says what to do, rather than refusing to start after a restore.
func openVault(st *store.Store, data string, key []byte, src store.KeySource) ([]byte, store.KeySource, error) {
	file := filepath.Join(data, "vault.key")
	if src == store.KeyFile {
		return key, src, st.UseVaultKey(key)
	}
	onDisk, ferr := os.ReadFile(file)
	err := st.UseVaultKey(key)
	switch {
	case err == nil && ferr == nil && bytes.Equal(onDisk, key):
		log.Printf("the vault key comes from the %s, but a copy is still in %s: delete it", src, file)
	case err == nil && ferr == nil:
		log.Printf("%s isn't the vault key in use (from the %s), and nothing needs it: delete it", file, src)
	case err != nil && ferr == nil:
		if ferr := st.UseVaultKey(onDisk); ferr != nil {
			return nil, "", err
		}
		log.Printf("the vault key from the %s doesn't open this data, but %s does (a backup restored here?): running on the file. "+
			"Put that key in the %s, then delete the file", src, file, src)
		return onDisk, store.KeyFile, nil
	}
	if err != nil {
		return nil, "", fmt.Errorf("the vault key from the %s: %w", src, err)
	}
	return key, src, nil
}
