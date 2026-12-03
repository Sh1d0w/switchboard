package core

import (
	"os"
	"testing"
)

// On a machine whose home is on LUKS (SB_EXPECT_ENCRYPTED=yes), the check says so; elsewhere
// it only has to answer.
func TestEncryptedVolume(t *testing.T) {
	home, _ := os.UserHomeDir()
	got := EncryptedVolume(home)
	if want := os.Getenv("SB_EXPECT_ENCRYPTED"); want != "" && got != want {
		t.Fatalf("encrypted volume: %q, want %q", got, want)
	}
	if got != "yes" && got != "no" && got != "unknown" {
		t.Fatalf("answer %q", got)
	}
	if v := EncryptedVolume("/proc"); v != "unknown" {
		t.Errorf("/proc: %q, want unknown (not a block device)", v)
	}
}
