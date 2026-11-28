package core

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"path/filepath"
	"regexp"
	"strings"

	"switchboard/internal/store"
)

// A chat's container is found by its labels, never by its name alone: another control plane
// on the same Docker (a test restore of a backup, a second server) has the same chat ids,
// and a machine agent on this computer runs containers for the same chats. Each host labels
// its own: switchboard.host is "local@<instance>" for a control plane (its instance id, a
// new one for a restored server) and "machine:<id>" for a machine agent. A host stops,
// removes, reuses or names a container only when the label is its own.

// validThreadID: a chat id as Switchboard makes them (a label's value names directories).
func validThreadID(s string) bool { return threadIDRe.MatchString(s) }

var threadIDRe = regexp.MustCompile(`^[A-Za-z0-9_]{3,40}$`)

// chatBox is one container labelled for a chat.
type chatBox struct{ ID, Name, Host, State string }

// chatBoxes lists the containers labelled for a chat, on any host.
func chatBoxes(ctx context.Context, threadID string) ([]chatBox, error) {
	out, err := docker(ctx, "ps", "-a", "--filter", "label=switchboard.thread="+threadID,
		"--format", `{{.ID}}|{{.Names}}|{{.Label "switchboard.host"}}|{{.State}}`)
	if err != nil {
		return nil, err
	}
	var boxes []chatBox
	for _, line := range strings.Split(out, "\n") {
		if f := strings.Split(strings.TrimSpace(line), "|"); len(f) == 4 && f[0] != "" {
			boxes = append(boxes, chatBox{ID: f[0], Name: f[1], Host: f[2], State: f[3]})
		}
	}
	return boxes, nil
}

// owns says whether a container is host's. A control plane also owns one from before
// containers were labelled per instance ("local", or no host) when its /work is this chat's
// workspace here (work): another control plane's mounts its own data directory.
func owns(ctx context.Context, b chatBox, host, work string) bool {
	if b.Host == host {
		return true
	}
	if (b.Host != "" && b.Host != store.LocalMachine) || !strings.HasPrefix(host, store.LocalMachine+"@") || work == "" {
		return false
	}
	src, err := docker(ctx, "container", "inspect", "-f", `{{range .Mounts}}{{if eq .Destination "/work"}}{{.Source}}{{end}}{{end}}`, b.ID)
	return err == nil && src != "" && samePath(src, work)
}

// samePath: two spellings of one directory (links resolved where they exist).
func samePath(a, b string) bool {
	real := func(p string) string {
		if r, err := filepath.EvalSymlinks(p); err == nil {
			return r
		}
		return filepath.Clean(p)
	}
	return real(a) == real(b)
}

// ownChatBoxes is host's containers of a chat (one, normally).
func ownChatBoxes(ctx context.Context, threadID, host, work string) ([]chatBox, error) {
	boxes, err := chatBoxes(ctx, threadID)
	if err != nil {
		return nil, err
	}
	var own []chatBox
	for _, b := range boxes {
		if owns(ctx, b, host, work) {
			own = append(own, b)
		}
	}
	return own, nil
}

// removeChatContainer removes host's container of a chat, and no other host's. An error
// means Docker couldn't say which containers there are (a start then stops rather than
// running a second container beside one it couldn't see).
func removeChatContainer(ctx context.Context, threadID, host, work string) error {
	own, err := ownChatBoxes(ctx, threadID, host, work)
	if err != nil {
		return err
	}
	ids := []string{"rm", "-f"}
	for _, b := range own {
		ids = append(ids, b.ID)
	}
	if len(ids) > 2 {
		_, err = docker(ctx, ids...)
	}
	return err
}

// chatRunning tells whether host's container of a chat runs.
func chatRunning(ctx context.Context, threadID, host, work string) bool {
	own, _ := ownChatBoxes(ctx, threadID, host, work)
	for _, b := range own {
		if b.State == "running" {
			return true
		}
	}
	return false
}

// chatContainerName names host's new container of a chat: sb-<thread>, unless a container of
// another host has that name; then sb-<thread>-<host's suffix>. (Remove host's own first.)
func chatContainerName(ctx context.Context, threadID, host string) string {
	sum := sha256.Sum256([]byte(host))
	plain, own := containerName(threadID), containerName(threadID)+"-"+hex.EncodeToString(sum[:4])
	label, err := docker(ctx, "container", "inspect", "-f", `{{index .Config.Labels "switchboard.host"}}`, plain)
	if err != nil || label == host { // free (or still ours: docker run then says why it can't)
		return plain
	}
	return own
}

// Exported for the machine agent.

func RemoveChatContainer(ctx context.Context, threadID, host, work string) error {
	return removeChatContainer(ctx, threadID, host, work)
}
func ChatContainerName(ctx context.Context, threadID, host string) string {
	return chatContainerName(ctx, threadID, host)
}
