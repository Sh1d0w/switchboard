package setup

import (
	"bufio"
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"
)

// RemoteDir is where the setup's files go on the computer being set up (relative to its
// home), as today: kept for a re-run, removed by the script on success.
const RemoteDir = ".cache/switchboard-setup"

// SSHOptions are exactly today's: keys only (the agent may ask to approve), no prompts the
// setup can't answer, a host seen for the first time is remembered.
var SSHOptions = []string{"-o", "BatchMode=yes", "-o", "ConnectTimeout=15", "-o", "StrictHostKeyChecking=accept-new", "-o", "ServerAliveInterval=15"}

// File is one file to copy: Path here, Name there (in RemoteDir).
type File struct{ Name, Path string }

// Transport reaches the computer being set up: over SSH, or this computer itself (--here with
// a network, which runs the same script locally).
type Transport interface {
	// Where names it for messages: "me@box", "this computer".
	Where() string
	// Connect reaches it and prepares RemoteDir; it returns its CPU as Go names it (amd64,
	// arm64) or the machine name uname gave for one Switchboard doesn't support.
	Connect(ctx context.Context) (arch string, err error)
	// Copy puts files into RemoteDir.
	Copy(ctx context.Context, files []File) error
	// Run runs setup-host.sh there with args, feeding stdin, sending each stdout line to lines
	// (closed when the output ends). It returns the script's exit code; stderr's tail is kept
	// for a failure without a reason.
	Run(ctx context.Context, args []string, stdin []byte, lines chan<- string) (code int, stderr string, err error)
}

// ErrNoSSH is a missing ssh or scp.
var ErrNoSSH = errors.New("is OpenSSH installed?")

// command makes a child that never inherits our terminal: its own process group (a Ctrl+C on
// the terminal is ours to handle), killed when the context ends or when we die.
func command(ctx context.Context, env []string, name string, args ...string) *exec.Cmd {
	cmd := exec.CommandContext(ctx, name, args...)
	if env != nil && !strings.Contains(name, "/") {
		// (exec looks a name up in our own PATH: with an environment of its own, the child is
		// found in that one's PATH, and only there)
		cmd.Path, cmd.Err = lookPathIn(name, env)
	}
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true, Pdeathsig: syscall.SIGKILL}
	cmd.Cancel = func() error {
		if cmd.Process == nil {
			return nil
		}
		_ = syscall.Kill(-cmd.Process.Pid, syscall.SIGKILL) // its children too
		return cmd.Process.Kill()
	}
	cmd.WaitDelay = 3 * time.Second
	cmd.Stdin = bytes.NewReader(nil)
	if env != nil {
		cmd.Env = env
	}
	return cmd
}

// SSH is the system ssh/scp, honouring ~/.ssh/config, ProxyJump, the agent, hardware keys,
// known_hosts and Tailscale SSH.
type SSH struct {
	Target string
	Env    []string // nil: ours
}

func (s *SSH) Where() string { return s.Target }

func (s *SSH) Connect(ctx context.Context) (string, error) {
	args := append(append([]string{}, SSHOptions...), s.Target, fmt.Sprintf("uname -m && mkdir -p %s && chmod 700 %s", RemoteDir, RemoteDir))
	cmd := command(ctx, s.Env, "ssh", args...)
	var out, errb bytes.Buffer
	cmd.Stdout, cmd.Stderr = &out, &errb
	if err := cmd.Run(); err != nil {
		if ctx.Err() != nil {
			return "", ctx.Err()
		}
		if errors.Is(err, exec.ErrNotFound) {
			return "", fmt.Errorf("couldn't run ssh: %w", ErrNoSSH)
		}
		msg := lastLine(errb.String())
		if msg == "" {
			msg = "ssh failed"
		}
		return "", fmt.Errorf("couldn't connect to %s: %s", s.Target, msg)
	}
	return archOf(lastLine(out.String())), nil // (the last line: a login banner may come first)
}

