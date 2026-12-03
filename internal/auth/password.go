package auth

import (
	"crypto/rand"
	"crypto/subtle"
	"encoding/base64"
	"fmt"
	"strings"
	"sync"
	"unicode/utf8"

	"golang.org/x/crypto/argon2"
)

// Passwords are stored as Argon2id hashes in the PHC string format, with the parameters in
// the string so they can be raised later without breaking stored hashes.

const (
	argonTime    = 3
	argonMemory  = 64 * 1024 // KiB
	argonThreads = 4
	argonKeyLen  = 32

	MinPasswordLen = 12
	maxPasswordLen = 256 // bytes: Argon2 takes any length; this bounds the work per request
)

// hashSlots bounds how many hashes run at once: each takes 64 MiB, and sign-in is reachable
// before anyone is known.
var hashSlots = make(chan struct{}, 2)

func argon(pw, salt []byte, t, m uint32, p uint8) []byte {
	hashSlots <- struct{}{}
	defer func() { <-hashSlots }()
	return argon2.IDKey(pw, salt, t, m, p, argonKeyLen)
}

// HashPassword hashes a password for storing.
func HashPassword(pw string) string {
	salt := make([]byte, 16)
	_, _ = rand.Read(salt)
	key := argon([]byte(pw), salt, argonTime, argonMemory, argonThreads)
	return fmt.Sprintf("$argon2id$v=%d$m=%d,t=%d,p=%d$%s$%s", argon2.Version, argonMemory, argonTime, argonThreads,
		b64.EncodeToString(salt), b64.EncodeToString(key))
}

var b64 = base64.RawStdEncoding

// dummyHash is checked against when there is no such user, so an unknown name takes as long
// as a wrong password. (Made on first use: it costs a hash.)
var dummyHash = sync.OnceValue(func() string { return HashPassword("not a password anyone has") })

// CheckPassword says whether pw matches hash. An empty hash (no such user, or no password
// set) never matches, and takes as long as a real check.
func CheckPassword(hash, pw string) bool {
	real := hash != "" && len(pw) <= maxPasswordLen
	if !real {
		hash, pw = dummyHash(), "x"
	}
	return verify(hash, pw) && real
}

func verify(hash, pw string) bool {
	var v int
	var m, t uint32
	var p uint8
	parts := strings.Split(hash, "$")
	if len(parts) != 6 || parts[1] != "argon2id" {
		return false
	}
	if _, err := fmt.Sscanf(parts[2], "v=%d", &v); err != nil || v != argon2.Version {
		return false
	}
	if _, err := fmt.Sscanf(parts[3], "m=%d,t=%d,p=%d", &m, &t, &p); err != nil || m == 0 || m > 1<<20 || t == 0 || t > 10 || p == 0 {
		return false
	}
	salt, err1 := b64.DecodeString(parts[4])
	want, err2 := b64.DecodeString(parts[5])
	if err1 != nil || err2 != nil || len(want) != argonKeyLen {
		return false
	}
	return subtle.ConstantTimeCompare(argon([]byte(pw), salt, t, m, p), want) == 1
}

// PasswordProblem says what's wrong with a new password ("" when it's fine).
func PasswordProblem(pw, name string) string {
	switch {
	case utf8.RuneCountInString(pw) < MinPasswordLen:
		return fmt.Sprintf("use at least %d characters", MinPasswordLen)
	case len(pw) > maxPasswordLen:
		return fmt.Sprintf("use at most %d bytes", maxPasswordLen)
	case strings.EqualFold(pw, name) || name != "" && strings.Contains(strings.ToLower(pw), strings.ToLower(name)) && len(name) >= 4:
		return "don't use your name in your password"
	case common(pw):
		return "that password is too common: choose another"
	}
	return ""
}

func common(pw string) bool {
	p := strings.ToLower(pw)
	for _, c := range commonPasswords {
		if p == c {
			return true
		}
	}
	// one character repeated, or a run like 123456789012
	if strings.Count(p, p[:1]) == len(p) || strings.Contains("01234567890123456789", p) || strings.Contains("abcdefghijklmnopqrstuvwxyz", p) || strings.Contains("qwertyuiopasdfghjklzxcvbnm", p) {
		return true
	}
	return false
}

// Common passwords of 12 characters or more (shorter ones are refused anyway).
var commonPasswords = []string{
	"123456789012", "1234567890123", "12345678910", "qwertyuiop123", "password1234", "password12345", "passwordpassword",
	"iloveyou1234", "qwerty123456", "1q2w3e4r5t6y", "1qaz2wsx3edc", "qwertyuiopasdfgh", "abc123abc123", "letmein12345",
	"welcome12345", "administrator", "admin1234567", "changeme1234", "football1234", "baseball1234", "starwars1234",
	"princess1234", "sunshine1234", "trustno1trustno1", "zaq12wsxcde3", "superman1234", "passw0rd1234", "p@ssw0rd1234",
	"p@ssword1234", "mypassword123", "switchboard1", "switchboard123", "correcthorsebatterystaple", "000000000000",
	"111111111111", "123123123123", "121212121212", "987654321098", "asdfghjkl123", "monkey123456", "dragon123456",
}
