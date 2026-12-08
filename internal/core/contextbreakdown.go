package core

import (
	"encoding/json"
	"strings"
)

// ContextBreakdown is where a chat's context went: the gateway classifies every agent step's
// request — the system prompt, the instructions (the rendered AGENTS.md), the tool schemas,
// the conversation and the tool results — estimates each with the len/4 estimator OpenCode
// itself uses (agentcfg.go), and scales the estimates to the vendor's reported input tokens,
// so the six categories add up to exactly the context the gauge shows less the last answer.
// Every category figure is an approximation ("≈"): the total is the vendor's exact number,
// the split is the estimate. Cached and New are the vendor's exact cache split of that same
// input (a second view of it, not more categories): Cached + New equals the six categories'
// sum. It travels with the chat's stats (the chat_stats event and GET /threads/{id}'s
// "stats"), and is absent when a step's usage says nothing about its input.
type ContextBreakdown struct {
	System       int64 `json:"system"`       // OpenCode's own prompt and its environment blocks
	Instructions int64 `json:"instructions"` // the instruction files: the rendered AGENTS.md (role prompt, memory, skills)
	AgentTools   int64 `json:"agent_tools"`  // OpenCode's own tool schemas
	MCPServers   int64 `json:"mcp_tools"`    // Switchboard's MCP tool schemas (named switchboard_<tool>)
	Conversation int64 `json:"conversation"` // the messages: user and assistant text, tool calls, inline attachments
	ToolResults  int64 `json:"tool_results"` // the tools' output fed back to the model
	Cached       int64 `json:"cached"`       // the vendor's exact cache split of the input: tokens read from cache
	New          int64 `json:"new"`          // tokens not read from cache (input + cache writes); Cached + New = the six categories' sum
}

// attachmentTokens is the fixed estimate for one inline attachment (an image sent as data,
// a document): vendors count those by their own rules — Anthropic by pixels, OpenAI by
// tiles, Google a flat rate — never by the bytes they arrive in, and len/4 over a megabyte
// of base64 would dwarf the whole conversation. This is the middle of what they charge
// (Anthropic's largest image ~1.6k, OpenAI's high detail ~0.8k, Google's ~0.26k); the
// vendor's own count is what the scaling fits the categories to, so the figure only keeps
// attachments from swamping the estimate. An attachment counts in the bucket it sits in
// (a user message's image with the conversation, one in a tool result with the results).
const attachmentTokens = 1500

// The instruction files' place on the wire: OpenCode puts them in the system prompt as text
// led by "Instructions from: <path>" — one block per file, the rendered AGENTS.md first
// (verified against OpenCode 2.4.3 on every provider kind: Anthropic's system blocks, the
// OpenAI-style system message, Google's systemInstruction parts). What follows the last
// block is OpenCode's date and environment block, which goes back to the system bucket.
// A request without the marker (an OpenCode that wraps the files differently) leaves
// everything in the system bucket.
const (
	instructionsMarker    = "Instructions from:"
	instructionsEndMarker = "\nToday's date:"
)

// mcpToolPrefixes are the MCP servers the runner gives OpenCode (runner/main.ts's
// mcpServers: exactly one, "switchboard"), whose tools arrive named <server>_<tool>.
// OpenCode's own tools keep their bare names (opencode_worktree_remove and the rest), so
// the prefix is what tells the two apart — not the presence of an underscore.
var mcpToolPrefixes = []string{"switchboard_"}

// bucket is one category's estimate before the scaling: content bytes plus a fixed
// estimate per inline attachment found in it. The envelope's own JSON (roles, ids, cache
// markers) is not counted: it is a few bytes a message, and the scaling fits the total.
type bucket struct {
	bytes  int64
	attach int64
}

func (b *bucket) tokens() int64 { return b.bytes/4 + b.attach*attachmentTokens }

// categoryEstimate is one request's size in every input category.
type categoryEstimate struct {
	system, instructions      bucket
	agentTools, mcpServers    bucket
	conversation, toolResults bucket
}

// order is the categories in the order the apps show them (biggest first in the panel;
// this order settles scaling ties).
func (e *categoryEstimate) order() []*bucket {
	return []*bucket{&e.system, &e.instructions, &e.agentTools, &e.mcpServers, &e.conversation, &e.toolResults}
}

