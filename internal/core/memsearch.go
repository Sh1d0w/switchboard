package core

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"log"
	"math"
	"net/url"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"time"
	"unicode"

	"switchboard/internal/store"
)

// Memory search is hybrid: BM25 over the memory's chunks (SQLite FTS5, always on) and, when
// an embedding model is set (Settings > Models > Memory search), cosine similarity over their
// vectors. The two rankings are merged with Reciprocal Rank Fusion. Without a model, or when
// it can't be reached, search is BM25 alone.

const embeddingModelKey = "memory_embedding_model"

var memoryIndexed sync.Map // project id -> true once indexed from disk in this process

// ---------- chunking and indexing ----------

const maxChunk = 1200

// chunkMarkdown splits a memory file into heading-sized chunks: a heading starts a new one,
// and long sections split at paragraph breaks. Each chunk keeps its heading path.
func chunkMarkdown(path, text string) []store.MemoryChunk {
	var out []store.MemoryChunk
	var headings []string
	var body []string
	start := 0
	flush := func() {
		b := strings.TrimSpace(strings.Join(body, "\n"))
		if b != "" {
			sum := sha256.Sum256([]byte(path + "\x00" + strings.Join(headings, " › ") + "\x00" + b))
			out = append(out, store.MemoryChunk{Path: path, Line: start, Heading: strings.Join(headings, " › "), Body: b, Hash: hex.EncodeToString(sum[:16])})
		}
		body = body[:0]
	}
	size := 0
	for i, line := range strings.Split(text, "\n") {
		if level := headingLevel(line); level > 0 {
			flush()
			if level <= len(headings) {
				headings = headings[:level-1]
			}
			for len(headings) < level-1 {
				headings = append(headings, "")
			}
			headings = append(headings, strings.TrimSpace(strings.TrimLeft(line, "#")))
			size = 0
			continue
		}
		blank := strings.TrimSpace(line) == ""
		if blank && size > maxChunk {
			flush()
			size = 0
			continue
		}
		if len(body) == 0 {
			if blank {
				continue // a chunk starts at its first text
			}
			start = i + 1
		}
		body = append(body, line)
		size += len(line) + 1
	}
	flush()
	return out
}

func headingLevel(line string) int {
	n := 0
	for n < len(line) && n < 6 && line[n] == '#' {
		n++
	}
	if n > 0 && n < len(line) && line[n] == ' ' {
		return n
	}
	return 0
}

// indexMemoryFile re-indexes one file after a write or delete, then embeds new chunks.
func (e *Engine) indexMemoryFile(projectID, rel string) {
	b, err := os.ReadFile(filepath.Join(e.memoryDir(projectID), rel))
	var chunks []store.MemoryChunk
	if err == nil {
		chunks = chunkMarkdown(rel, string(b))
	}
	if err := e.st.ReplaceMemoryChunks(projectID, rel, chunks); err != nil {
		log.Printf("memory index %s/%s: %v", projectID, rel, err)
	}
	go e.embedMemory()
}

// ensureMemoryIndex builds a project's index from its files once per process (files may
// have changed while the daemon was off).
func (e *Engine) ensureMemoryIndex(projectID string) error {
	if _, ok := memoryIndexed.Load(projectID); ok {
		return nil
	}
	l := e.lock("memory:" + projectID)
	l.Lock()
	defer l.Unlock()
	files, err := e.MemoryList(projectID)
	if err != nil {
		return err
	}
	var all []store.MemoryChunk
	for _, f := range files {
		b, err := os.ReadFile(filepath.Join(e.memoryDir(projectID), f))
		if err == nil {
			all = append(all, chunkMarkdown(f, string(b))...)
		}
	}
	if err := e.st.ReplaceMemoryChunks(projectID, "", all); err != nil {
		return err
	}
	memoryIndexed.Store(projectID, true)
	go e.embedMemory()
	return nil
}

// ---------- search ----------

type MemoryHit struct {
	Path    string `json:"path"`
	Line    int    `json:"line"`
	Heading string `json:"heading"`
	Text    string `json:"text"`
}

