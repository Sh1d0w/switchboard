package machine

import (
	"context"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"

	"switchboard/internal/core"
)

// Uninstall removes what Switchboard put on this computer as a machine in a pool: its chat
// containers, the images it pulled or built, its build cache, its data (project copies, chat
// workspaces, memory), its runtime files, its token and its user service and binary. Docker,
// Tailscale (or another mesh), git and curl, docker group membership and lingering stay: they
// may serve other things here. The agent runs it when its control plane says it was removed
// (MachineRemovedHeader); `switchboardd machine uninstall` runs it by hand.
//
// A Docker shared with a control plane or another agent keeps what is theirs: containers and
// images are this agent's by their host label and registry name, and the base image and
// Switchboard's build cache stay while anything else of Switchboard's is on that Docker.
// It goes on past failures and returns what it did, and the failures together.
func Uninstall(ctx context.Context, dataDir, runDir string) (done []string, err error) {
	var errs []error
	note := func(format string, args ...any) { done = append(done, fmt.Sprintf(format, args...)) }
	fail := func(what string, e error) { errs = append(errs, fmt.Errorf("%s: %w", what, e)) }
	home, _ := os.UserHomeDir()
	confHome := os.Getenv("XDG_CONFIG_HOME")
	if confHome == "" {
		confHome = filepath.Join(home, ".config")
	}
	cacheHome := os.Getenv("XDG_CACHE_HOME")
	if cacheHome == "" {
		cacheHome = filepath.Join(home, ".cache")
	}
	serverUnit := filepath.Join(confHome, "systemd", "user", "switchboardd.service") // a control plane run by this user
	_, serverErr := os.Stat(serverUnit)
	serverHere := serverErr == nil

	// what the data directory says about this agent, read before it goes
	ownData := agentDataDir(dataDir, home)
	var labels []string
	hosts := map[string]bool{}
	if ownData {
		if b, err := os.ReadFile(filepath.Join(dataDir, "id")); err == nil && validID(strings.TrimSpace(string(b))) {
			id := strings.TrimSpace(string(b))
			labels = append(labels, "machine:"+id)
			if inst := readInstance(dataDir); inst != "" {
				labels = append(labels, "machine:"+id+"@"+inst)
			}
		}
		for _, f := range []string{"registry-port", "registry-port.old"} {
			if b, err := os.ReadFile(filepath.Join(dataDir, f)); err == nil {
				for _, p := range strings.Fields(string(b)) {
					if regPortRe.MatchString(p) {
						hosts["127.0.0.1:"+p] = true
					}
				}
			}
		}
	}

	dctx, cancel := context.WithTimeout(ctx, 10*time.Minute)
	defer cancel()
	_, dockerErr := core.Docker(dctx, "version", "--format", "{{.Server.Version}}")
	if dockerErr != nil {
		fail("docker (its containers and images are left)", dockerErr)
	}
	docker := dockerErr == nil

	// 1. its chat containers, running or stopped
	if docker {
		n := 0
		for _, l := range labels {
			boxes, err := core.HostContainers(dctx, l, dataDir)
			if err != nil {
				fail("listing containers", err)
				continue
			}
			for id := range boxes {
				if _, err := core.Docker(dctx, "rm", "-f", "-v", id); err != nil {
					fail("removing container "+id, err)
				} else {
					n++
				}
			}
		}
		note("removed %d chat container(s)", n)
	}

	// 2. its files, while an image to remove root-owned ones with is still there (RemoveTree)
	helper := ""
	if docker {
		if out, err := core.Docker(dctx, "images", "switchboard/base", "--format", "{{.Repository}}:{{.Tag}}"); err == nil {
			if f := strings.Fields(out); len(f) > 0 && f[0] != "switchboard/base:<none>" {
				helper = f[0]
			}
		}
	}
	removeDir := func(dir, what string) {
		if _, err := os.Lstat(dir); errors.Is(err, os.ErrNotExist) {
			return
		}
		if err := core.RemoveTree(dir, helper); err != nil {
			fail("removing "+what+" "+dir, err)
			return
		}
		note("removed %s %s", what, dir)
	}
	if ownData {
		removeDir(dataDir, "its data (project copies, chat workspaces)")
	} else if dataDir != "" {
		if _, err := os.Stat(dataDir); err == nil {
			fail("its data", fmt.Errorf("%s doesn't look like a machine's data directory, so it's left", dataDir))
		}
	}
	if agentRunDir(runDir, home) {
		removeDir(runDir, "its runtime files")
	}
	removeDir(filepath.Join(confHome, "switchboard-machine"), "its token")
	removeDir(filepath.Join(cacheHome, "switchboard-setup"), "the setup files")

	// 3. its images and build cache
	if docker {
		n := removeOwnImages(dctx, labels, hosts, fail)
		note("removed %d image(s) it pulled or built", n)
		if why := sharedDocker(dctx, serverHere); why != "" {
			note("kept the base image and Switchboard's build cache: %s", why)
		} else {
			removeBase(dctx, fail, note)
		}
	}

	// 4. its service and binary
	unit := filepath.Join(confHome, "systemd", "user", "switchboard-machine.service")
	if b, err := os.ReadFile(unit); err == nil && strings.Contains(string(b), "switchboardd machine") {
		wants := filepath.Join(confHome, "systemd", "user", "default.target.wants", "switchboard-machine.service")
		if fi, err := os.Lstat(wants); err == nil && fi.Mode()&os.ModeSymlink != 0 {
			_ = os.Remove(wants)
		}
		if err := os.Remove(unit); err != nil {
			fail("removing the service", err)
		} else {
			// (the running agent stays loaded until it exits; RestartPreventExitStatus=3 keeps it down)
			if out, err := runCmd(dctx, "systemctl", "--user", "daemon-reload"); err != nil {
				fail("systemctl --user daemon-reload", fmt.Errorf("%v: %s", err, out))
			}
			note("removed the service switchboard-machine")
		}
	}
	bin := filepath.Join(home, ".local", "bin", "switchboardd")
	if exe, err := os.Executable(); err == nil && samePath(exe, bin) {
		if serverHere {
			note("kept %s: this computer's control plane runs it too", bin)
		} else {
			_ = os.Remove(bin + ".new")
			if err := os.Remove(bin); err != nil {
				fail("removing "+bin, err)
			} else {
				note("removed %s", bin)
			}
		}
	}
	return done, errors.Join(errs...)
}

