package auth

import (
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/base64"
	"encoding/hex"
	"strings"
)

// Every credential is an opaque random token. Only its SHA-256 is stored, so a copy of the
// database holds nothing that signs anyone in.

const (
	SessionPrefix = "sbs_" // an app's session
	TokenPrefix   = "sbp_" // a personal access token (sbctl, scripts)
	InvitePrefix  = "sbi_" // an invitation, or a password reset
)

// NewToken makes a token with a prefix, and its hash for storing.
func NewToken(prefix string) (token, hash string) {
	b := make([]byte, 32)
	_, _ = rand.Read(b)
	token = prefix + base64.RawURLEncoding.EncodeToString(b)
	return token, HashToken(token)
}

// HashToken is what's stored for a token.
func HashToken(token string) string {
	h := sha256.Sum256([]byte(token))
	return hex.EncodeToString(h[:])
}

// Setup codes are typed by people: 16 characters from an alphabet without look-alikes
// (Crockford's base32), shown in groups of four.
const codeAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

// NewSetupCode makes a one-time setup code, e.g. K7QM-4XR2-9TPA-H3VD (80 bits).
func NewSetupCode() string {
	b := make([]byte, 16)
	_, _ = rand.Read(b)
	var sb strings.Builder
	for i, c := range b {
		if i > 0 && i%4 == 0 {
			sb.WriteByte('-')
		}
		sb.WriteByte(codeAlphabet[int(c)%32])
	}
	return sb.String()
}

// NormalizeCode reads a code as typed: case, spaces and dashes don't matter, and the
// letters people mistake for digits count as those digits.
func NormalizeCode(c string) string {
	c = strings.ToUpper(c)
	c = strings.NewReplacer("-", "", " ", "", "O", "0", "I", "1", "L", "1").Replace(c)
	return c
}

// SameCode compares two codes as typed, in constant time.
func SameCode(a, b string) bool {
	x, y := NormalizeCode(a), NormalizeCode(b)
	return len(x) > 0 && subtle.ConstantTimeCompare([]byte(x), []byte(y)) == 1
}
