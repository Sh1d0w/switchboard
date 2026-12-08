package core

import (
	"encoding/json"
	"net/http/httptest"
	"runtime"
	"strings"
	"testing"
)

// A machine whose hello is refused (another build or runner) is served as outdated: one on
// this CPU updates itself (self_update), one on another CPU can't ("update it by hand"). A
// hello that fits clears it.
func TestMachineOutdated(t *testing.T) {
	e := newTestEngine(t)
	m, tok, err := e.st.CreateMachine("box", nil, 2)
	if err != nil {
		t.Fatal(err)
	}
	hello := func(version, build, arch string) int {
		body, _ := json.Marshal(map[string]any{"info": map[string]any{"version": version, "build": build, "arch": arch, "hostname": "box"}, "boot": "b"})
		req := httptest.NewRequest("POST", "/machine/v1/hello", strings.NewReader(string(body)))
		req.Header.Set("Authorization", "Bearer "+tok)
		w := httptest.NewRecorder()
		e.MachineAPI().ServeHTTP(w, req)
		return w.Code
	}
	outdated := func() *MachineOutdated {
		t.Helper()
		ms, err := e.Machines()
		if err != nil {
			t.Fatal(err)
		}
		for _, v := range ms {
			if v.ID == m.ID {
				return v.Outdated
			}
		}
		t.Fatal("the machine is not in the pool")
		return nil
	}
	other := "arm64"
	if runtime.GOARCH == "arm64" {
		other = "amd64"
	}
	if c := hello("an-older-runner", "0.1.9", other); c != 409 {
		t.Fatalf("another runner on another CPU: %d", c)
	}
	o := outdated()
	if o == nil || o.SelfUpdate || o.Arch != other || o.Build != "0.1.9" || o.Since == 0 {
		t.Fatalf("another CPU: %+v", o)
	}
	since := o.Since
	_ = hello("an-older-runner", "0.1.9", other) // asking again keeps when it started
	if o := outdated(); o == nil || o.Since != since {
		t.Errorf("asked again: %+v", o)
	}
	b, _ := json.Marshal(MachineView{Outdated: o})
	if !strings.Contains(string(b), `"outdated":{"build":"0.1.9","arch":"`+other+`","self_update":false,"since":`) {
		t.Errorf("json: %s", b)
	}
	if c := hello("an-older-runner", "0.1.9", runtime.GOARCH); c != 409 {
		t.Fatalf("this CPU: %d", c)
	}
	if o := outdated(); o == nil || !o.SelfUpdate {
		t.Errorf("this CPU: %+v", o)
	}
	if c := hello(Version, Build, runtime.GOARCH); c != 200 {
		t.Fatalf("a fitting hello: %d", c)
	}
	if o := outdated(); o != nil {
		t.Errorf("still outdated after a fitting hello: %+v", o)
	}
	if b, _ := json.Marshal(MachineView{}); strings.Contains(string(b), "outdated") {
		t.Errorf("outdated shown while it fits: %s", b)
	}
}