// agentDataDir: dir is a machine agent's data directory, safe to remove whole (it has the
// identity the agent made in it, and isn't the home directory or a top-level one).
func agentDataDir(dir, home string) bool {
	if !safeToRemove(dir, home) {
		return false
	}
	_, err := os.Stat(filepath.Join(dir, "machine-id"))
	return err == nil
}

// agentRunDir: dir is the agent's runtime directory (…/sbm or /tmp/sbm-<uid>).
func agentRunDir(dir, home string) bool {
	return safeToRemove(dir, home) && strings.HasPrefix(filepath.Base(dir), "sbm")
}

func safeToRemove(dir, home string) bool {
	if dir == "" || !filepath.IsAbs(dir) {
		return false
	}
	c := filepath.Clean(dir)
	return c != "/" && filepath.Dir(c) != "/" && c != filepath.Clean(home) && !strings.HasPrefix(filepath.Clean(home), c+"/")
}

// readInstance is the pairing instance kept in the data directory (pairingInstance), without
// making one.
func readInstance(dataDir string) string {
	b, err := os.ReadFile(filepath.Join(dataDir, "instance"))
	if err != nil {
		return ""
	}
	id, _, _ := strings.Cut(strings.TrimSpace(string(b)), " ")
	if len(id) != 16 || !validID(id) {
		return ""
	}
	return id
}