func (s *SSH) Copy(ctx context.Context, files []File) error {
	// scp names the copies by their names here: a folder of links named as they must be there
	// (scp copies what a link points at)
	dir, err := os.MkdirTemp("", "swbctl-setup-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(dir)
	args := append([]string{"-q"}, SSHOptions...)
	for _, f := range files {
		abs, err := filepath.Abs(f.Path)
		if err != nil {
			return err
		}
		if _, err := os.Stat(abs); err != nil {
			return fmt.Errorf("%s is missing: %w", f.Name, err)
		}
		link := filepath.Join(dir, f.Name)
		if err := os.Symlink(abs, link); err != nil {
			return err
		}
		args = append(args, link)
	}
	args = append(args, s.Target+":"+RemoteDir+"/")
	cmd := command(ctx, s.Env, "scp", args...)
	var errb bytes.Buffer
	cmd.Stderr = &errb
	if err := cmd.Run(); err != nil {
		if ctx.Err() != nil {
			return ctx.Err()
		}
		if errors.Is(err, exec.ErrNotFound) {
			return fmt.Errorf("couldn't run scp: %w", ErrNoSSH)
		}
		return fmt.Errorf("couldn't copy the setup: %s", strings.TrimSpace(errb.String()))
	}
	return nil
}

func (s *SSH) Run(ctx context.Context, args []string, stdin []byte, lines chan<- string) (int, string, error) {
	// (each argument passed NetworkArgs: no shell text can get in)
	remote := "sh " + RemoteDir + "/setup-host.sh " + strings.Join(args, " ")
	sargs := append(append([]string{}, SSHOptions...), s.Target, strings.TrimSpace(remote))
	return runLines(ctx, command(ctx, s.Env, "ssh", sargs...), stdin, lines)
}

// Local runs the script on this computer (setup server --here --network …).
type Local struct {
	Home string
	Env  []string
}

func (l *Local) Where() string { return "this computer" }

func (l *Local) dir() string { return filepath.Join(l.Home, RemoteDir) }

func (l *Local) Connect(ctx context.Context) (string, error) {
	cmd := command(ctx, l.Env, "uname", "-m")
	out, err := cmd.Output()
	if err != nil {
		if ctx.Err() != nil {
			return "", ctx.Err()
		}
		return "", fmt.Errorf("couldn't read this computer's processor: %v", err)
	}
	if err := os.MkdirAll(l.dir(), 0o700); err != nil {
		return "", err
	}
	return archOf(lastLine(string(out))), os.Chmod(l.dir(), 0o700)
}

func (l *Local) Copy(ctx context.Context, files []File) error {
	for _, f := range files {
		if err := copyFile(f.Path, filepath.Join(l.dir(), f.Name), 0o755); err != nil {
			return fmt.Errorf("couldn't copy the setup: %v", err)
		}
	}
	return nil
}

func (l *Local) Run(ctx context.Context, args []string, stdin []byte, lines chan<- string) (int, string, error) {
	cargs := append([]string{filepath.Join(l.dir(), "setup-host.sh")}, args...)
	return runLines(ctx, command(ctx, l.Env, "sh", cargs...), stdin, lines)
}

// runLines runs cmd with stdin, sending its stdout line by line; lines is closed at the end.
func runLines(ctx context.Context, cmd *exec.Cmd, stdin []byte, lines chan<- string) (int, string, error) {
	defer close(lines)
	cmd.Stdin = bytes.NewReader(stdin)
	tail := &tailBuffer{max: 4096}
	cmd.Stderr = tail
	out, err := cmd.StdoutPipe()
	if err != nil {
		return -1, "", err
	}
	if err := cmd.Start(); err != nil {
		if errors.Is(err, exec.ErrNotFound) {
			return -1, "", fmt.Errorf("couldn't run %s: %w", filepath.Base(cmd.Path), ErrNoSSH)
		}
		return -1, "", err
	}
	sc := bufio.NewScanner(out)
	sc.Buffer(make([]byte, 64*1024), 1024*1024)
	for sc.Scan() {
		select {
		case lines <- sc.Text():
		case <-ctx.Done():
		}
	}
	_, _ = io.Copy(io.Discard, out)
	err = cmd.Wait()
	if ctx.Err() != nil {
		return -1, tail.String(), ctx.Err()
	}
	var ee *exec.ExitError
	if errors.As(err, &ee) {
		return ee.ExitCode(), tail.String(), nil
	}
	if err != nil {
		return -1, tail.String(), err
	}
	return 0, tail.String(), nil
}

// archOf maps uname -m to Go's names; anything else is returned as it is (unsupported).
func archOf(machine string) string {
	switch strings.TrimSpace(machine) {
	case "x86_64":
		return "amd64"
	case "aarch64", "arm64":
		return "arm64"
	}
	return strings.TrimSpace(machine)
}

func lastLine(s string) string {
	s = strings.TrimSpace(s)
	if i := strings.LastIndexByte(s, '\n'); i >= 0 {
		s = s[i+1:]
	}
	return strings.TrimSpace(s)
}

// tailBuffer keeps the last max bytes written.
type tailBuffer struct {
	max int
	b   []byte
}

func (t *tailBuffer) Write(p []byte) (int, error) {
	t.b = append(t.b, p...)
	if len(t.b) > t.max {
		t.b = append([]byte{}, t.b[len(t.b)-t.max:]...)
	}
	return len(p), nil
}

func (t *tailBuffer) String() string { return strings.TrimSpace(string(t.b)) }

// copyFile copies src to dst through writeAtomic.
func copyFile(src, dst string, mode os.FileMode) error {
	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer in.Close()
	return writeAtomic(dst, in, mode)
}

// writeAtomic writes r to path, never half-written: a fresh temporary file beside it
// (os.CreateTemp), its mode set, synced, then renamed over path.
func writeAtomic(path string, r io.Reader, mode os.FileMode) error {
	tmp, err := os.CreateTemp(filepath.Dir(path), "."+filepath.Base(path)+".new-*")
	if err != nil {
		return err
	}
	ok := false
	defer func() {
		if !ok {
			tmp.Close()
			os.Remove(tmp.Name())
		}
	}()
	if _, err := io.Copy(tmp, r); err != nil {
		return err
	}
	if err := tmp.Chmod(mode); err != nil {
		return err
	}
	if err := tmp.Sync(); err != nil {
		return err
	}
	if err := tmp.Close(); err != nil {
		return err
	}
	if err := os.Rename(tmp.Name(), path); err != nil {
		return err
	}
	ok = true
	return nil
}

// lookPathIn finds name in the PATH of env.
func lookPathIn(name string, env []string) (string, error) {
	path := ""
	for _, kv := range env {
		if strings.HasPrefix(kv, "PATH=") {
			path = kv[len("PATH="):]
		}
	}
	for _, dir := range filepath.SplitList(path) {
		if dir == "" {
			continue
		}
		p := filepath.Join(dir, name)
		if fi, err := os.Stat(p); err == nil && !fi.IsDir() && fi.Mode()&0o111 != 0 {
			return p, nil
		}
	}
	return name, &exec.Error{Name: name, Err: exec.ErrNotFound}
}