// classifyRequest reads a parsed agent step's request into per-category content sizes. It
// runs where the body is already parsed (the gateway's modelStats call site), behind the
// agentStep gate, so side requests never get here. Nothing is re-marshalled but the tool
// schemas, whose per-tool sizes the vendor's input total includes.
func classifyRequest(kind string, req *modelRequest) *categoryEstimate {
	e := &categoryEstimate{}
	switch kind {
	case KindAnthropic:
		splitSystemText(&e.system, &e.instructions, systemTexts(req.System))
		classifyTools(kind, req.Tools, &e.agentTools, &e.mcpServers)
		classifyAnthropicMessages(req.Messages, e)
	case KindGoogle:
		splitSystemText(&e.system, &e.instructions, systemTexts(req.System))
		classifyTools(kind, req.Tools, &e.agentTools, &e.mcpServers)
		classifyGoogleContents(req.Messages, e)
	default: // OpenAI-style: the system prompt is a message (or, on Responses, "instructions")
		classifyTools(kind, req.Tools, &e.agentTools, &e.mcpServers)
		classifyOpenAIMessages(req.Messages, e)
		if sys := systemTexts(req.System); len(sys) > 0 {
			splitSystemText(&e.system, &e.instructions, sys)
		}
	}
	return e
}

// splitSystemText puts the system prompt's text into the system and instructions buckets:
// everything before the first "Instructions from:" block is OpenCode's own, the blocks are
// the instruction files, and OpenCode's date and environment tail goes back to the system.
// Chunks are the request's system texts (Anthropic's blocks, Google's parts, one message).
func splitSystemText(system, instructions *bucket, chunks []string) {
	for _, text := range chunks {
		i := strings.Index(text, instructionsMarker)
		if i < 0 {
			system.bytes += int64(len(text))
			continue
		}
		system.bytes += int64(i)
		rest := text[i:]
		if j := strings.Index(rest, instructionsEndMarker); j >= 0 {
			instructions.bytes += int64(j)
			system.bytes += int64(len(rest)) - int64(j)
		} else {
			instructions.bytes += int64(len(rest))
		}
	}
}

// systemTexts pulls the text out of a request's system field: a string, Anthropic's list of
// text blocks, or Google's systemInstruction parts.
func systemTexts(raw json.RawMessage) []string {
	if len(raw) == 0 {
		return nil
	}
	var s string
	if json.Unmarshal(raw, &s) == nil {
		if s == "" {
			return nil
		}
		return []string{s}
	}
	var blocks []struct {
		Text string `json:"text"`
	}
	if json.Unmarshal(raw, &blocks) == nil {
		var out []string
		for _, b := range blocks {
			if b.Text != "" {
				out = append(out, b.Text)
			}
		}
		if len(out) > 0 {
			return out
		}
	}
	var si struct {
		Parts []struct {
			Text string `json:"text"`
		} `json:"parts"`
	}
	if json.Unmarshal(raw, &si) == nil {
		var out []string
		for _, p := range si.Parts {
			if p.Text != "" {
				out = append(out, p.Text)
			}
		}
		return out
	}
	return nil
}

// wireMessage is one conversation message, typed enough to route it: the content stays raw
// until classified (its parts may be typed, a string, or — Google — under "parts").
type wireMessage struct {
	Role      string          `json:"role"`
	Content   json.RawMessage `json:"content"`
	Parts     json.RawMessage `json:"parts"`      // Google
	ToolCalls json.RawMessage `json:"tool_calls"` // OpenAI-style assistant calls
}

// wirePart is one content part, typed enough to classify without holding what it carries:
// only the fields named here are materialised, so a megabyte of base64 in an image part is
// scanned past, not copied. (Google's parts carry no type: inlineData and fileData are
// matched by their keys, down to nothing but their presence.)
type wirePart struct {
	Type     string          `json:"type"`
	Text     string          `json:"text"`
	Thinking string          `json:"thinking"` // Anthropic's thinking block
	Input    json.RawMessage `json:"input"`    // Anthropic's tool_use arguments
	Content  json.RawMessage `json:"content"`  // Anthropic's tool_result content
	// Google's tool call and result, with their args and response
	FunctionCall     json.RawMessage `json:"functionCall"`
	FunctionResponse json.RawMessage `json:"functionResponse"`
	InlineData       *struct{}       `json:"inlineData"`
	FileData         *struct{}       `json:"fileData"`
}