// removeOwnImages removes the images pulled under this agent's registry names (by name: a
// tag another owner shares stays theirs) and those built here with its host label.
func removeOwnImages(ctx context.Context, labels []string, hosts map[string]bool, fail func(string, error)) int {
	n := 0
	if len(hosts) > 0 {
		out, err := core.Docker(ctx, "images", "-a", "--digests", "--format", "{{.Repository}}|{{.Tag}}|{{.Digest}}")
		if err != nil {
			fail("listing images", err)
		}
		for _, line := range strings.Fields(out) {
			f := strings.Split(line, "|")
			if len(f) != 3 {
				continue
			}
			full, tag, digest := f[0], f[1], f[2]
			host, repo, _ := strings.Cut(full, "/")
			if !hosts[host] || !core.ValidRegistryRepo(repo) {
				continue
			}
			var names []string
			if core.ValidDigest(digest) {
				names = append(names, full+"@"+digest)
			}
			if tag != "<none>" && tag != "" {
				names = append(names, full+":"+tag)
			}
			removed := false
			for _, name := range names { // (one at a time: removing one name may take the other)
				if _, err := core.Docker(ctx, "rmi", name); err == nil {
					removed = true
				}
			}
			if removed {
				n++
			}
		}
	}
	for _, l := range labels {
		out, err := core.Docker(ctx, "images", "-a", "-q", "--no-trunc", "--filter", "label=switchboard.host="+l)
		if err != nil {
			fail("listing images", err)
			continue
		}
		for _, id := range uniq(strings.Fields(out)) {
			if _, err := core.Docker(ctx, "rmi", "-f", id); err != nil {
				fail("removing image "+id, err)
			} else {
				n++
			}
		}
	}
	return n
}

// sharedDocker says why this Docker still serves another Switchboard (a control plane, or
// another agent), or "".
func sharedDocker(ctx context.Context, serverHere bool) string {
	if serverHere {
		return "this computer's control plane uses this Docker"
	}
	if out, err := core.Docker(ctx, "ps", "-a", "-q", "--filter", "label=switchboard=1"); err != nil {
		return "couldn't list containers"
	} else if strings.TrimSpace(out) != "" {
		return "other Switchboard containers run on this Docker"
	}
	out, err := core.Docker(ctx, "images", "-a", "--format", "{{.Repository}}")
	if err != nil {
		return "couldn't list images"
	}
	for _, r := range strings.Fields(out) {
		host, repo, _ := strings.Cut(r, "/")
		if (strings.HasPrefix(r, "switchboard/") && r != "switchboard/base") ||
			(strings.HasPrefix(host, "127.0.0.1:") && strings.HasPrefix(repo, "sb/")) {
			return "another Switchboard's images are on this Docker"
		}
	}
	return ""
}

// removeBase removes the base image (by tag: one a container still uses stays), Switchboard's
// untagged leftovers and its build cache.
func removeBase(ctx context.Context, fail func(string, error), note func(string, ...any)) {
	out, err := core.Docker(ctx, "images", "switchboard/base", "--format", "{{.Repository}}:{{.Tag}}")
	if err != nil {
		fail("listing images", err)
		return
	}
	for _, ref := range strings.Fields(out) {
		if strings.HasSuffix(ref, ":<none>") {
			continue
		}
		if _, err := core.Docker(ctx, "rmi", ref); err != nil {
			fail("removing "+ref, err)
		} else {
			note("removed the base image %s", ref)
		}
	}
	_, _ = core.Docker(ctx, "image", "prune", "-f", "--filter", "label=switchboard=1")
	if err := core.PruneAllBuildCache(ctx); err != nil {
		fail("Switchboard's build cache", err)
	} else {
		note("removed Switchboard's build cache")
	}
}

func uniq(s []string) []string {
	seen := map[string]bool{}
	var out []string
	for _, x := range s {
		if !seen[x] {
			seen[x] = true
			out = append(out, x)
		}
	}
	return out
}

// samePath: two spellings of one file (links resolved where they exist).
func samePath(a, b string) bool {
	real := func(p string) string {
		if r, err := filepath.EvalSymlinks(p); err == nil {
			return r
		}
		return filepath.Clean(p)
	}
	return real(a) == real(b)
}

func runCmd(ctx context.Context, name string, args ...string) (string, error) {
	out, err := exec.CommandContext(ctx, name, args...).CombinedOutput()
	return strings.TrimSpace(string(out)), err
}
