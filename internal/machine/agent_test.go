package machine

import (
	"testing"

	"switchboard/internal/core"
)

func TestCheckSpec(t *testing.T) {
	good := func() core.ChatSpec {
		return core.ChatSpec{ThreadID: "t0123456789", ProjectID: "pj_0123456789", Branch: "sb/t0123456789",
			Image: core.ImageRequest{ProjectID: "pj_0123456789", BuildSecrets: map[string]string{"NPM_TOKEN": "x"}},
			Env:   []string{"A=1"}, StartSecrets: map[string]string{"UNITY_LICENSE": "x"}, Repos: []string{"app"},
			Policy: core.NetPolicy{Network: "open"}}
	}
	s := good()
	if err := checkSpec(&s); err != nil {
		t.Fatalf("a good spec was refused: %v", err)
	}
	bad := map[string]func(*core.ChatSpec){
		"thread traversal":  func(s *core.ChatSpec) { s.ThreadID = "../../etc" },
		"project traversal": func(s *core.ChatSpec) { s.ProjectID = "../x"; s.Image.ProjectID = "../x" },
		"image elsewhere":   func(s *core.ChatSpec) { s.Image.ProjectID = "pj_other00000" },
		"branch":            func(s *core.ChatSpec) { s.Branch = "sb/../../x" },
		"option branch":     func(s *core.ChatSpec) { s.Branch = "-x" },
		"repo traversal":    func(s *core.ChatSpec) { s.Repos = []string{"../x"} },
		"build secret name": func(s *core.ChatSpec) { s.Image.BuildSecrets = map[string]string{"../x": "y"} },
		"start secret name": func(s *core.ChatSpec) { s.StartSecrets = map[string]string{"a/b": "y"} },
		"env name":          func(s *core.ChatSpec) { s.Env = []string{"A B=1"} },
		"unknown network":   func(s *core.ChatSpec) { s.Policy.Network = "everything" },
	}
	for name, change := range bad {
		s := good()
		change(&s)
		if checkSpec(&s) == nil {
			t.Errorf("%s: accepted", name)
		}
	}
}

func TestSecureServer(t *testing.T) {
	for u, ok := range map[string]bool{"https://box.tail1.ts.net": true, "http://127.0.0.1:7777": true,
		"http://100.101.102.103:7777": true, "http://box.example.com": false, "http://192.168.1.5:7777": false, "ftp://x": false} {
		if (SecureServer(u) == nil) != ok {
			t.Errorf("SecureServer(%q) ok = %v", u, !ok)
		}
	}
}
