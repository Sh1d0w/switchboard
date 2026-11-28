package backup

import (
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/xml"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"slices"
	"strconv"
	"strings"
	"sync"
	"testing"
	"time"
)

// fakeS3 is a path-style S3 for tests. It checks what it can without sharing the client's
// signer: every request carries a SigV4 Authorization header for the right key and scope,
// and x-amz-content-sha256 matches the body it got.
type fakeS3 struct {
	mu        sync.Mutex
	bucket    string
	objects   map[string][]byte
	uploads   map[string]map[int][]byte
	aborted   int
	failParts int // fail this many part uploads with a 500 (retries must cope)
	completes int
	t         *testing.T
}

func newFakeS3(t *testing.T) (*fakeS3, *httptest.Server) {
	f := &fakeS3{bucket: "bkt", objects: map[string][]byte{}, uploads: map[string]map[int][]byte{}, t: t}
	srv := httptest.NewServer(f)
	t.Cleanup(srv.Close)
	return f, srv
}

func (f *fakeS3) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	body, _ := io.ReadAll(r.Body)
	auth := r.Header.Get("Authorization")
	if !strings.HasPrefix(auth, "AWS4-HMAC-SHA256 Credential=AK/") || !strings.Contains(auth, "/us-east-1/s3/aws4_request") || !strings.Contains(auth, "x-amz-content-sha256") {
		http.Error(w, "<Error><Code>AccessDenied</Code></Error>", 403)
		return
	}
	sum := sha256.Sum256(body)
	if got := r.Header.Get("X-Amz-Content-Sha256"); got != hex.EncodeToString(sum[:]) {
		f.t.Errorf("%s %s: payload hash %s doesn't match the body", r.Method, r.URL, got)
		http.Error(w, "<Error><Code>XAmzContentSHA256Mismatch</Code></Error>", 400)
		return
	}
	f.mu.Lock()
	defer f.mu.Unlock()
	path := strings.TrimPrefix(r.URL.Path, "/"+f.bucket)
	key := strings.TrimPrefix(path, "/")
	q := r.URL.Query()
	switch {
	case r.Method == "GET" && key == "" && q.Get("list-type") == "2":
		var keys []string
		for k := range f.objects {
			if strings.HasPrefix(k, q.Get("prefix")) {
				keys = append(keys, k)
			}
		}
		slices.Sort(keys)
		start := 0
		if tok := q.Get("continuation-token"); tok != "" {
			start, _ = strconv.Atoi(tok)
		}
		end := min(start+2, len(keys)) // tiny pages, so paging is exercised
		var b strings.Builder
		b.WriteString("<ListBucketResult>")
		for _, k := range keys[start:end] {
			fmt.Fprintf(&b, "<Contents><Key>%s</Key><Size>%d</Size><LastModified>2026-11-28T10:00:00.000Z</LastModified></Contents>", k, len(f.objects[k]))
		}
		if end < len(keys) {
			fmt.Fprintf(&b, "<IsTruncated>true</IsTruncated><NextContinuationToken>%d</NextContinuationToken>", end)
		}
		b.WriteString("</ListBucketResult>")
		_, _ = io.WriteString(w, b.String())
	case r.Method == "POST" && q.Has("uploads"):
		id := fmt.Sprintf("up%d", len(f.uploads)+1)
		f.uploads[id] = map[int][]byte{}
		fmt.Fprintf(w, "<InitiateMultipartUploadResult><UploadId>%s</UploadId></InitiateMultipartUploadResult>", id)
	case r.Method == "PUT" && q.Get("uploadId") != "":
		if f.failParts > 0 {
			f.failParts--
			http.Error(w, "<Error><Code>InternalError</Code></Error>", 500)
			return
		}
		n, _ := strconv.Atoi(q.Get("partNumber"))
		f.uploads[q.Get("uploadId")][n] = body
		w.Header().Set("ETag", fmt.Sprintf(`"e%d"`, n))
	case r.Method == "POST" && q.Get("uploadId") != "":
		var req struct {
			Parts []struct {
				Number int    `xml:"PartNumber"`
				ETag   string `xml:"ETag"`
			} `xml:"Part"`
		}
		_ = xml.Unmarshal(body, &req)
		parts := f.uploads[q.Get("uploadId")]
		var all []byte
		for i, p := range req.Parts {
			if p.Number != i+1 || p.ETag != fmt.Sprintf(`"e%d"`, p.Number) {
				http.Error(w, "<Error><Code>InvalidPart</Code></Error>", 400)
				return
			}
			all = append(all, parts[p.Number]...)
		}
		f.objects[key] = all
		f.completes++
		delete(f.uploads, q.Get("uploadId"))
		_, _ = io.WriteString(w, "<CompleteMultipartUploadResult/>")
	case r.Method == "DELETE" && q.Get("uploadId") != "":
		delete(f.uploads, q.Get("uploadId"))
		f.aborted++
		w.WriteHeader(204)
	case r.Method == "PUT":
		f.objects[key] = body
	case r.Method == "GET":
		b, ok := f.objects[key]
		if !ok {
			http.Error(w, "<Error><Code>NoSuchKey</Code></Error>", 404)
			return
		}
		w.Header().Set("Content-Length", strconv.Itoa(len(b)))
		_, _ = w.Write(b)
	case r.Method == "DELETE":
		delete(f.objects, key)
		w.WriteHeader(204)
	default:
		http.Error(w, "<Error><Code>NotImplemented</Code></Error>", 501)
	}
}

