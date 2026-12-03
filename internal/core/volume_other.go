//go:build !linux

package core

// EncryptedVolume can't tell on this system.
func EncryptedVolume(string) string { return "unknown" }
