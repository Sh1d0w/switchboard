package auth

import (
	"strings"
	"testing"
	"time"
)

func TestPassword(t *testing.T) {
	h := HashPassword("a long enough passphrase")
	if !strings.HasPrefix(h, "$argon2id$v=19$m=65536,t=3,p=4$") {
		t.Fatalf("hash %q", h)
	}
	if !CheckPassword(h, "a long enough passphrase") || CheckPassword(h, "a long enough passphrasf") {
		t.Fatal("check")
	}
	if CheckPassword("", "") || CheckPassword("", "anything") || CheckPassword("garbage", "x") {
		t.Fatal("an empty or broken hash matched")
	}
	if HashPassword("same") == HashPassword("same") {
		t.Fatal("no salt")
	}
	for pw, bad := range map[string]bool{"short": true, "password1234": true, "aaaaaaaaaaaaaa": true, "1234567890123": true,
		"mara-okafor-2026": true, "correct horse battery": false} {
		if got := PasswordProblem(pw, "mara-okafor") != ""; got != bad {
			t.Errorf("%q: refused %v, want %v (%s)", pw, got, bad, PasswordProblem(pw, "mara-okafor"))
		}
	}
}

func TestTOTP(t *testing.T) {
	// RFC 6238 test vector (SHA-1): secret "12345678901234567890", T=59 → 94287082 (8 digits)
	secret := b32.EncodeToString([]byte("12345678901234567890"))
	if got := totpAt([]byte("12345678901234567890"), 59/30); got != "287082" {
		t.Fatalf("totp %s", got)
	}
	now := time.Unix(59, 0)
	step, ok := CheckTOTP(secret, "287 082", now, 0)
	if !ok || step != 1 {
		t.Fatalf("valid code refused: %d %v", step, ok)
	}
	if _, ok := CheckTOTP(secret, "287082", now, step); ok {
		t.Fatal("a code was accepted twice")
	}
	if _, ok := CheckTOTP(secret, "287082", time.Unix(59+120, 0), 0); ok {
		t.Fatal("a code from four steps ago was accepted")
	}
	if !strings.HasPrefix(TOTPURI(NewTOTPSecret(), "mara", "Switchboard"), "otpauth://totp/Switchboard:mara?") {
		t.Fatal("uri")
	}
}

func TestTokensAndCodes(t *testing.T) {
	tok, h := NewToken(SessionPrefix)
	if !strings.HasPrefix(tok, "sbs_") || HashToken(tok) != h || len(tok) < 40 {
		t.Fatalf("token %q", tok)
	}
	c := NewSetupCode()
	if len(c) != 19 || strings.Count(c, "-") != 3 {
		t.Fatalf("setup code %q", c)
	}
	if !SameCode(c, strings.ToLower(strings.ReplaceAll(c, "-", " "))) || SameCode(c, NewSetupCode()) || SameCode("", "") {
		t.Fatal("code compare")
	}
}
