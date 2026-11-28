package core

import (
	"context"
	"fmt"
	"net/http"
	"os"
	"path"
	"strings"
	"unicode"

	"switchboard/internal/store"
)

// Files the user sends with a message. The app uploads each one as a blob, then sends the
// message with their refs. The chat's runner fetches them over its control socket and
// writes them into the workspace (the host never writes into agent-writable directories),
// under AttachmentsDir: outside every repository, so they're never committed. Images also
// go to models that can see, as image content.
const (
	MaxAttachmentSize  = 20 << 20 // per file
	MaxAttachments     = 10       // per message
	MaxAttachmentTotal = 50 << 20 // per message
	AttachmentsDir     = "/work/.attachments"

	// Inlined images are resent with every request of the session, and the gateway takes
	// 32 MB a request: a few, of moderate size, are shown; the rest are files to read.
	maxInlineImage  = 4 << 20
	maxInlineImages = 4
)

// visionMimes are the image kinds every vision API takes, as sniffed from the bytes.
var visionMimes = map[string]bool{"image/png": true, "image/jpeg": true, "image/gif": true, "image/webp": true}

// CleanAttachmentName makes a file name safe to use as one path element: no directories,
// no control characters, no leading dots, at most 120 characters.
func CleanAttachmentName(name string) string {
	name = strings.ReplaceAll(name, "\\", "/")
	name = path.Base(strings.TrimRight(name, "/"))
	name = strings.Map(func(r rune) rune {
		if unicode.IsControl(r) || r == '/' || r == unicode.ReplacementChar {
			return -1
		}
		return r
	}, name)
	name = strings.TrimLeft(strings.TrimSpace(name), ".")
	if r := []rune(name); len(r) > 120 { // keep the extension
		ext := []rune(path.Ext(name))
		if len(ext) > 16 {
			ext = nil
		}
		name = string(r[:120-len(ext)]) + string(ext)
	}
	if strings.TrimSpace(name) == "" {
		return "file"
	}
	return name
}

func validBlobSHA(s string) bool {
	return len(s) == 64 && strings.Trim(s, "0123456789abcdef") == ""
}

// UploadAttachment stores a file the user is about to send to a chat.
func (e *Engine) UploadAttachment(threadID, name string, data []byte) (*store.Attachment, error) {
	t, err := e.st.Thread(threadID)
	if err != nil {
		return nil, err
	}
	if len(data) == 0 {
		return nil, fmt.Errorf("the file is empty")
	}
	if len(data) > MaxAttachmentSize {
		return nil, fmt.Errorf("file too large (max %d MB)", MaxAttachmentSize>>20)
	}
	name = CleanAttachmentName(name)
	b, err := e.PutBlob(t.ProjectID, name, data)
	if err != nil {
		return nil, err
	}
	return &store.Attachment{SHA: b.SHA, Name: name, Mime: b.Mime, Size: b.Size}, nil
}

// resolveAttachments checks the refs a message carries against the stored blobs: their
// type and size are the server's, only the name is the client's (cleaned).
func (e *Engine) resolveAttachments(refs []store.Attachment) ([]store.Attachment, error) {
	if len(refs) > MaxAttachments {
		return nil, fmt.Errorf("too many attachments (max %d)", MaxAttachments)
	}
	var out []store.Attachment
	var total int64
	for _, r := range refs {
		if !validBlobSHA(r.SHA) {
			return nil, fmt.Errorf("bad attachment %q", r.SHA)
		}
		b, err := e.st.Blob(r.SHA)
		if err != nil {
			return nil, fmt.Errorf("attachment %s was not uploaded", CleanAttachmentName(r.Name))
		}
		name := r.Name
		if name == "" {
			name = b.Name
		}
		total += b.Size
		out = append(out, store.Attachment{SHA: b.SHA, Name: CleanAttachmentName(name), Mime: b.Mime, Size: b.Size})
	}
	if total > MaxAttachmentTotal {
		return nil, fmt.Errorf("attachments too large together (max %d MB)", MaxAttachmentTotal>>20)
	}
	return out, nil
}

// AttachmentPath is where a file lands in the chat's workspace: one folder per file, so
// two files of the same name (two pasted screenshots) never overwrite each other.
func AttachmentPath(a store.Attachment) string {
	return AttachmentsDir + "/" + a.SHA[:12] + "/" + CleanAttachmentName(a.Name)
}

// PromptFile is a file the runner writes into the workspace before handing the agent the
// text that mentions it; with Image, it also shows it to the model.
type PromptFile struct {
	SHA   string `json:"sha"`
	Path  string `json:"path"`
	Mime  string `json:"mime,omitempty"`
	Image bool   `json:"image,omitempty"`
}

// sniffImage reads the blob's own bytes for its type: the stored mime may come from an
// earlier upload of the same bytes under another name (blobs are content-addressed).
func (e *Engine) sniffImage(sha string) string {
	f, err := os.Open(e.BlobPath(sha))
	if err != nil {
		return ""
	}
	defer f.Close()
	head := make([]byte, 512)
	n, _ := f.Read(head)
	if m := http.DetectContentType(head[:n]); visionMimes[m] {
		return m
	}
	return ""
}

// mailFiles lists the files in these messages for the runner, and which of them are shown
// to the model as images (only with inline, at the start of a turn, and for a model that
// can see).
func (e *Engine) mailFiles(t *store.Thread, mails []store.Mail, inline bool) ([]PromptFile, map[string]bool) {
	vision := false
	if inline {
		if m, err := e.st.Model(t.ModelID); err == nil && m.Caps.Vision != nil && *m.Caps.Vision {
			vision = true
		}
	}
	var files []PromptFile
	shown := map[string]bool{}
	for _, m := range mails {
		for _, a := range m.Attachments {
			f := PromptFile{SHA: a.SHA, Path: AttachmentPath(a)}
			if vision && len(shown) < maxInlineImages && a.Size <= maxInlineImage {
				if mime := e.sniffImage(a.SHA); mime != "" {
					f.Mime, f.Image = mime, true
					shown[f.Path] = true
				}
			}
			files = append(files, f)
		}
	}
	return files, shown
}

// attachmentNote is what the agent reads about a message's files.
func attachmentNote(atts []store.Attachment, shown map[string]bool) string {
	if len(atts) == 0 {
		return ""
	}
	lines := []string{"[The user attached these files. They are saved in your workspace, outside the repositories:"}
	for _, a := range atts {
		p := AttachmentPath(a)
		l := fmt.Sprintf("- %s (%s, %s)", p, strings.TrimSpace(strings.Split(a.Mime, ";")[0]), humanSize(a.Size))
		if shown[p] {
			l += ", also shown to you as an image"
		}
		lines = append(lines, l)
	}
	return strings.Join(lines, "\n") + "]"
}

func humanSize(n int64) string {
	switch {
	case n >= 1<<20:
		return fmt.Sprintf("%.1f MB", float64(n)/(1<<20))
	case n >= 1<<10:
		return fmt.Sprintf("%d KB", n>>10)
	}
	return fmt.Sprintf("%d bytes", n)
}

// A tool call that hands over messages (wait_for_messages) reports their files to the
// runner's MCP bridge through its request context.
type filesKey struct{}

func withFiles(ctx context.Context, files *[]PromptFile) context.Context {
	return context.WithValue(ctx, filesKey{}, files)
}

func addFiles(ctx context.Context, files []PromptFile) {
	if p, ok := ctx.Value(filesKey{}).(*[]PromptFile); ok {
		*p = append(*p, files...)
	}
}