func (p wirePart) isText() bool {
	switch p.Type {
	case "text", "input_text", "output_text":
		return true
	}
	return p.Type == "" && p.Text != "" // Google's text parts carry no type
}

func (p wirePart) isAttachment() bool {
	switch p.Type {
	case "image", "image_url", "input_image", "document", "file":
		return true
	}
	return p.InlineData != nil || p.FileData != nil
}

// partsOf is a content list's parts, nil when the content isn't a list.
func partsOf(raw json.RawMessage) []wirePart {
	if len(raw) == 0 {
		return nil
	}
	var parts []wirePart
	if json.Unmarshal(raw, &parts) != nil {
		return nil
	}
	return parts
}

// contentInto measures a message content into one bucket: a string by its bytes, a list of
// parts per part (text by its bytes, an attachment at the fixed estimate, a nested tool
// result recursed into), anything else by its raw bytes.
func contentInto(raw json.RawMessage, b *bucket) {
	if len(raw) == 0 {
		return
	}
	var s string
	if json.Unmarshal(raw, &s) == nil {
		b.bytes += int64(len(s))
		return
	}
	parts := partsOf(raw)
	if parts == nil {
		b.bytes += int64(len(raw))
		return
	}
	for _, p := range parts {
		switch {
		case p.Type == "tool_result":
			contentInto(p.Content, b)
		case p.isAttachment():
			b.attach++
		case p.Type == "thinking":
			b.bytes += int64(len(p.Thinking))
		default:
			b.bytes += int64(len(p.Text))
		}
	}
}

// contentTexts is a system message's text: a string, or its text parts (some servers send
// the system content as parts).
func contentTexts(raw json.RawMessage) []string {
	if len(raw) == 0 {
		return nil
	}
	var s string
	if json.Unmarshal(raw, &s) == nil {
		if s == "" {
			return nil
		}
		return []string{s}
	}
	var out []string
	for _, p := range partsOf(raw) {
		if p.isText() {
			out = append(out, p.Text)
		}
	}
	return out
}

// classifyAnthropicMessages walks /v1/messages' conversation: the system prompt is a field
// of its own (counted by the caller), so every message is conversation or a tool result.
func classifyAnthropicMessages(raw json.RawMessage, e *categoryEstimate) {
	var msgs []wireMessage
	if json.Unmarshal(raw, &msgs) != nil {
		return
	}
	for _, m := range msgs {
		if m.Role == "system" || m.Role == "developer" { // (not Anthropic's shape; counted if it ever arrives)
			splitSystemText(&e.system, &e.instructions, contentTexts(m.Content))
			continue
		}
		parts := partsOf(m.Content)
		if len(parts) == 0 { // a string content, or a shape not recognised
			contentInto(m.Content, &e.conversation)
			continue
		}
		for _, p := range parts {
			switch {
			case p.Type == "tool_result":
				contentInto(p.Content, &e.toolResults)
			case p.Type == "tool_use":
				e.conversation.bytes += int64(len(p.Input))
			case p.isAttachment():
				e.conversation.attach++
			case p.Type == "thinking":
				e.conversation.bytes += int64(len(p.Thinking))
			default:
				e.conversation.bytes += int64(len(p.Text))
			}
		}
	}
}

// classifyOpenAIMessages walks the OpenAI-style conversation: system and developer messages
// are the system prompt (or, with a Responses "instructions" field, none of them are), tool
// messages are tool results, the rest is conversation.
func classifyOpenAIMessages(raw json.RawMessage, e *categoryEstimate) {
	var msgs []wireMessage
	if json.Unmarshal(raw, &msgs) != nil {
		return
	}
	for _, m := range msgs {
		switch m.Role {
		case "system", "developer":
			splitSystemText(&e.system, &e.instructions, contentTexts(m.Content))
		case "tool":
			contentInto(m.Content, &e.toolResults)
		case "assistant":
			contentInto(m.Content, &e.conversation)
			e.conversation.bytes += int64(len(m.ToolCalls))
		default: // user, and anything else a server adds
			contentInto(m.Content, &e.conversation)
		}
	}
}

