package setup

import (
	"debug/elf"

	"switchboard/internal/release"
)

// elfArch is the CPU a Linux program is built for (amd64, arm64), "" when it isn't one.
func elfArch(path string) string {
	f, err := elf.Open(path)
	if err != nil {
		return ""
	}
	defer f.Close()
	switch f.Machine {
	case elf.EM_X86_64:
		return "amd64"
	case elf.EM_AARCH64:
		return "arm64"
	}
	return f.Machine.String()
}

// newer reports whether version a is newer than b (unordered versions: no).
func newer(a, b string) bool {
	c, ok := release.Compare(a, b)
	return ok && c > 0
}
