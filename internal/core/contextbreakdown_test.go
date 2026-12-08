package core

import (
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// --- classification -----------------------------------------------------------

// bucketOf is one category's estimate as the test sees it.
func sumTokens(b *bucket) int64 { return b.tokens() }

// TestClassifyAnthropic walks an Anthropic /v1/messages body through parse + classify and
// checks every category lands in the right bucket, at the right size: the system prompt
// split from the instructions at the "Instructions from:" marker (OpenCode's date tail
// going back to the system), OpenCode's tools apart from Switchboard's MCP tools, the
// conversation from the tool result.
func TestClassifyAnthropic(t *testing.T) {
	base := strings.Repeat("a", 100)
	agents := strings.Repeat("b", 300)
	instrPrefix := "Instructions from: /p/AGENTS.md\n"
	sysBlock1 := instrPrefix + agents + "\nToday's date: 2026-12-08"
	readTool := map[string]any{"name": "read", "description": strings.Repeat("d", 50), "input_schema": map[string]any{"type": "object"}}
	mcpTool := map[string]any{"name": "switchboard_web_search", "description": strings.Repeat("e", 60), "input_schema": map[string]any{"type": "object"}}
	readBytes, _ := json.Marshal(readTool)
	mcpBytes, _ := json.Marshal(mcpTool)

	body := fmt.Sprintf(`{"model":"claude","system":[{"type":"text","text":%q},{"type":"text","text":%q}],`+
		`"messages":[`+
		`{"role":"user","content":[{"type":"text","text":"hello there"}]},`+
		`{"role":"assistant","content":[{"type":"tool_use","id":"1","name":"read","input":{"path":"src/x.go"}}]},`+
		`{"role":"user","content":[{"type":"tool_result","tool_use_id":"1","content":"the file contents"}]}],`+
		`"tools":[%s,%s]}`, base, sysBlock1, string(readBytes), string(mcpBytes))

	req, err := parseRequest(KindAnthropic, "/messages", []byte(body))
	if err != nil {
		t.Fatal(err)
	}
	est := classifyRequest(KindAnthropic, req)

	// system: the base block (100) plus OpenCode's date tail back from the instructions
	wantSys := int64(len(base) + len("\nToday's date: 2026-12-08"))
	if est.system.bytes != wantSys {
		t.Errorf("system bytes %d, want %d", est.system.bytes, wantSys)
	}
	// instructions: the marker line + the AGENTS.md body, up to (not including) the date tail
	wantInstr := int64(len(instrPrefix) + len(agents))
	if est.instructions.bytes != wantInstr {
		t.Errorf("instructions bytes %d, want %d", est.instructions.bytes, wantInstr)
	}
	if est.agentTools.bytes != int64(len(readBytes)) {
		t.Errorf("agent_tools bytes %d, want %d", est.agentTools.bytes, len(readBytes))
	}
	if est.mcpServers.bytes != int64(len(mcpBytes)) {
		t.Errorf("mcp_tools bytes %d, want %d", est.mcpServers.bytes, len(mcpBytes))
	}
	// conversation: "hello there" (11) + the tool_use input bytes; tool result is separate
	if est.conversation.bytes <= 0 || est.toolResults.bytes == 0 {
		t.Errorf("conversation %d, tool_results %d; both should be counted", est.conversation.bytes, est.toolResults.bytes)
	}
	if sumTokens(&est.toolResults) < int64(len("the file contents"))/4 {
		t.Errorf("tool_results too small: %d", sumTokens(&est.toolResults))
	}
}

// TestClassifyOpenAI does the same for an OpenAI-style /chat/completions body: the system
// prompt is a message, tool results are role:"tool" messages, assistant tool_calls count as
// conversation.
func TestClassifyOpenAI(t *testing.T) {
	agents := strings.Repeat("b", 300)
	sys := "You are base.\nInstructions from: /p/AGENTS.md\n" + agents + "\nToday's date: 2026-12-08"
	readTool := map[string]any{"type": "function", "function": map[string]any{"name": "read", "description": strings.Repeat("d", 50), "parameters": map[string]any{"type": "object"}}}
	mcpTool := map[string]any{"type": "function", "function": map[string]any{"name": "switchboard_web_search", "description": strings.Repeat("e", 60), "parameters": map[string]any{"type": "object"}}}
	readBytes, _ := json.Marshal(readTool)
	mcpBytes, _ := json.Marshal(mcpTool)

	body := fmt.Sprintf(`{"model":"m","messages":[`+
		`{"role":"system","content":%q},`+
		`{"role":"user","content":"hello there"},`+
		`{"role":"assistant","content":null,"tool_calls":[{"id":"1","type":"function","function":{"name":"read","arguments":"{\"path\":\"x\"}"}}]},`+
		`{"role":"tool","tool_call_id":"1","content":"the file contents"}],`+
		`"tools":[%s,%s]}`, sys, string(readBytes), string(mcpBytes))

	req, err := parseRequest(KindCompatible, "/chat/completions", []byte(body))
	if err != nil {
		t.Fatal(err)
	}
	est := classifyRequest(KindCompatible, req)

	if est.instructions.bytes != int64(len("Instructions from: /p/AGENTS.md\n")+len(agents)) {
		t.Errorf("instructions bytes %d, want the marker line + body", est.instructions.bytes)
	}
	if est.system.bytes != int64(len("You are base.\n"))+int64(len("\nToday's date: 2026-12-08")) {
		t.Errorf("system bytes %d, want the base + the date tail", est.system.bytes)
	}
	if est.agentTools.bytes != int64(len(readBytes)) || est.mcpServers.bytes != int64(len(mcpBytes)) {
		t.Errorf("tools: agent %d (want %d), mcp %d (want %d)", est.agentTools.bytes, len(readBytes), est.mcpServers.bytes, len(mcpBytes))
	}
	if est.conversation.bytes <= 0 || est.toolResults.bytes <= 0 {
		t.Errorf("conversation %d, tool_results %d; both should be counted", est.conversation.bytes, est.toolResults.bytes)
	}
}

// TestClassifyGoogle does the same for a generateContent body: systemInstruction parts,
// functionCall/functionResponse parts, and functionDeclarations.
func TestClassifyGoogle(t *testing.T) {
	base := strings.Repeat("a", 100)
	agents := strings.Repeat("b", 300)
	readDecl := map[string]any{"name": "read", "description": strings.Repeat("d", 50)}
	mcpDecl := map[string]any{"name": "switchboard_web_search", "description": strings.Repeat("e", 60)}
	readBytes, _ := json.Marshal(readDecl)
	mcpBytes, _ := json.Marshal(mcpDecl)

	body := fmt.Sprintf(`{"model":"m",`+
		`"systemInstruction":{"parts":[{"text":%q},{"text":"Instructions from: /p/AGENTS.md\n%s\nToday's date: 2026-12-08"}]},`+
		`"contents":[`+
		`{"role":"user","parts":[{"text":"hello there"}]},`+
		`{"role":"model","parts":[{"functionCall":{"name":"read","args":{"path":"x"}}}]},`+
		`{"role":"user","parts":[{"functionResponse":{"name":"read","response":{"output":"the file contents"}}}]}],`+
		`"tools":[{"functionDeclarations":[%s,%s]}]}`, base, agents, string(readBytes), string(mcpBytes))

	req, err := parseRequest(KindGoogle, "/models/m:generateContent", []byte(body))
	if err != nil {
		t.Fatal(err)
	}
	est := classifyRequest(KindGoogle, req)

	if est.instructions.bytes != int64(len("Instructions from: /p/AGENTS.md\n")+len(agents)) {
		t.Errorf("instructions bytes %d, want the marker line + body", est.instructions.bytes)
	}
	if est.system.bytes != int64(len(base))+int64(len("\nToday's date: 2026-12-08")) {
		t.Errorf("system bytes %d, want the base part + the date tail", est.system.bytes)
	}
	if est.agentTools.bytes != int64(len(readBytes)) || est.mcpServers.bytes != int64(len(mcpBytes)) {
		t.Errorf("tools: agent %d (want %d), mcp %d (want %d)", est.agentTools.bytes, len(readBytes), est.mcpServers.bytes, len(mcpBytes))
	}
	if est.conversation.bytes <= 0 || est.toolResults.bytes <= 0 {
		t.Errorf("conversation %d, tool_results %d; both should be counted", est.conversation.bytes, est.toolResults.bytes)
	}
}

// An inline attachment is counted at the fixed estimate, in the bucket it sits in, and
// never by the base64's length (which would dwarf the whole conversation).
func TestClassifyAttachmentFixedEstimate(t *testing.T) {
	huge := strings.Repeat("Z", 400_000) // ~400 KB of "base64"
	body := fmt.Sprintf(`{"model":"c","messages":[`+
		`{"role":"user","content":[{"type":"text","text":"look at this"},{"type":"image","source":{"type":"base64","media_type":"image/png","data":%q}}]},`+
		`{"role":"user","content":[{"type":"tool_result","tool_use_id":"1","content":[{"type":"image","source":{"type":"base64","data":%q}}]}]}],`+
		`"tools":[{"name":"read"}]}`, huge, huge)
	req, err := parseRequest(KindAnthropic, "/messages", []byte(body))
	if err != nil {
		t.Fatal(err)
	}
	est := classifyRequest(KindAnthropic, req)
	// the user message's image counts with the conversation, the tool result's with the results
	if est.conversation.attach != 1 {
		t.Errorf("conversation attachments %d, want 1", est.conversation.attach)
	}
	if est.toolResults.attach != 1 {
		t.Errorf("tool_results attachments %d, want 1", est.toolResults.attach)
	}
	// and neither bucket is swamped: the conversation is text (9) + one attachment's estimate
	if got := sumTokens(&est.conversation); got != int64(len("look at this"))/4+attachmentTokens {
		t.Errorf("conversation tokens %d, want text/4 + %d", got, attachmentTokens)
	}
}

// A request with no marker leaves everything in the system bucket (the plan's fallback when
// an OpenCode build wraps the instruction files differently).
func TestClassifyNoMarkerFallsBackToSystem(t *testing.T) {
	body := `{"model":"claude","system":[{"type":"text","text":"just a system prompt, no instructions"}],` +
		`"messages":[{"role":"user","content":"hi"}],"tools":[{"name":"read"}]}`
	req, _ := parseRequest(KindAnthropic, "/messages", []byte(body))
	est := classifyRequest(KindAnthropic, req)
	if est.instructions.bytes != 0 {
		t.Errorf("instructions %d, want 0 without the marker", est.instructions.bytes)
	}
	if est.system.bytes == 0 {
		t.Error("system empty; the whole prompt should be there")
	}
}

// --- scaling ------------------------------------------------------------------

// The scaled categories keep their proportions and add up to exactly the vendor's input.
func TestScaleBreakdownSumsToVendorInput(t *testing.T) {
	est := &categoryEstimate{}
	est.system.bytes = 4_000        // 1000 tokens
	est.instructions.bytes = 24_000 // 6000
	est.agentTools.bytes = 20_000   // 5000
	est.mcpServers.bytes = 8_000    // 2000
	est.conversation.bytes = 40_000 // 10000
	est.toolResults.bytes = 4_000   // 1000
	var total int64
	for _, b := range est.order() {
		total += b.tokens()
	}
	if total != 25_000 {
		t.Fatalf("estimate total %d, want 25000", total)
	}
	// vendor input = input + cached + cacheWrite = 60000 + 30000 + 10000 = 100000
	u := tokenUsage{input: 60_000, cached: 30_000, cacheWrite: 10_000}
	const vendor int64 = 100_000
	bd := scaleBreakdown(est, u)
	if bd == nil {
		t.Fatal("nil breakdown")
	}
	sum := bd.System + bd.Instructions + bd.AgentTools + bd.MCPServers + bd.Conversation + bd.ToolResults
	if sum != vendor {
		t.Errorf("categories sum to %d, want exactly %d", sum, vendor)
	}
	// proportions held (conversation was 40% of the estimate): within a token or two
	if bd.Conversation < vendor*2/5-100 || bd.Conversation > vendor*2/5+100 {
		t.Errorf("conversation %d, want about %d (40%%)", bd.Conversation, vendor*2/5)
	}
	// the cache split is the vendor's exact numbers, and sums to the same total
	if bd.Cached != 30_000 || bd.New != 70_000 {
		t.Errorf("cache split %d/%d, want 30000/70000", bd.Cached, bd.New)
	}
	if bd.Cached+bd.New != sum {
		t.Errorf("cached+new %d != categories %d", bd.Cached+bd.New, sum)
	}
}

// Nothing to fit: no reported input, or nothing classified.
func TestScaleBreakdownNilCases(t *testing.T) {
	est := &categoryEstimate{conversation: bucket{bytes: 4000}}
	if scaleBreakdown(est, tokenUsage{}) != nil {
		t.Error("zero input should give no breakdown")
	}
	if scaleBreakdown(est, tokenUsage{input: -5}) != nil {
		t.Error("negative input should give no breakdown")
	}
	if scaleBreakdown(nil, tokenUsage{input: 100}) != nil {
		t.Error("nil estimate should give no breakdown")
	}
	empty := &categoryEstimate{}
	if scaleBreakdown(empty, tokenUsage{input: 100}) != nil {
		t.Error("nothing classified should give no breakdown")
	}
}

// The wire shape: the field names the clients decode, and the breakdown omitted when there
// is none (an older server's stats stay as they were).
func TestChatStatsWireShape(t *testing.T) {
	b, err := json.Marshal(ChatStats{Model: "m", Context: 100, Limit: 1000, Output: 10,
		Breakdown: &ContextBreakdown{System: 1, Instructions: 2, AgentTools: 3, MCPServers: 4, Conversation: 5, ToolResults: 6, Cached: 7, New: 8},
		CompactAt: 925})
	if err != nil {
		t.Fatal(err)
	}
	var m map[string]any
	if err := json.Unmarshal(b, &m); err != nil {
		t.Fatal(err)
	}
	bd, ok := m["breakdown"].(map[string]any)
	if !ok {
		t.Fatalf("no breakdown object in %s", b)
	}
	// the six categories and the cache split, exactly the names the clients decode
	for _, k := range []string{"system", "instructions", "agent_tools", "mcp_tools", "conversation", "tool_results", "cached", "new"} {
		if _, ok := bd[k]; !ok {
			t.Errorf("breakdown lacks %q: %s", k, b)
		}
	}
	if _, ok := m["compact_at"]; !ok {
		t.Errorf("stats lack compact_at: %s", b)
	}
	// the cache split lives in the breakdown, not at the top level
	for _, k := range []string{"cached", "cache_write"} {
		if _, ok := m[k]; ok {
			t.Errorf("stats should not carry top-level %q: %s", k, b)
		}
	}
	// no breakdown: the field is omitted, not null
	b2, _ := json.Marshal(ChatStats{Model: "m"})
	if strings.Contains(string(b2), "breakdown") {
		t.Errorf("empty breakdown should be omitted: %s", b2)
	}
}

// --- gateway integration ------------------------------------------------------

// breakdownSetup is a chat on a model with a known window, its provider at baseURL, ready
// for gateway steps.
func breakdownSetup(t *testing.T, kind, baseURL string, window int) (*Engine, *store.Thread) {
	t.Helper()
	e := newTestEngine(t)
	pv, _ := e.st.CreateProvider("P", kind, baseURL, "k")
	_ = e.st.SyncModels(pv.ID, []string{"m"}, map[string]store.Caps{"m": {Context: window}})
	p := &store.Project{Name: "p", DefaultModel: pv.ID + "/m"}
	_ = e.st.CreateProject(p)
	th := &store.Thread{ProjectID: p.ID, Kind: "sub", ModelID: pv.ID + "/m"}
	_ = e.st.CreateThread(th)
	return e, th
}

// A fake OpenAI-compatible vendor that reports usage, so the gateway meters a step.
func usageVendor(t *testing.T, prompt, cached, completion int64) *httptest.Server {
	return httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		_, _ = io.ReadAll(r.Body)
		w.Header().Set("Content-Type", "application/json")
		fmt.Fprintf(w, `{"choices":[{"message":{"role":"assistant","content":"ok"}}],"usage":{"prompt_tokens":%d,"completion_tokens":%d,"prompt_tokens_details":{"cached_tokens":%d}}}`, prompt, completion, cached)
	}))
}