// classifyGoogleContents walks generateContent's contents: text parts are conversation,
// functionResponse parts are tool results, functionCall parts are the model's own calls
// (conversation), and inline data and file references are attachments.
func classifyGoogleContents(raw json.RawMessage, e *categoryEstimate) {
	var msgs []wireMessage
	if json.Unmarshal(raw, &msgs) != nil {
		return
	}
	for _, m := range msgs {
		for _, p := range partsOf(m.Parts) {
			switch {
			case len(p.FunctionResponse) > 0:
				e.toolResults.bytes += int64(len(p.FunctionResponse))
			case len(p.FunctionCall) > 0:
				e.conversation.bytes += int64(len(p.FunctionCall))
			case p.isAttachment():
				e.conversation.attach++
			case p.isText():
				e.conversation.bytes += int64(len(p.Text))
			}
		}
	}
}

// classifyTools sizes the tool schemas and splits them by whose they are: an MCP server's
// (a name under a prefix the runner configures) or OpenCode's own.
func classifyTools(kind string, tools []map[string]any, agent, mcp *bucket) {
	for _, t := range tools {
		if kind == KindGoogle { // the declarations, nested (several per entry)
			decls := toolDeclarations(t)
			if len(decls) == 0 { // (a tool that isn't a declaration: still the agent's)
				agent.bytes += int64(len(jsonOf(t)))
				continue
			}
			for _, decl := range decls {
				name, _ := decl["name"].(string)
				size := int64(len(jsonOf(decl)))
				if isMCPTool(name) {
					mcp.bytes += size
				} else {
					agent.bytes += size
				}
			}
			continue
		}
		name := ""
		if kind == KindAnthropic {
			name, _ = t["name"].(string)
		} else if fn, ok := t["function"].(map[string]any); ok {
			name, _ = fn["name"].(string)
		}
		size := int64(len(jsonOf(t)))
		if isMCPTool(name) {
			mcp.bytes += size
		} else {
			agent.bytes += size
		}
	}
}

func toolDeclarations(t map[string]any) []map[string]any {
	raw, _ := t["functionDeclarations"]
	if raw == nil {
		raw = t["function_declarations"]
	}
	list, _ := raw.([]any)
	var out []map[string]any
	for _, x := range list {
		if m, ok := x.(map[string]any); ok {
			out = append(out, m)
		}
	}
	return out
}

func isMCPTool(name string) bool {
	for _, p := range mcpToolPrefixes {
		if strings.HasPrefix(name, p) {
			return true
		}
	}
	return false
}

// jsonOf is the value's bytes, for sizing what the vendor was sent (nil when it can't be
// marshalled: nothing to count).
func jsonOf(v any) []byte {
	b, err := json.Marshal(v)
	if err != nil {
		return nil
	}
	return b
}

// scaleBreakdown fits the category estimates to the vendor's reported input tokens (u's
// input + cached + cache writes): the categories keep their proportions and their integers
// add up to exactly that total (largest remainder; a tie keeps the category order). Cached
// and New are the vendor's exact cache split of the same total. nil when there is nothing to
// fit: no reported input, or nothing classified in the request.
func scaleBreakdown(est *categoryEstimate, u tokenUsage) *ContextBreakdown {
	vendorInput := u.input + u.cached + u.cacheWrite
	if est == nil || vendorInput <= 0 {
		return nil
	}
	buckets := est.order()
	var total int64
	for _, b := range buckets {
		total += b.tokens()
	}
	if total <= 0 {
		return nil
	}
	out := &ContextBreakdown{Cached: u.cached, New: u.input + u.cacheWrite}
	vals := []*int64{&out.System, &out.Instructions, &out.AgentTools, &out.MCPServers, &out.Conversation, &out.ToolResults}
	type remainder struct {
		i int
		v int64
	}
	rems := make([]remainder, len(buckets))
	var assigned int64
	for i, b := range buckets {
		n := b.tokens() * vendorInput
		q, r := n/total, n%total
		*vals[i] = q
		assigned += q
		rems[i] = remainder{i, r}
	}
	for left := vendorInput - assigned; left > 0; left-- { // (less than one per category)
		best := 0
		for j := 1; j < len(rems); j++ {
			if rems[j].v > rems[best].v {
				best = j
			}
		}
		*vals[rems[best].i]++
		rems[best].v = -1 // (spent)
	}
	return out
}