// MemorySearch finds the memory chunks that best answer q.
func (e *Engine) MemorySearch(ctx context.Context, projectID, q string, limit int) ([]MemoryHit, error) {
	if err := e.ensureMemoryIndex(projectID); err != nil {
		return nil, err
	}
	const pool = 40
	ranked := [][]int64{}
	byID := map[int64]store.MemoryChunk{}

	if match := ftsQuery(q); match != "" {
		hits, err := e.st.SearchMemoryText(projectID, match, pool)
		if err != nil {
			return nil, err
		}
		var ids []int64
		for _, h := range hits {
			ids = append(ids, h.ID)
			byID[h.ID] = h
		}
		ranked = append(ranked, ids)
	}
	if ids := e.vectorSearch(ctx, projectID, q, pool); len(ids) > 0 {
		ranked = append(ranked, ids)
		chunks, err := e.st.MemoryChunks(projectID) // the texts of chunks only meaning found
		if err != nil {
			return nil, err
		}
		for _, c := range chunks {
			if _, ok := byID[c.ID]; !ok {
				byID[c.ID] = c
			}
		}
	}
	out := []MemoryHit{}
	for _, id := range fuse(ranked, limit) {
		c := byID[id]
		out = append(out, MemoryHit{Path: c.Path, Line: c.Line, Heading: c.Heading, Text: clip(c.Body, 700)})
	}
	return out, nil
}

// ftsQuery turns free text into an FTS5 query: each word, quoted (no FTS syntax from the
// caller), prefix-matched, any of them.
func ftsQuery(q string) string {
	var terms []string
	for _, w := range strings.FieldsFunc(strings.ToLower(q), func(r rune) bool { return !unicode.IsLetter(r) && !unicode.IsDigit(r) && r != '_' }) {
		if len([]rune(w)) >= 2 {
			terms = append(terms, `"`+w+`"*`)
		}
	}
	return strings.Join(terms, " OR ")
}

// fuse merges rankings with Reciprocal Rank Fusion (k = 60).
func fuse(rankings [][]int64, limit int) []int64 {
	score := map[int64]float64{}
	for _, r := range rankings {
		for i, id := range r {
			score[id] += 1 / float64(60+i+1)
		}
	}
	ids := make([]int64, 0, len(score))
	for id := range score {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(a, b int) bool {
		if score[ids[a]] != score[ids[b]] {
			return score[ids[a]] > score[ids[b]]
		}
		return ids[a] < ids[b]
	})
	if len(ids) > limit {
		ids = ids[:limit]
	}
	return ids
}

// ---------- embeddings ----------

// embeddingModel is the model memory is embedded with, if one is set and still exists.
func (e *Engine) embeddingModel() (*store.Model, *store.Provider) {
	id := e.st.Setting(embeddingModelKey)
	if id == "" {
		return nil, nil
	}
	m, err := e.st.Model(id)
	if err != nil {
		return nil, nil
	}
	pv, err := e.st.Provider(m.ProviderID)
	if err != nil {
		return nil, nil
	}
	return m, pv
}

// vectorSearch ranks a project's chunks by similarity to q (nil without a model).
func (e *Engine) vectorSearch(ctx context.Context, projectID, q string, limit int) []int64 {
	m, pv := e.embeddingModel()
	if m == nil {
		return nil
	}
	vecs, err := e.st.MemoryVectors(projectID, m.ID)
	if err != nil || len(vecs) == 0 {
		return nil
	}
	ctx, cancel := context.WithTimeout(ctx, 5*time.Second)
	defer cancel()
	qv, err := embedTexts(ctx, pv, m.Name, []string{queryText(m.Name, q)})
	if err != nil || len(qv) != 1 {
		return nil // keyword results still come back
	}
	type scored struct {
		id    int64
		score float64
	}
	var all []scored
	for id, v := range vecs {
		if len(v) == len(qv[0]) {
			all = append(all, scored{id, dot(v, qv[0])})
		}
	}
	sort.Slice(all, func(a, b int) bool { return all[a].score > all[b].score })
	var ids []int64
	for i := 0; i < len(all) && i < limit; i++ {
		ids = append(ids, all[i].id)
	}
	return ids
}

// Some embedding models are trained with a prefix telling queries and documents apart.
func queryText(model, q string) string {
	switch m := strings.ToLower(model); {
	case strings.Contains(m, "qwen3-embedding"):
		return "Instruct: Given a question, retrieve project notes that answer it\nQuery: " + q
	case strings.Contains(m, "nomic-embed"):
		return "search_query: " + q
	case strings.Contains(m, "embeddinggemma"):
		return "task: search result | query: " + q
	}
	return q
}

func documentText(model string, c store.MemoryChunk) string {
	text := c.Body
	if c.Heading != "" {
		text = c.Heading + "\n" + text
	}
	switch m := strings.ToLower(model); {
	case strings.Contains(m, "nomic-embed"):
		return "search_document: " + text
	case strings.Contains(m, "embeddinggemma"):
		return "title: " + strings.TrimSuffix(c.Path, ".md") + " | text: " + text
	}
	return text
}

var embedMu sync.Mutex // one embedding pass at a time