// An agent step's stats carry the breakdown (summing to the vendor's input) and the
// compaction threshold; a side request (no tools) leaves them untouched.
func TestGatewayBreakdownAndCompactAt(t *testing.T) {
	srv := usageVendor(t, 1000, 400, 50)
	t.Cleanup(srv.Close)
	e, th := breakdownSetup(t, KindCompatible, srv.URL+"/v1", 1_000_000)

	gw := newGateway(e, th.ID)
	send := func(body string) int {
		rec := httptest.NewRecorder()
		gw.ServeHTTP(rec, httptest.NewRequest("POST", "/v1/chat/completions", strings.NewReader(body)))
		return rec.Code
	}
	// an agent step: tools present
	step := `{"model":"m","messages":[{"role":"user","content":"hello"}],"tools":[{"type":"function","function":{"name":"read","parameters":{}}}]}`
	if code := send(step); code != 200 {
		t.Fatalf("step: %d", code)
	}
	s, ok := e.Stats(th.ID)
	if !ok {
		t.Fatal("no stats after the step")
	}
	if s.Context != 1050 { // prompt 1000 + completion 50
		t.Errorf("context %d, want 1050", s.Context)
	}
	if s.Output != 50 {
		t.Errorf("output %d, want 50", s.Output)
	}
	if s.Breakdown == nil {
		t.Fatal("no breakdown after an agent step")
	}
	sum := s.Breakdown.System + s.Breakdown.Instructions + s.Breakdown.AgentTools + s.Breakdown.MCPServers + s.Breakdown.Conversation + s.Breakdown.ToolResults
	if sum != 1000 {
		t.Errorf("breakdown sums to %d, want the vendor's input 1000", sum)
	}
	// the vendor's exact cache split: 400 read from cache, 600 new (input + cache writes)
	if s.Breakdown.Cached != 400 || s.Breakdown.New != 600 {
		t.Errorf("cache split %d/%d, want 400/600", s.Breakdown.Cached, s.Breakdown.New)
	}
	if s.Breakdown.Cached+s.Breakdown.New != sum {
		t.Errorf("cached+new %d != categories %d", s.Breakdown.Cached+s.Breakdown.New, sum)
	}
	// compact_at: 1M window, reserve 75000 → 925000
	if s.CompactAt != 925_000 {
		t.Errorf("compact_at %d, want 925000", s.CompactAt)
	}

	// a side request (no tools): the breakdown and threshold stay as the step left them
	if code := send(`{"model":"m","messages":[{"role":"user","content":"title please"}]}`); code != 200 {
		t.Fatalf("side: %d", code)
	}
	s2, _ := e.Stats(th.ID)
	if s2.Breakdown == nil || *s2.Breakdown != *s.Breakdown {
		t.Errorf("side request changed the breakdown: %+v vs %+v", s2.Breakdown, s.Breakdown)
	}
	if s2.CompactAt != s.CompactAt {
		t.Errorf("side request changed compact_at: %d vs %d", s2.CompactAt, s.CompactAt)
	}
}