func testClient(t *testing.T, srv *httptest.Server) *Client {
	c, err := NewClient(S3Config{Endpoint: srv.URL, Bucket: "bkt", Prefix: "sb", AccessKey: "AK", SecretKey: "SK", PathStyle: true})
	if err != nil {
		t.Fatal(err)
	}
	c.PartSize = 1000
	c.retry = time.Millisecond
	return c
}

func TestS3Multipart(t *testing.T) {
	f, srv := newFakeS3(t)
	c := testClient(t, srv)
	ctx := context.Background()
	data := bytes.Repeat([]byte("0123456789abcdef"), 260) // 4160 bytes: 5 parts of 1000
	f.failParts = 1                                       // the first part's first try fails
	var seen int64
	n, err := c.Put(ctx, "sb/big", bytes.NewReader(data), func(b int64) { seen = b })
	if err != nil || n != int64(len(data)) || seen != n {
		t.Fatalf("put: %d %v (progress %d)", n, err, seen)
	}
	if !bytes.Equal(f.objects["sb/big"], data) || f.completes != 1 {
		t.Fatal("multipart object differs")
	}
	// small: a single PUT
	if _, err := c.Put(ctx, "sb/small", strings.NewReader("hi"), nil); err != nil || string(f.objects["sb/small"]) != "hi" {
		t.Fatalf("small put: %v", err)
	}
	rc, size, err := c.Get(ctx, "sb/big")
	if err != nil || size != int64(len(data)) {
		t.Fatalf("get: %v %d", err, size)
	}
	got, _ := io.ReadAll(rc)
	rc.Close()
	if !bytes.Equal(got, data) {
		t.Fatal("get differs")
	}
	for i := range 5 {
		f.objects[fmt.Sprintf("sb/x%d", i)] = []byte("x")
	}
	objs, err := c.List(ctx, "sb/")
	if err != nil || len(objs) != 7 {
		t.Fatalf("list (paged): %d %v", len(objs), err)
	}
	if err := c.Delete(ctx, "sb/big"); err != nil || f.objects["sb/big"] != nil {
		t.Fatalf("delete: %v", err)
	}
	if err := c.Test(ctx); err != nil {
		t.Fatalf("test: %v", err)
	}
}

