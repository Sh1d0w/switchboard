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