// A vendor that reports no input leaves the breakdown absent (the estimates have nothing to
// fit to), while the rest of the stats still land.
func TestGatewayBreakdownAbsentWithoutUsage(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		_, _ = io.ReadAll(r.Body)
		w.Header().Set("Content-Type", "application/json")
		_, _ = io.WriteString(w, `{"choices":[{"message":{"role":"assistant","content":"ok"}}]}`) // no usage
	}))
	t.Cleanup(srv.Close)
	e, th := breakdownSetup(t, KindCompatible, srv.URL+"/v1", 200_000)

	rec := httptest.NewRecorder()
	newGateway(e, th.ID).ServeHTTP(rec, httptest.NewRequest("POST", "/v1/chat/completions",
		strings.NewReader(`{"model":"m","messages":[{"role":"user","content":"hi"}],"tools":[{"type":"function","function":{"name":"read","parameters":{}}}]}`)))
	if rec.Code != 200 {
		t.Fatalf("%d %s", rec.Code, rec.Body)
	}
	s, ok := e.Stats(th.ID)
	if !ok {
		t.Fatal("no stats")
	}
	if s.Breakdown != nil {
		t.Errorf("breakdown %+v, want nil without reported input", s.Breakdown)
	}
	// the threshold is still there (it comes from the model's window, not the usage)
	if s.CompactAt <= 0 {
		t.Errorf("compact_at %d, want a threshold even without usage", s.CompactAt)
	}
}