// A failing upload is aborted, so no parts are left behind.
func TestS3MultipartAbort(t *testing.T) {
	f, srv := newFakeS3(t)
	c := testClient(t, srv)
	f.failParts = 100
	_, err := c.Put(context.Background(), "sb/big", bytes.NewReader(make([]byte, 3500)), nil)
	if err == nil || !strings.Contains(err.Error(), "InternalError") {
		t.Fatalf("got %v", err)
	}
	if f.aborted != 1 || len(f.uploads) != 0 {
		t.Fatalf("aborted %d, open uploads %d", f.aborted, len(f.uploads))
	}
	// a reader failing midway aborts too
	f.failParts = 0
	_, err = c.Put(context.Background(), "sb/big", io.MultiReader(bytes.NewReader(make([]byte, 1500)), errReader{}), nil)
	if err == nil || f.aborted != 2 {
		t.Fatalf("reader failure: %v, aborted %d", err, f.aborted)
	}
}

type errReader struct{}

func (errReader) Read([]byte) (int, error) { return 0, fmt.Errorf("source broke") }

func TestS3Errors(t *testing.T) {
	_, srv := newFakeS3(t)
	c, _ := NewClient(S3Config{Endpoint: srv.URL, Bucket: "bkt", AccessKey: "WRONG", SecretKey: "SK", PathStyle: true})
	c.retry = time.Millisecond
	err := c.Test(context.Background())
	if err == nil || !strings.Contains(err.Error(), "AccessDenied") || strings.Contains(err.Error(), "SK") {
		t.Fatalf("got %v", err)
	}
}

func TestS3ConfigChecks(t *testing.T) {
	bad := []S3Config{
		{Endpoint: "http://s3.example.com", Bucket: "bk1", AccessKey: "a", SecretKey: "b"}, // plain http on the internet
		{Endpoint: "https://s3.example.com/path", Bucket: "bk1", AccessKey: "a", SecretKey: "b"},
		{Endpoint: "https://s3.example.com", Bucket: "B", AccessKey: "a", SecretKey: "b"},
		{Endpoint: "https://s3.example.com", Bucket: "bk1", AccessKey: "", SecretKey: "b"},
		{Endpoint: "https://u:p@s3.example.com", Bucket: "bk1", AccessKey: "a", SecretKey: "b"},
	}
	for _, c := range bad {
		if err := c.Normalize(); err == nil {
			t.Errorf("accepted %+v", c)
		}
	}
	good := S3Config{Endpoint: "http://192.168.1.5:9000/", Bucket: "bk1", Prefix: "/a/b/", AccessKey: "a", SecretKey: "b"}
	if err := good.Normalize(); err != nil || good.Prefix != "a/b/" || good.Region != "us-east-1" {
		t.Fatalf("%v %+v", err, good)
	}
	vh, _ := NewClient(S3Config{Endpoint: "https://s3.eu-central-1.amazonaws.com", Bucket: "bk1", AccessKey: "a", SecretKey: "b"})
	if u := vh.url("p/k", nil).String(); u != "https://bk1.s3.eu-central-1.amazonaws.com/p/k" {
		t.Fatal(u)
	}
}

func TestNames(t *testing.T) {
	at := time.Date(2026, 11, 28, 9, 5, 7, 0, time.UTC)
	n := ObjectName(at, 12, "0.1.0.r57.g1e2/76b0")
	if n != "switchboard-20261128T090507Z-s12-0.1.0.r57.g1e2_76b0.sbbk" {
		t.Fatal(n)
	}
	objs := []Object{
		{Key: "p/" + ObjectName(at, 12, "a"), Size: 5},
		{Key: "p/" + ObjectName(at.Add(time.Hour), 12, "a"), Size: 6},
		{Key: "p/" + ObjectName(at.Add(-time.Hour), 11, "a"), Size: 7},
		{Key: "p/other.txt"},
		{Key: "p/sub/" + ObjectName(at, 12, "a")},
	}
	l := Backups(objs, "p/")
	if len(l) != 3 || l[0].Size != 6 || l[2].Schema != 11 {
		t.Fatalf("%+v", l)
	}
	if ex := Expired(l, 2); len(ex) != 1 || ex[0].Size != 7 {
		t.Fatalf("%+v", ex)
	}
}
