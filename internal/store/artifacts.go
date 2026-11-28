package store

import (
	"database/sql"
	"fmt"
	"regexp"
	"sort"
	"strings"
	"unicode/utf8"
)

// Browsing, searching and deleting a project's artifacts. Search reads each artifact's
// latest version; matching is done here rather than with SQL LIKE, which folds case for
// ASCII only.

// ArtifactFilter narrows and orders a project's artifacts. The zero value lists them all,
// most recently updated first.
type ArtifactFilter struct {
	Query         string   // words that must all appear in the title or content (any case)
	Kinds         []string // any of these kinds
	ThreadID      string   // made by this chat
	UpdatedAfter  int64    // unix ms, exclusive
	UpdatedBefore int64    // unix ms, exclusive
	Sort          string   // updated (default) | created | title | size
	Order         string   // asc | desc (default: desc, asc for title)
	Limit         int      // 0: no limit
	Offset        int
}

// ArtifactSorts are the orders ListArtifacts knows.
var ArtifactSorts = []string{"updated", "created", "title", "size"}

// ListArtifacts returns one page of a project's artifacts matching f, without their
// content (each has a short snippet instead: where the query matched, or its first line),
// and how many match in all.
func (s *Store) ListArtifacts(projectID string, f ArtifactFilter) ([]Artifact, int, error) {
	if f.Sort == "" {
		f.Sort = "updated"
	}
	if !contains(ArtifactSorts, f.Sort) {
		return nil, 0, fmt.Errorf("sort is one of %s", strings.Join(ArtifactSorts, ", "))
	}
	if f.Order != "" && f.Order != "asc" && f.Order != "desc" {
		return nil, 0, fmt.Errorf("order is asc or desc")
	}
	words := strings.Fields(strings.ToLower(f.Query))
	if len(words) > 32 {
		words = words[:32]
	}
	where, args := []string{"a.project_id=?"}, []any{projectID}
	if len(f.Kinds) > 0 {
		in, kargs := inList(f.Kinds)
		where = append(where, "a.kind IN "+in)
		args = append(args, kargs...)
	}
	if f.ThreadID != "" {
		where = append(where, "a.thread_id=?")
		args = append(args, f.ThreadID)
	}
	if f.UpdatedAfter > 0 {
		where = append(where, "a.updated>?")
		args = append(args, f.UpdatedAfter)
	}
	if f.UpdatedBefore > 0 {
		where = append(where, "a.updated<?")
		args = append(args, f.UpdatedBefore)
	}
	// Without a query only the start of the content is read (for the snippet).
	content := "substr(v.content,1,2000)"
	if len(words) > 0 {
		content = "v.content"
	}
	rows, err := s.db.Query(`SELECT a.id,a.project_id,a.thread_id,a.kind,a.title,a.version,a.created,a.updated,
		v.author, length(CAST(v.content AS BLOB)), `+content+`,
		(SELECT COUNT(*) FROM artifact_versions c WHERE c.artifact_id=a.id)
		FROM artifacts a JOIN artifact_versions v ON v.artifact_id=a.id AND v.version=a.version
		WHERE `+strings.Join(where, " AND "), args...)
	if err != nil {
		return nil, 0, err
	}
	defer rows.Close()
	var out []Artifact
	for rows.Next() {
		var a Artifact
		var body string
		if err := rows.Scan(&a.ID, &a.ProjectID, &a.ThreadID, &a.Kind, &a.Title, &a.Version, &a.Created, &a.Updated,
			&a.Author, &a.Size, &body, &a.Versions); err != nil {
			return nil, 0, err
		}
		if len(words) > 0 {
			snip, ok := matchArtifact(a.Title, body, a.Kind, words)
			if !ok {
				continue
			}
			a.Snippet = snip
		} else {
			a.Snippet = firstLine(body, a.Kind)
		}
		out = append(out, a)
	}
	if err := rows.Err(); err != nil {
		return nil, 0, err
	}
	desc := f.Order == "desc" || (f.Order == "" && f.Sort != "title")
	sort.SliceStable(out, func(i, j int) bool {
		x, y := &out[i], &out[j]
		var less, equal bool
		switch f.Sort {
		case "created":
			less, equal = x.Created < y.Created, x.Created == y.Created
		case "title":
			tx, ty := strings.ToLower(x.Title), strings.ToLower(y.Title)
			less, equal = tx < ty, tx == ty
		case "size":
			less, equal = x.Size < y.Size, x.Size == y.Size
		default:
			less, equal = x.Updated < y.Updated, x.Updated == y.Updated
		}
		if equal {
			return x.ID < y.ID // a stable order across pages
		}
		return less != desc
	})
	total := len(out)
	if f.Offset > 0 {
		if f.Offset >= len(out) {
			out = nil
		} else {
			out = out[f.Offset:]
		}
	}
	if f.Limit > 0 && len(out) > f.Limit {
		out = out[:f.Limit]
	}
	return out, total, nil
}

// matchArtifact reports whether every word appears in the title or the content, and a
// snippet around the first word found in the content (or the first line, for a title-only
// match).
func matchArtifact(title, content, kind string, words []string) (string, bool) {
	lt, lc := strings.ToLower(title), strings.ToLower(content)
	at := -1
	for _, w := range words {
		i := strings.Index(lc, w)
		if i < 0 && !strings.Contains(lt, w) {
			return "", false
		}
		if i >= 0 && (at < 0 || i < at) {
			at = i
		}
	}
	if at < 0 {
		return firstLine(content, kind), true
	}
	src := content
	if len(lc) != len(content) { // lowercasing changed byte lengths (rare): cut the lowered text
		src = lc
	}
	return around(src, at, 60, 120), true
}