// --- calibration against the measured anchors ---------------------------------

// The len/4 estimator, applied to the real fixed-overhead artifacts (the rendered AGENTS.md
// and the tool schemas a coordinator is served), lands within a wide factor of the tokens
// PR #25 measured them at (system 1,866 / AGENTS.md 6,792 / 51 tool schemas 9,485). This
// pins the estimator's accuracy so a change that skews it is caught; the absolute figures
// drift with the project's memory, so the check is a band, not an equality.
func TestEstimatorCalibrationBand(t *testing.T) {
	e := newTestEngine(t)
	pv, _ := e.st.CreateProvider("local", "openai-compatible", "http://127.0.0.1:1/v1", "")
	_ = e.st.SyncModels(pv.ID, []string{"big"}, map[string]store.Caps{"big": {Context: 1_000_000}})
	p := &store.Project{Name: "Switchboard", DefaultModel: pv.ID + "/big", Network: "open",
		Repos: []store.Repo{{Name: "switchboard", URL: "https://example.invalid/sb.git", Branch: "master"}}}
	_ = e.st.CreateProject(p)
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", ModelID: pv.ID + "/big"}
	_ = e.st.CreateThread(lead)

	files, err := e.agentFiles(p, lead)
	if err != nil {
		t.Fatal(err)
	}
	agents := files["AGENTS.md"]
	tools := e.toolsFor(lead)
	toolsJSON, _ := json.Marshal(tools)

	// len/4 of each artifact, against the anchor's token count for the same kind of content.
	agentsTok := int64(len(agents)) / 4
	toolsTok := int64(len(toolsJSON)) / 4
	t.Logf("AGENTS.md %d bytes → %d tokens (anchor 6,792); tools %d bytes → %d tokens (anchor 9,485)",
		len(agents), agentsTok, len(toolsJSON), toolsTok)
	// The tool schemas are the stable comparison: a schema list's size doesn't drift with the
	// project's memory, and the anchor measured this same set of schemas at 9,485 tokens.
	// len/4 must land within 2x of it, or the estimator has skewed. (It lands within a few
	// percent: PR #25's 9,485 against len/4 here is the calibration the uniform estimator
	// rests on — the panel's other categories are prose, which len/4 reads the same way.)
	if toolsTok < 9_485/2 || toolsTok > 9_485*2 {
		t.Errorf("tools estimate %d tokens drifted from the anchor's 9,485 by more than 2x", toolsTok)
	}
	// The anchor AGENTS.md (6,792 tok) was a project with memory; this tree's preamble differs,
	// so only the order of magnitude is checked here — never off by 10x.
	if agentsTok <= 0 || agentsTok > 60_000 {
		t.Errorf("AGENTS.md estimate %d tokens is out of any plausible band", agentsTok)
	}
}
