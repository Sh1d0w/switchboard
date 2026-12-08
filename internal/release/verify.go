package release

import (
	"bytes"
	"crypto/ed25519"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"encoding/pem"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"
)

// A release is trusted through one signature: manifest.json.sig, one line holding the base64 of
// the 64-byte Ed25519 signature of manifest.json's exact bytes (pure Ed25519, what
// `openssl pkeyutl -sign -rawin` makes). The manifest holds every other file's SHA-256 and size.
// Only the Go standard library is used.

// errBadSignature is a signature no trusted key made.
var errBadSignature = errors.New("the release's signature doesn't verify with any release key this swbctl trusts: " +
	"the files were changed, or signed with another key")

// verifySignature checks sigFile (manifest.json.sig's content) over manifest with the known
// keys, and says which key made it. Not exported: whether that key may vouch for the release
// depends on the manifest's version (Key.allows), so every caller goes through Verify.
func verifySignature(manifest, sigFile []byte) (Key, error) {
	keys := *trusted.Load()
	if len(keys) == 0 {
		return Key{}, ErrNoKeys
	}
	sig, err := base64.StdEncoding.DecodeString(strings.TrimSpace(string(sigFile)))
	if err != nil || len(sig) != ed25519.SignatureSize {
		return Key{}, fmt.Errorf("manifest.json.sig isn't an Ed25519 signature (one line of base64, 64 bytes)")
	}
	for _, k := range keys {
		if ed25519.Verify(k.Public, manifest, sig) {
			return k, nil
		}
	}
	return Key{}, errBadSignature
}

// Verify checks a release's signature, reads its manifest, and checks the key that signed it
// may vouch for that version (a next key: never; a retired one: up to its max).
func Verify(manifest, sigFile []byte) (*Manifest, Key, error) {
	k, err := verifySignature(manifest, sigFile)
	if err != nil {
		return nil, Key{}, err
	}
	m, err := ParseManifest(manifest)
	if err != nil {
		return nil, Key{}, err
	}
	if err := k.allows(m.Version); err != nil {
		return nil, Key{}, err
	}
	return m, k, nil
}

// FileSHA256 is a file's SHA-256 (hex) and size.
func FileSHA256(path string) (string, int64, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", 0, err
	}
	defer f.Close()
	h := sha256.New()
	n, err := io.Copy(h, f)
	if err != nil {
		return "", 0, err
	}
	return hex.EncodeToString(h.Sum(nil)), n, nil
}

// CheckFile says whether the file at path is the manifest's asset name, byte for byte.
func (m *Manifest) CheckFile(name, path string) error {
	a, ok := m.Assets[name]
	if !ok {
		return fmt.Errorf("release %s has no file %s", m.Version, name)
	}
	sum, size, err := FileSHA256(path)
	if err != nil {
		return err
	}
	if size != a.Size || sum != a.SHA256 {
		return fmt.Errorf("%s isn't release %s's %s (its SHA-256 or size differs from the signed manifest)", path, m.Version, name)
	}
	return nil
}

// ---- the update signature: what PUT /server/update/swbctl.sig carries ----

// UpdateSigName is the upload's name, and the file `swbctl release fetch` writes it as.
const UpdateSigName = "swbctl.sig"

// updateSig is the body of PUT /server/update/swbctl.sig: the release's manifest.json, its
// bytes verbatim in base64 (the signature is over them), and manifest.json.sig's line.
type updateSig struct {
	Manifest  string `json:"manifest"`
	Signature string `json:"signature"`
}

// MaxUpdateSig bounds an uploaded swbctl.sig.
const MaxUpdateSig = 1 << 20

// MarshalUpdateSig makes the swbctl.sig upload from a release's manifest.json and
// manifest.json.sig.
func MarshalUpdateSig(manifest, sigFile []byte) []byte {
	b, _ := json.Marshal(updateSig{base64.StdEncoding.EncodeToString(manifest), strings.TrimSpace(string(sigFile))})
	return append(b, '\n')
}

// UnmarshalUpdateSig reads a swbctl.sig upload back into manifest.json and manifest.json.sig.
func UnmarshalUpdateSig(b []byte) (manifest, sigFile []byte, err error) {
	var u updateSig
	d := json.NewDecoder(bytes.NewReader(b))
	if err := d.Decode(&u); err != nil || u.Manifest == "" || u.Signature == "" {
		return nil, nil, fmt.Errorf("swbctl.sig isn't a release's manifest and signature ({\"manifest\": <base64>, \"signature\": <manifest.json.sig>})")
	}
	manifest, err = base64.StdEncoding.DecodeString(u.Manifest)
	if err != nil {
		return nil, nil, fmt.Errorf("swbctl.sig's manifest isn't base64")
	}
	return manifest, []byte(u.Signature), nil
}

