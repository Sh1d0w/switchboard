package core

import (
	"encoding/json"
	"fmt"
	"sort"
	"strings"

	"switchboard/internal/store"
)

// @model mentions: the user picks a model (and so its account) in the message they write.
// In the coordinator a mention means "run that work on exactly this model"; in any other
// chat it switches the chat to the model before the message is delivered. Either way the
// transcript keeps the text as typed, with a snapshot of each mention, and the agent gets
// each token replaced by what it names (never a bare "@x" OpenCode could take for a file).

// Mention is a model the user mentioned: its id and the token as it is in the message
// ("@Opus 5.5 · Work"). An empty Text (sbctl) has the server write the token and append it.
type Mention struct {
	ModelID string `json:"model_id"`
	Text    string `json:"text"`
}

// MentionSnap is what the user_message event keeps of a mention, so the transcript can show
// it after the model or its account is gone.
type MentionSnap struct {
	ModelID    string `json:"model_id"`
	Text       string `json:"text"`
	Label      string `json:"label"`
	ProviderID string `json:"provider_id"`
	Provider   string `json:"provider"`
}

const (
	maxMentions    = 10
	maxMentionText = 120
	mentionHint    = "To run work on a model the user mentioned, pass its id as spawn_agent's `model`."
)

// mentionPlan is a message's checked mentions: the text (with tokens the server wrote) and
// the model a non-coordinator chat switches to ("" none).
type mentionPlan struct {
	text     string
	snaps    []MentionSnap
	switchTo string
}

// planMentions checks a message's mentions for chat t (which may not be stored yet) before
// anything happens: at most ten, tokens starting with @ (120 characters at most), models
// that exist and can run an agent, one model per token, and in a chat other than the
// coordinator one model at most. A mention whose token isn't in the message is dropped.
func (e *Engine) planMentions(t *store.Thread, text string, ms []Mention) (*mentionPlan, error) {
	plan := &mentionPlan{text: text}
	if len(ms) == 0 {
		return plan, nil
	}
	if len(ms) > maxMentions {
		return nil, fmt.Errorf("at most %d mentions in a message", maxMentions)
	}
	choices, err := e.modelChoices()
	if err != nil {
		return nil, err
	}
	byID := map[string]modelChoice{}
	labels := map[string]map[string]bool{} // label → providers that have it
	for _, c := range choices {
		byID[c.ID] = c
		l := strings.ToLower(c.label())
		if labels[l] == nil {
			labels[l] = map[string]bool{}
		}
		labels[l][c.ProviderID] = true
	}
	tokenOf := map[string]string{} // token → model id
	for _, m := range ms {
		c, ok := byID[strings.TrimSpace(m.ModelID)]
		if !ok {
			return nil, fmt.Errorf("the mentioned model %q is no longer available; pick another", m.ModelID)
		}
		if c.noTools() || c.embedding() {
			return nil, fmt.Errorf("%s can't run an agent (no tools, or an embedding model); pick another", c.label())
		}
		tok := m.Text
		if tok == "" { // the server writes it: the label, and the account when another has that label
			tok = "@" + c.label()
			if len(labels[strings.ToLower(c.label())]) > 1 {
				tok += " · " + c.provider
			}
			if !strings.Contains(plan.text, tok) {
				plan.text = strings.TrimRight(plan.text, " ") + " " + tok
				plan.text = strings.TrimLeft(plan.text, " ")
			}
		}
		if !strings.HasPrefix(tok, "@") || len([]rune(tok)) > maxMentionText || len([]rune(tok)) < 2 {
			return nil, fmt.Errorf("a mention is the token as typed: it starts with @ and has at most %d characters", maxMentionText)
		}
		if prev, ok := tokenOf[tok]; ok {
			if prev != c.ID {
				return nil, fmt.Errorf("%q is mentioned as two different models", tok)
			}
			continue
		}
		if !strings.Contains(plan.text, tok) { // edited away in the composer: not a mention any more
			continue
		}
		tokenOf[tok] = c.ID
		plan.snaps = append(plan.snaps, MentionSnap{ModelID: c.ID, Text: tok, Label: c.label(), ProviderID: c.ProviderID, Provider: c.provider})
	}
	if !leanChat(t) {
		for _, s := range plan.snaps {
			if plan.switchTo != "" && plan.switchTo != s.ModelID {
				return nil, fmt.Errorf("mention one model to switch this chat to")
			}
			plan.switchTo = s.ModelID
		}
	}
	return plan, nil
}

// rewriteMentions replaces each mention's token with what it names, for the agent: the
// model, its account and id in the coordinator; the switch in any other chat. Longer tokens
// go first ("@Opus 5.5" before "@Opus 5").
func rewriteMentions(text string, snaps []MentionSnap, coordinator bool) string {
	if len(snaps) == 0 {
		return text
	}
	sorted := append([]MentionSnap(nil), snaps...)
	sort.SliceStable(sorted, func(i, j int) bool { return len(sorted[i].Text) > len(sorted[j].Text) })
	var pairs []string
	for _, s := range sorted {
		with := fmt.Sprintf("[switched to model %q on account %q]", s.Label, s.Provider)
		if coordinator {
			with = fmt.Sprintf("[model %q on account %q, id %s]", s.Label, s.Provider, s.ModelID)
		}
		pairs = append(pairs, s.Text, with)
	}
	return strings.NewReplacer(pairs...).Replace(text)
}

// mentionedText is a user_message event's text as its agent got it (mentions rewritten),
// for a handoff brief.
func mentionedText(payload json.RawMessage, coordinator bool) string {
	var p struct {
		Text     string        `json:"text"`
		Mentions []MentionSnap `json:"mentions"`
	}
	_ = json.Unmarshal(payload, &p)
	return rewriteMentions(p.Text, p.Mentions, coordinator)
}

// CheckMentions validates a new chat's first message's mentions before the chat is made,
// and answers the model a chat other than the coordinator starts on ("" its own).
func (e *Engine) CheckMentions(t *store.Thread, text string, ms []Mention) (string, error) {
	plan, err := e.planMentions(t, text, ms)
	if err != nil {
		return "", err
	}
	return plan.switchTo, nil
}
