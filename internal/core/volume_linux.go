package core

import (
	"bufio"
	"os"
	"path/filepath"
	"strings"
)

// EncryptedVolume says whether a directory is on a dm-crypt (LUKS) volume, directly or
// under LVM: "yes"; "no" for a block device without it; "unknown" for anything else (tmpfs,
// overlay, ZFS, a network file system), whose encryption this can't see. fscrypt isn't seen
// either: a disk with it says "no".
func EncryptedVolume(dir string) string {
	dir, err := filepath.EvalSymlinks(dir)
	if err != nil {
		return "unknown"
	}
	f, err := os.Open("/proc/self/mountinfo")
	if err != nil {
		return "unknown"
	}
	defer f.Close()
	best, dev, source := "", "", ""
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		// id parent major:minor root mountpoint options ... - fstype source superopts
		line := sc.Text()
		fields := strings.Fields(line)
		if len(fields) < 5 {
			continue
		}
		mp := unescapeMount(fields[4])
		if (dir == mp || strings.HasPrefix(dir, strings.TrimSuffix(mp, "/")+"/")) && len(mp) >= len(best) {
			best, dev, source = mp, fields[2], ""
			if _, after, ok := strings.Cut(line, " - "); ok {
				if f := strings.Fields(after); len(f) >= 2 {
					source = unescapeMount(f[1])
				}
			}
		}
	}
	if dev == "" {
		return "unknown"
	}
	// the source device (btrfs and others report a virtual device number), else the number
	block := ""
	if strings.HasPrefix(source, "/dev/") {
		if d, err := filepath.EvalSymlinks(source); err == nil {
			block, _ = filepath.EvalSymlinks("/sys/class/block/" + filepath.Base(d))
		}
	}
	if block == "" {
		var err error
		if block, err = filepath.EvalSymlinks("/sys/dev/block/" + dev); err != nil {
			return "unknown" // (not a block device)
		}
	}
	if crypted(block, 0) {
		return "yes"
	}
	return "no"
}

// crypted: a device-mapper device that is dm-crypt, or sits on one (LVM on LUKS).
func crypted(block string, depth int) bool {
	if depth > 8 {
		return false
	}
	if uuid, err := os.ReadFile(filepath.Join(block, "dm", "uuid")); err == nil && strings.HasPrefix(string(uuid), "CRYPT-") {
		return true
	}
	slaves, _ := os.ReadDir(filepath.Join(block, "slaves"))
	for _, s := range slaves {
		if p, err := filepath.EvalSymlinks(filepath.Join(block, "slaves", s.Name())); err == nil && crypted(p, depth+1) {
			return true
		}
	}
	return false
}