var (
	tagRe     = regexp.MustCompile(`(?is)<head.*?</head>|<script.*?</script>|<style.*?</style>|<[^>]*>`)
	spaceRe   = regexp.MustCompile(`\s+`)
	headingRe = regexp.MustCompile(`(^|\n)\s*#{1,6}\s+`)
)

// firstLine is an artifact's first line of text, preferring prose to headings (a title
// usually repeats the first heading): markdown marks and HTML tags removed, at most 160
// characters.
func firstLine(content, kind string) string {
	if kind == "html" {
		content = tagRe.ReplaceAllString(content, "\n")
	}
	heading := ""
	for _, line := range strings.Split(content, "\n") {
		line = strings.TrimSpace(line)
		isHeading := strings.HasPrefix(line, "#")
		line = strings.TrimSpace(strings.TrimLeft(line, "#>*- "))
		if line == "" || strings.HasPrefix(line, "```") || strings.HasPrefix(line, "~~~") {
			continue
		}
		if isHeading && kind != "code" {
			if heading == "" {
				heading = line
			}
			continue
		}
		return clip(spaceRe.ReplaceAllString(line, " "), 160)
	}
	return clip(heading, 160)
}

// around cuts text to the characters around byte offset at, on rune boundaries, with its
// whitespace collapsed.
func around(text string, at, before, after int) string {
	start := at
	for n := 0; start > 0 && n < before; n++ {
		_, size := utf8.DecodeLastRuneInString(text[:start])
		start -= size
	}
	end := at
	for n := 0; end < len(text) && n < after; n++ {
		_, size := utf8.DecodeRuneInString(text[end:])
		end += size
	}
	out := strings.TrimSpace(spaceRe.ReplaceAllString(headingRe.ReplaceAllString(text[start:end], "$1"), " "))
	if start > 0 {
		out = "…" + out
	}
	if end < len(text) {
		out += "…"
	}
	return out
}

func clip(s string, n int) string {
	if utf8.RuneCountInString(s) <= n {
		return s
	}
	r := []rune(s)
	return strings.TrimSpace(string(r[:n-1])) + "…"
}

func contains(list []string, s string) bool {
	for _, x := range list {
		if x == s {
			return true
		}
	}
	return false
}

// DeleteArtifacts removes artifacts of one project with all their versions, at once and
// for good. It is all or nothing: if any id isn't an artifact of this project, nothing is
// deleted and the result is ErrNotFound. It returns what it deleted (without content) and
// the blobs only those artifacts referred to (the caller removes their files).
func (s *Store) DeleteArtifacts(projectID string, ids []string) (deleted []Artifact, orphanBlobs []string, err error) {
	seen := map[string]bool{}
	var uniq []string
	for _, id := range ids {
		if id != "" && !seen[id] {
			seen[id] = true
			uniq = append(uniq, id)
		}
	}
	if len(uniq) == 0 {
		return nil, nil, fmt.Errorf("no artifact ids given")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.Begin()
	if err != nil {
		return nil, nil, err
	}
	defer tx.Rollback()
	in, args := inList(uniq)
	scoped := append(args, projectID)
	rows, err := tx.Query(`SELECT id,project_id,thread_id,kind,title,version,created,updated FROM artifacts WHERE id IN `+in+` AND project_id=?`, scoped...)
	if err != nil {
		return nil, nil, err
	}
	found := map[string]bool{}
	for rows.Next() {
		var a Artifact
		if err := rows.Scan(&a.ID, &a.ProjectID, &a.ThreadID, &a.Kind, &a.Title, &a.Version, &a.Created, &a.Updated); err != nil {
			rows.Close()
			return nil, nil, err
		}
		found[a.ID] = true
		deleted = append(deleted, a)
	}
	rows.Close()
	var missing []string
	for _, id := range uniq {
		if !found[id] {
			missing = append(missing, id)
		}
	}
	if len(missing) > 0 {
		return nil, nil, fmt.Errorf("%w: no artifact %s in this project", ErrNotFound, strings.Join(missing, ", "))
	}
	// blobs these artifacts mention, checked again once they're gone
	candidates := map[string]bool{}
	vrows, err := tx.Query(`SELECT content FROM artifact_versions WHERE artifact_id IN `+in, args...)
	if err != nil {
		return nil, nil, err
	}
	for vrows.Next() {
		var c string
		if vrows.Scan(&c) == nil {
			for _, sha := range shaRefRe.FindAllString(c, -1) {
				candidates[sha] = true
			}
		}
	}
	vrows.Close()
	if _, err := tx.Exec(`DELETE FROM artifact_versions WHERE artifact_id IN `+in, args...); err != nil {
		return nil, nil, err
	}
	if _, err := tx.Exec(`DELETE FROM artifacts WHERE id IN `+in+` AND project_id=?`, scoped...); err != nil {
		return nil, nil, err
	}
	for sha := range candidates {
		var one int
		if tx.QueryRow(`SELECT 1 FROM blobs WHERE sha=?`, sha).Scan(&one) != nil {
			continue // not a blob (some other id)
		}
		if tx.QueryRow(`SELECT 1 FROM events WHERE payload LIKE ? LIMIT 1`, "%"+sha+"%").Scan(&one) == sql.ErrNoRows &&
			tx.QueryRow(`SELECT 1 FROM artifact_versions WHERE content LIKE ? LIMIT 1`, "%"+sha+"%").Scan(&one) == sql.ErrNoRows {
			if _, err := tx.Exec(`DELETE FROM blobs WHERE sha=?`, sha); err != nil {
				return nil, nil, err
			}
			orphanBlobs = append(orphanBlobs, sha)
		}
	}
	return deleted, orphanBlobs, tx.Commit()
}
