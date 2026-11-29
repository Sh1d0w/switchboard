package core

import (
	"encoding/json"
	"testing"

	"switchboard/internal/store"
)

// Agents use their model's whole window and compact at 85% of it; the coordinator's window
// is capped at 64k (its conversation lives long). OpenCode compacts at input − reserved.
func TestWorkingContext(t *testing.T) {
	e := newTestEngine(t)
	pv, _ := e.st.CreateProvider("local", "openai-compatible", "http://127.0.0.1:1/v1", "")
	_ = e.st.SyncModels(pv.ID, []string{"big"}, map[string]store.Caps{"big": {Context: 1_000_000}})
	p := &store.Project{Name: "demo", DefaultModel: pv.ID + "/big"}
	_ = e.st.CreateProject(p)
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", ModelID: pv.ID + "/big"}
	_ = e.st.CreateThread(lead)
	agent := &store.Thread{ProjectID: p.ID, Kind: "sub", ParentID: lead.ID, ModelID: pv.ID + "/big"}
	_ = e.st.CreateThread(agent)
	for _, c := range []struct {
		th                        *store.Thread
		context, compactsAtMost int
	}{{agent, 1_000_000, 850_000}, {lead, 64_000, 54_400}} {
		files, err := e.agentFiles(p, c.th)
		if err != nil {
			t.Fatal(err)
		}
		var cfg struct {
			Provider map[string]struct {
				Models map[string]struct {
					Limit map[string]int `json:"limit"`
				} `json:"models"`
			} `json:"provider"`
			Compaction struct {
				Reserved int `json:"reserved"`
			} `json:"compaction"`
		}
		if err := json.Unmarshal([]byte(files["opencode.json"]), &cfg); err != nil {
			t.Fatal(err)
		}
		lim := cfg.Provider["sb"].Models["big"].Limit
		at := lim["input"] - cfg.Compaction.Reserved
		if lim["context"] != c.context || lim["input"] != c.context || at > c.compactsAtMost || at < c.compactsAtMost*3/4 {
			t.Errorf("%s: limit %v, reserved %d: compacts at %d", c.th.Kind, lim, cfg.Compaction.Reserved, at)
		}
	}
}
