package core

import (
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

// A model request is counted even when the vendor reports no usage (a local server without
// usage chunks): a row of zeros says a request went unmetered. Counting tokens costs
// nothing and is no request.
func TestGatewayCountsRequestsWithoutUsage(t *testing.T) {
	for _, c := range []struct {
		kind, prefix, path, body string
		requests                 int64
	}{
		{KindCompatible, "/v1", "/v1/chat/completions", `{"choices":[{"message":{"content":"x"}}]}`, 1},
		{KindAnthropic, "/v1", "/v1/messages/count_tokens", `{"input_tokens":1200}`, 0},
		{KindGoogle, "/v1beta", "/v1beta/models/m1:countTokens", `{"totalTokens":1200}`, 0},
	} {
		t.Run(c.path, func(t *testing.T) {
			e := newTestEngine(t)
			srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				w.Header().Set("Content-Type", "application/json")
				_, _ = w.Write([]byte(c.body))
			}))
			t.Cleanup(srv.Close)
			th := chatOn(t, e, c.kind, srv.URL+c.prefix, "k")
			rec := httptest.NewRecorder()
			newGateway(e, th.ID).ServeHTTP(rec, httptest.NewRequest("POST", c.path, strings.NewReader(`{}`)))
			if rec.Code != 200 {
				t.Fatalf("gateway: %d %s", rec.Code, rec.Body)
			}
			u, err := e.Usage(1)
			if err != nil {
				t.Fatal(err)
			}
			var n int64
			for _, r := range u {
				n += r.Requests
			}
			if n != c.requests {
				t.Fatalf("requests counted %d, want %d (%+v)", n, c.requests, u)
			}
		})
	}
}
