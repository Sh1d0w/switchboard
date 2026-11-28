package core

import (
	"crypto/sha256"
	"encoding/hex"
	"io/fs"
	"os"
	"path/filepath"
	"sort"

	"switchboard/images"
	"switchboard/runner"
)

// The runner and the base image's build context are compiled into the binary and written
// out at start, so a machine needs nothing but the binary.

// ProtocolVersion changes when the control plane and machines stop understanding each other.
const ProtocolVersion = 1

// Version identifies this build's runner, base image and protocol: a machine and its control
// plane must match.
var Version = func() string {
	h := sha256.New()
	h.Write([]byte{ProtocolVersion})
	for _, f := range []fs.FS{runner.Files, images.Files} {
		var names []string
		_ = fs.WalkDir(f, ".", func(p string, d fs.DirEntry, err error) error {
			if err == nil && !d.IsDir() {
				names = append(names, p)
			}
			return nil
		})
		sort.Strings(names)
		for _, n := range names {
			b, _ := fs.ReadFile(f, n)
			h.Write([]byte(n + "\x00"))
			h.Write(b)
		}
	}
	return hex.EncodeToString(h.Sum(nil))[:12]
}()

// WriteAssets writes the runner and images/ under dir (replacing older copies) and returns
// their paths.
func WriteAssets(dir string) (runnerDir, imagesDir string, err error) {
	runnerDir, imagesDir = filepath.Join(dir, "runner"), filepath.Join(dir, "images")
	for _, x := range []struct {
		src fs.FS
		dst string
	}{{runner.Files, runnerDir}, {images.Files, imagesDir}} {
		if err := os.RemoveAll(x.dst); err != nil {
			return "", "", err
		}
		err := fs.WalkDir(x.src, ".", func(p string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			out := filepath.Join(x.dst, p)
			if d.IsDir() {
				return os.MkdirAll(out, 0o755)
			}
			b, err := fs.ReadFile(x.src, p)
			if err != nil {
				return err
			}
			return os.WriteFile(out, b, 0o644)
		})
		if err != nil {
			return "", "", err
		}
	}
	return runnerDir, imagesDir, nil
}
