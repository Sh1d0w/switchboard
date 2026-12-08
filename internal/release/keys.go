package release

import (
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"sync/atomic"
)

// The release keys this swbctl trusts: Ed25519 public keys, raw (32 bytes) in base64, as
// docs/RELEASING.md "Generating the keys" prints them. A release's manifest.json.sig must verify
// with one of them. There are always two from the first release on:
//
//   - current: the key in the repository secret SB_RELEASE_KEY, that signs releases;
//   - next: kept offline, trusted already, so a rotation needs no flag day;
//
// and after a rotation the old current one stays as retired, so `release fetch --version <old>`
// still verifies (RELEASING.md "Rotating the key"). A leaked key is deleted, not retired.
// Every listed key verifies; the status is what `swbctl version --json` shows.
var releaseKeys = []struct{ status, raw string }{
	// PLACEHOLDER, not a key. The real release keys don't exist yet: the owner generates them
	// (docs/RELEASING.md, "Generating the keys") and replaces this line with
	//   {"current", "<release-1.pub raw base64>"},
	//   {"next", "<release-2.pub raw base64>"},
	// Until then this swbctl trusts no key: every verification fails closed (ErrNoKeys), so it
	// downloads nothing, a release-build server installs no update, and the release job stops.
	{"placeholder", ""},
}

// testKey is a raw public key (base64) set at build time for a local dry run of the release
// steps, and nowhere else: go build -ldflags "-X <module>/internal/release.testKey=<base64>"
// (docs/RELEASING.md, "A dry run"). Such a build lists it as status "test" in `version --json`,
// and release.yml refuses a binary that does.
var testKey string

// Key is a release key this swbctl trusts.
type Key struct {
	ID     string            `json:"id"`     // KeyID: the first 16 hex characters of SHA-256 of the raw key
	Status string            `json:"status"` // current, next, retired or test
	Public ed25519.PublicKey `json:"-"`
}

// ErrNoKeys: this build trusts no release key (the placeholder only), so it verifies nothing.
var ErrNoKeys = errors.New("this swbctl has no release key built in (internal/release/keys.go holds only the placeholder " +
	"until the release keys are generated: docs/RELEASING.md), so it can't verify a release and refuses it")

// KeyID names a public key: the first 16 hex characters of the SHA-256 of its 32 raw bytes
// (the same as RELEASING.md's `openssl pkey … | tail -c 32 | sha256sum | cut -c1-16`).
func KeyID(pub ed25519.PublicKey) string {
	h := sha256.Sum256(pub)
	return hex.EncodeToString(h[:])[:16]
}

var trusted atomic.Pointer[[]Key]

// keyErr is what was wrong with a built-in key (a test fails on it; a binary skips the key).
var keyErr error

func init() {
	var keys []Key
	add := func(status, raw string) {
		b, err := base64.StdEncoding.DecodeString(raw)
		if err != nil || len(b) != ed25519.PublicKeySize || isZero(b) {
			keyErr = errors.Join(keyErr, fmt.Errorf("the %s release key %q isn't a raw Ed25519 public key in base64", status, raw))
			return
		}
		keys = append(keys, Key{ID: KeyID(b), Status: status, Public: ed25519.PublicKey(b)})
	}
	for _, k := range releaseKeys {
		if k.status != "placeholder" {
			add(k.status, k.raw)
		}
	}
	if testKey != "" {
		add("test", testKey)
	}
	trusted.Store(&keys)
}

func isZero(b []byte) bool {
	for _, c := range b {
		if c != 0 {
			return false
		}
	}
	return true
}

// Keys are the release keys this swbctl trusts (none: the placeholder only).
func Keys() []Key {
	return append([]Key{}, *trusted.Load()...) // (never nil: `version --json` says [])
}

// SetKeysForTest makes this process trust exactly pubs (status "test") until restore is called.
// For tests only: they sign with throwaway keys and never touch the built-in ones.
func SetKeysForTest(pubs ...ed25519.PublicKey) (restore func()) {
	keys := make([]Key, len(pubs))
	for i, p := range pubs {
		keys[i] = Key{ID: KeyID(p), Status: "test", Public: p}
	}
	old := trusted.Swap(&keys)
	return func() { trusted.Store(old) }
}