// embedMemory embeds every chunk the current model hasn't seen, in batches.
func (e *Engine) embedMemory() {
	if !embedMu.TryLock() {
		return
	}
	defer embedMu.Unlock()
	m, pv := e.embeddingModel()
	if m == nil {
		return
	}
	for {
		chunks, err := e.st.ChunksWithoutVector(m.ID, 32)
		if err != nil || len(chunks) == 0 {
			return
		}
		texts := make([]string, len(chunks))
		for i, c := range chunks {
			texts[i] = documentText(m.Name, c)
		}
		ctx, cancel := context.WithTimeout(context.Background(), 2*time.Minute)
		vecs, err := embedTexts(ctx, pv, m.Name, texts)
		cancel()
		if err != nil || len(vecs) != len(chunks) {
			log.Printf("memory embeddings with %s: %v", m.ID, err)
			return // tried again on the next write or search setting change
		}
		for i, c := range chunks {
			if err := e.st.PutMemoryVector(c.Hash, m.ID, vecs[i]); err != nil {
				return
			}
		}
	}
}

// embedTexts asks a provider for normalised embedding vectors.
func embedTexts(ctx context.Context, pv *store.Provider, model string, texts []string) ([][]float32, error) {
	var out [][]float32
	switch pv.Kind {
	case KindGoogle:
		reqs := make([]map[string]any, len(texts))
		for i, t := range texts {
			reqs[i] = map[string]any{"model": "models/" + model, "content": map[string]any{"parts": []map[string]string{{"text": t}}}}
		}
		b, err := providerRequest(ctx, pv, "POST", "/models/"+url.PathEscape(model)+":batchEmbedContents", map[string]any{"requests": reqs})
		if err != nil {
			return nil, err
		}
		var r struct {
			Embeddings []struct {
				Values []float32 `json:"values"`
			} `json:"embeddings"`
		}
		if err := json.Unmarshal(b, &r); err != nil {
			return nil, err
		}
		for _, x := range r.Embeddings {
			out = append(out, x.Values)
		}
	case KindAnthropic:
		return nil, fmt.Errorf("Anthropic has no embeddings API; pick a model from another provider")
	default: // OpenAI and compatible servers (vLLM, llama.cpp, Ollama…)
		b, err := providerRequest(ctx, pv, "POST", "/embeddings", map[string]any{"model": model, "input": texts})
		if err != nil {
			return nil, err
		}
		var r struct {
			Data []struct {
				Index     int       `json:"index"`
				Embedding []float32 `json:"embedding"`
			} `json:"data"`
		}
		if err := json.Unmarshal(b, &r); err != nil {
			return nil, err
		}
		out = make([][]float32, len(r.Data))
		for _, d := range r.Data {
			if d.Index < 0 || d.Index >= len(out) {
				return nil, fmt.Errorf("embedding index out of range")
			}
			out[d.Index] = d.Embedding
		}
	}
	for i := range out {
		if len(out[i]) == 0 {
			return nil, fmt.Errorf("empty embedding")
		}
		normalise(out[i])
	}
	return out, nil
}

func normalise(v []float32) {
	var n float64
	for _, x := range v {
		n += float64(x) * float64(x)
	}
	if n = math.Sqrt(n); n > 0 {
		for i := range v {
			v[i] = float32(float64(v[i]) / n)
		}
	}
}

func dot(a, b []float32) float64 {
	var s float64
	for i := range a {
		s += float64(a[i]) * float64(b[i])
	}
	return s
}

// ---------- settings ----------

type MemorySearchStatus struct {
	EmbeddingModel string `json:"embedding_model"`
	Chunks         int    `json:"chunks"`
	Embedded       int    `json:"embedded"`
}

func (e *Engine) MemorySearchStatus() (MemorySearchStatus, error) {
	st := MemorySearchStatus{EmbeddingModel: e.st.Setting(embeddingModelKey)}
	var err error
	st.Chunks, st.Embedded, err = e.st.MemoryIndexCounts(st.EmbeddingModel)
	return st, err
}

// SetEmbeddingModel picks the model memory is embedded with ("" for keyword search only),
// checks it answers, and embeds every project's memory in the background.
func (e *Engine) SetEmbeddingModel(ctx context.Context, modelID string) error {
	if modelID != "" {
		m, err := e.st.Model(modelID)
		if err != nil {
			return err
		}
		pv, err := e.st.Provider(m.ProviderID)
		if err != nil {
			return err
		}
		if _, err := embedTexts(ctx, pv, m.Name, []string{"test"}); err != nil {
			return fmt.Errorf("%s can't make embeddings: %v", m.Name, err)
		}
	}
	if err := e.st.SetSetting(embeddingModelKey, modelID); err != nil {
		return err
	}
	if modelID != "" {
		ps, _ := e.st.Projects()
		for _, p := range ps {
			_ = e.ensureMemoryIndex(p.ID)
		}
		go e.embedMemory()
	}
	return nil
}
