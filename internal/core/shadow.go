package core

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

// OpenCode reads configuration, commands, agents, plugins, skills and instructions from
// places the agent can write: the workspace (/work/opencode.json, /work/.opencode/,
// /work/AGENTS.md), its home (~/.opencode/, ~/.config/opencode/, ~/.claude/, ~/.agents/).
// A file planted there would change the agent's permissions (ask → allow), add commands or
// skills, or add instructions, from the next start of the agent on. So each of those is
// covered, read-only, by Switchboard's own: the config directory is the chat's cfg dir, and
// the rest are empty stand-ins. (Measured on OpenCode 1.19.6 with `opencode debug config` and
// `opencode debug skill`.) Instructions in the repositories' own AGENTS.md files are left as
// they are: they are the project's convention, and they come from the repositories.

// opencodeIgnore is the ignore file OpenCode writes into every config directory it loads;
// with it already there, a read-only directory is fine.
const opencodeIgnore = "node_modules\npackage.json\npackage-lock.json\nbun.lock\n.gitignore"

// the stand-ins, in the chat's cfg dir (host-only; mounted read-only)
const (
	shadowDir   = "shadow"
	shadowEmpty = "shadow/dir"       // an empty config directory (only the ignore file)
	shadowObj   = "shadow/obj.json"  // {}
	shadowBlank = "shadow/blank.txt" // an empty file
)

// shadowMounts: container path → stand-in, and whether it is a directory.
var shadowMounts = []struct {
	path, src string
	dir       bool
}{
	{"/work/opencode.json", shadowObj, false},
	{"/work/opencode.jsonc", shadowObj, false},
	{"/work/.opencode", shadowEmpty, true},
	{"/work/AGENTS.md", shadowBlank, false}, // the workspace root is no repository: nobody's convention
	{"/work/CLAUDE.md", shadowBlank, false},
	{"/work/CONTEXT.md", shadowBlank, false},
	{"/home/sb/.opencode", shadowEmpty, true},
	{"/home/sb/.claude/skills", shadowEmpty, true},
	{"/home/sb/.claude/CLAUDE.md", shadowBlank, false},
	{"/home/sb/.agents/skills", shadowEmpty, true},
}

// shadowArgs are the docker run arguments for the config directory and the stand-ins.
func shadowArgs(paths ChatPaths) []string {
	args := []string{"-v", paths.Cfg + ":/home/sb/.config/opencode:ro",
		// what OpenCode reads from agent-writable places: nothing (see above)
		"-e", "OPENCODE_DISABLE_CLAUDE_CODE_SKILLS=1", "-e", "OPENCODE_DISABLE_EXTERNAL_SKILLS=1"}
	for _, m := range shadowMounts {
		args = append(args, "-v", filepath.Join(paths.Cfg, m.src)+":"+m.path+":ro")
	}
	return args
}

// prepareShadows writes the stand-ins into the cfg dir and makes their mount points in the
// workspace and home, as this user (Docker would make missing ones as root, and the chat's
// directories couldn't be removed later). Through os.Root: the agent writes there, and a link
// it left must not lead the host elsewhere; whatever the agent put at a mount point (a link, a
// file where a directory goes) is removed first.
func prepareShadows(paths ChatPaths) error {
	if err := os.MkdirAll(filepath.Join(paths.Cfg, shadowEmpty), 0o755); err != nil {
		return err
	}
	for name, content := range map[string]string{".gitignore": opencodeIgnore, shadowEmpty + "/.gitignore": opencodeIgnore,
		shadowObj: "{}\n", shadowBlank: ""} {
		if err := os.WriteFile(filepath.Join(paths.Cfg, name), []byte(content), 0o644); err != nil {
			return err
		}
	}
	for _, m := range shadowMounts {
		base, rel := paths.Work, strings.TrimPrefix(m.path, "/work/")
		if after, ok := strings.CutPrefix(m.path, "/home/sb/"); ok {
			base, rel = paths.Home, after
		}
		if err := mountPoint(base, rel, m.dir); err != nil {
			return fmt.Errorf("the chat's %s: %v", m.path, err)
		}
	}
	return nil
}

// mountPoint makes rel (a file, or a directory) under base, replacing links and wrong kinds.
func mountPoint(base, rel string, dir bool) error {
	root, err := os.OpenRoot(base)
	if err != nil {
		return err
	}
	defer root.Close()
	parts := strings.Split(rel, "/")
	for i := range parts {
		p := strings.Join(parts[:i+1], "/")
		last := i == len(parts)-1
		fi, err := root.Lstat(p)
		switch {
		case err != nil && !os.IsNotExist(err):
			return err
		case err == nil && fi.Mode()&fs.ModeSymlink != 0, err == nil && fi.IsDir() != (dir || !last):
			if err := root.RemoveAll(p); err != nil {
				return err
			}
		case err == nil:
			continue
		}
		if dir || !last {
			err = root.Mkdir(p, 0o700)
		} else {
			var f *os.File
			if f, err = root.OpenFile(p, os.O_CREATE|os.O_WRONLY, 0o600); err == nil {
				err = f.Close()
			}
		}
		if err != nil {
			return err
		}
	}
	return nil
}
