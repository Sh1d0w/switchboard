package core

import "testing"

func TestShapeBody(t *testing.T) {
	for _, c := range []struct {
		name, kind, suffix, body, effort, tier, want string
	}{
		{"anthropic: effort merged, other output_config keys and the order kept", KindAnthropic, "/messages",
			`{"model":"claude-opus-5-5","output_config":{"task_budget":{"type":"tokens","total":20000},"effort":"high"},"max_tokens":32000,"messages":[{"role":"user","content":"x"}]}`,
			"low", "",
			`{"model":"claude-opus-5-5","output_config":{"effort":"low","task_budget":{"type":"tokens","total":20000}},"max_tokens":32000,"messages":[{"role":"user","content":"x"}]}`},
		{"anthropic: output_config made", KindAnthropic, "/messages",
			`{"model":"m","thinking":{"type":"adaptive"},"max_tokens":1.0e4}`, "max", "",
			`{"model":"m","thinking":{"type":"adaptive"},"max_tokens":1.0e4,"output_config":{"effort":"max"}}`},
		{"anthropic: another spelling replaced, never sent twice", KindAnthropic, "/messages",
			`{"model":"m","Output_Config":{"format":{"type":"json"}}}`, "high", "",
			`{"model":"m","output_config":{"effort":"high","format":{"type":"json"}}}`},
		{"anthropic: count_tokens untouched", KindAnthropic, "/messages/count_tokens",
			`{"model":"m"}`, "high", "", `{"model":"m"}`},
		{"anthropic: no tier on Anthropic", KindAnthropic, "/messages",
			` {"model":"m"} `, "", "flex", ` {"model":"m"} `},
		{"openrouter: effort over max_tokens, tier added", KindOpenRouter, "/chat/completions",
			`{"model":"a/b","reasoning":{"max_tokens":8000,"exclude":false},"messages":[],"stream":true}`, "medium", "flex",
			`{"model":"a/b","reasoning":{"effort":"medium","exclude":false},"messages":[],"stream":true,"service_tier":"flex"}`},
		{"openrouter: effort turns reasoning on", KindOpenRouter, "/chat/completions",
			`{"model":"a/b","reasoning":{"enabled":false}}`, "low", "",
			`{"model":"a/b","reasoning":{"effort":"low"}}`},
		{"openrouter: tier alone", KindOpenRouter, "/chat/completions",
			`{"model":"a/b","reasoning":{"effort":"high"}}`, "", "priority",
			`{"model":"a/b","reasoning":{"effort":"high"},"service_tier":"priority"}`},
		{"openrouter: nothing to add, the same bytes", KindOpenRouter, "/chat/completions",
			"{\"model\" : \"a/b\",\n \"n\":1.50}", "", "", "{\"model\" : \"a/b\",\n \"n\":1.50}"},
		{"openai: untouched", KindOpenAI, "/chat/completions", `{"model":"gpt"}`, "high", "flex", `{"model":"gpt"}`},
	} {
		got, err := shapeBody(c.kind, c.suffix, []byte(c.body), c.effort, c.tier)
		if err != nil || string(got) != c.want {
			t.Errorf("%s:\n got %s (%v)\nwant %s", c.name, got, err, c.want)
		}
	}
	if _, err := shapeBody(KindAnthropic, "/messages", []byte(`[1]`), "high", ""); err == nil {
		t.Error("a body that isn't an object was shaped")
	}
}
