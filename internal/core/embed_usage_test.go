package core

import (
	"context"
	"net/http"
	"net/http/httptest"
	"testing"
)

// Memory search's embeddings are spend like any other model request.
func TestEmbeddingsAreMetered(t *testing.T) {
	e := newTestEngine(t)
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(`{"data":[{"index":0,"embedding":[0.6,0.8]},{"index":1,"embedding":[1,0]}],"usage":{"prompt_tokens":42,"total_tokens":42}}`))
	}))
	t.Cleanup(srv.Close)
	th := chatOn(t, e, KindCompatible, srv.URL+"/v1", "k")
	if err := e.st.SetModelPrices(th.ModelID, 0.1, 0, 0); err != nil {
		t.Fatal(err)
	}
	m, err := e.st.Model(th.ModelID)
	if err != nil {
		t.Fatal(err)
	}
	pv, err := e.st.Provider(m.ProviderID)
	if err != nil {
		t.Fatal(err)
	}
	vecs, err := e.embed(context.Background(), th.ProjectID, m, pv, []string{"a", "b"})
	if err != nil || len(vecs) != 2 {
		t.Fatalf("%v %v", vecs, err)
	}
	u, _ := e.Usage(1)
	if len(u) != 1 || u[0].Input != 42 || u[0].ProjectID != th.ProjectID || u[0].Requests != 1 {
		t.Fatalf("usage %+v", u)
	}
	if want := 42 * 0.1 / 1e6; u[0].Cost < want*0.999 || u[0].Cost > want*1.001 {
		t.Fatalf("cost %v, want %v", u[0].Cost, want)
	}
}