// CheckUpdate is the server's check of an uploaded update (internal/api/update.go), before the
// upload is run: a server that is itself a release build (IsRelease(serverBuild)) installs only a
// binary listed for its arch in a release manifest signed by a trusted key, of the version asked
// for; sigUpload is the swbctl.sig upload (nil: none came). A development server takes any
// upload, as before the releases (docs/site/concepts/access-decisions.md). Any signed release
// installs, an older one too: the client chose the version.
func CheckUpdate(serverBuild, staged, version, arch string, sigUpload []byte) error {
	if !IsRelease(serverBuild) {
		return nil
	}
	if sigUpload == nil {
		return fmt.Errorf("this server is a release build (%s), so it installs only a signed release: upload the release's "+
			"manifest and signature too (PUT /server/update/swbctl.sig, which `swbctl release fetch` writes); "+
			"`swbctl server update` does it all", serverBuild)
	}
	manifest, sig, err := UnmarshalUpdateSig(sigUpload)
	if err != nil {
		return err
	}
	m, _, err := Verify(manifest, sig)
	if err != nil {
		return err
	}
	if m.Version != version {
		return fmt.Errorf("the signed manifest is release %s, not %s", m.Version, version)
	}
	if err := m.CheckFile(BinaryAsset(arch), staged); err != nil {
		return fmt.Errorf("the uploaded swbctl isn't release %s's for linux/%s (its SHA-256 or size differs from the signed manifest)", version, arch)
	}
	return nil
}

// ---- signing (the release job only) ----

// errBadKey never quotes the key: nothing of it reaches a log.
var errBadKey = errors.New("SB_RELEASE_KEY isn't an Ed25519 private key (a PKCS#8 PEM, \"-----BEGIN PRIVATE KEY-----\", " +
	"or the base64 of its 32-byte seed or 64-byte private key)")

// ParsePrivateKey reads the release key as the secret SB_RELEASE_KEY holds it: the PEM (PKCS#8)
// that `openssl genpkey -algorithm ed25519` writes, or raw in base64 (the 32-byte seed, or
// Go's 64-byte seed+public form). Errors never quote it.
func ParsePrivateKey(b []byte) (ed25519.PrivateKey, error) {
	b = bytes.TrimSpace(b)
	if bytes.HasPrefix(b, []byte("-----BEGIN")) {
		block, rest := pem.Decode(b)
		if block == nil || block.Type != "PRIVATE KEY" || len(bytes.TrimSpace(rest)) != 0 {
			return nil, errBadKey
		}
		k, err := x509.ParsePKCS8PrivateKey(block.Bytes)
		if err != nil {
			return nil, errBadKey
		}
		priv, ok := k.(ed25519.PrivateKey)
		if !ok {
			return nil, errBadKey
		}
		return priv, nil
	}
	raw, err := base64.StdEncoding.DecodeString(string(b))
	if err != nil {
		return nil, errBadKey
	}
	defer clear(raw)
	switch len(raw) {
	case ed25519.SeedSize:
		return ed25519.NewKeyFromSeed(raw), nil
	case ed25519.PrivateKeySize:
		priv := ed25519.NewKeyFromSeed(raw[:ed25519.SeedSize])
		if !bytes.Equal(priv[ed25519.SeedSize:], raw[ed25519.SeedSize:]) {
			return nil, errBadKey // the public half doesn't belong to the seed
		}
		return priv, nil
	}
	return nil, errBadKey
}

// Sign signs a manifest.json with the release key and returns manifest.json.sig's line (without
// the newline). It refuses a manifest that doesn't read as one, a key this build doesn't know,
// and any key but the current one (a next or retired key's signature wouldn't be accepted; a
// dry-run build's test key may sign, and release.yml refuses a build that has one).
func Sign(priv ed25519.PrivateKey, manifest []byte) (sigLine string, k Key, err error) {
	if _, err := ParseManifest(manifest); err != nil {
		return "", Key{}, err
	}
	pub := priv.Public().(ed25519.PublicKey)
	keys := *trusted.Load()
	if len(keys) == 0 {
		return "", Key{}, ErrNoKeys
	}
	for _, t := range keys {
		if t.Public.Equal(pub) {
			k = t
		}
	}
	if k.ID == "" {
		ids := make([]string, len(keys))
		for i, t := range keys {
			ids[i] = t.ID + " (" + t.Status + ")"
		}
		return "", Key{}, fmt.Errorf("the key in SB_RELEASE_KEY (id %s) isn't one this swbctl trusts (%s): a release signed with it "+
			"couldn't be verified; the secret and internal/release/keys.go must hold the same key", KeyID(pub), strings.Join(ids, ", "))
	}
	if k.Status != StatusCurrent && k.Status != StatusTest {
		return "", Key{}, fmt.Errorf("the key in SB_RELEASE_KEY (id %s) is this swbctl's %s release key: only the current one signs "+
			"(RELEASING.md, \"Rotating the key\")", k.ID, k.Status)
	}
	return base64.StdEncoding.EncodeToString(ed25519.Sign(priv, manifest)), k, nil
}
