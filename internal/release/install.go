package release

import (
	"fmt"
	"io"
	"os"
	"path/filepath"
)

// Install puts the program at src in place of dst, never half-written: it is copied beside dst
// (dst.new, mode 0755, synced), the current dst is kept beside it as dst.old (to go back by hand),
// then dst.new is renamed over dst and the directory synced. A running dst keeps running the
// old file until it restarts.
func Install(src, dst string) error {
	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer in.Close()
	if _, err := os.Stat(dst); err == nil {
		old, err := os.Open(dst)
		if err != nil {
			return err
		}
		err = writeFile(dst+".old", old, 0o755)
		old.Close()
		if err != nil {
			return fmt.Errorf("keeping the current %s: %v", filepath.Base(dst), err)
		}
	}
	return writeFile(dst, in, 0o755)
}

// writeFile writes r to path through path.new beside it, renamed over path once on disk.
func writeFile(path string, r io.Reader, mode os.FileMode) error {
	tmp := path + ".new"
	f, err := os.OpenFile(tmp, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, mode)
	if err != nil {
		return err
	}
	_, err = io.Copy(f, r)
	if err == nil {
		err = f.Chmod(mode) // (O_CREATE's mode passes through the umask; an existing .new keeps its own)
	}
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err == nil {
		err = os.Rename(tmp, path)
	}
	if err != nil {
		os.Remove(tmp)
		return err
	}
	syncDir(filepath.Dir(path))
	return nil
}

// writeTemp writes r to a new file in dir and returns its name (the caller renames it into
// place): two processes filling the same cache never share a temporary file.
func writeTemp(dir, pattern string, r io.Reader, mode os.FileMode) (string, error) {
	f, err := os.CreateTemp(dir, pattern)
	if err != nil {
		return "", err
	}
	_, err = io.Copy(f, r)
	if err == nil {
		err = f.Chmod(mode)
	}
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		os.Remove(f.Name())
		return "", err
	}
	return f.Name(), nil
}

func syncDir(dir string) {
	if d, err := os.Open(dir); err == nil {
		_ = d.Sync()
		d.Close()
	}
}
