package core

import (
	"bytes"
	"encoding/json"
	"fmt"
	"strings"
)

// shapeBody adds what Switchboard sets for a chat to one of its inference requests (POST,
// after the gateway checked the body): the reasoning effort, and OpenRouter's service tier
// from the provider. Anthropic: output_config.effort; OpenRouter: reasoning.effort (without
// reasoning.max_tokens, which OpenRouter takes instead of an effort) and service_tier.
// Other fields stay as they are, in their order; with nothing to add, or on any other
// route (count_tokens), the body is returned untouched. The agent never chooses either:
// the gateway's check refuses an OpenRouter request that names service_tier itself.
func shapeBody(kind, suffix string, body []byte, effort, tier string) ([]byte, error) {
	switch {
	case kind == KindAnthropic && suffix == "/messages" && effort != "":
	case kind == KindOpenRouter && suffix == "/chat/completions" && (effort != "" || tier != ""):
	default:
		return body, nil
	}
	fields, err := topLevel(body)
	if err != nil {
		return nil, err
	}
	if kind == KindAnthropic {
		fields, err = mergeField(fields, "output_config", func(o map[string]json.RawMessage) {
			o["effort"], _ = json.Marshal(effort)
		})
	} else {
		if effort != "" {
			fields, err = mergeField(fields, "reasoning", func(o map[string]json.RawMessage) {
				o["effort"], _ = json.Marshal(effort)
				delete(o, "max_tokens")
				if string(o["enabled"]) == "false" { // (an effort turns it on)
					delete(o, "enabled")
				}
			})
		}
		if err == nil && tier != "" {
			v, _ := json.Marshal(tier)
			fields = setField(fields, "service_tier", v)
		}
	}
	if err != nil {
		return nil, err
	}
	var b bytes.Buffer
	b.Grow(len(body) + 64)
	b.WriteByte('{')
	for i, f := range fields {
		if i > 0 {
			b.WriteByte(',')
		}
		k, _ := json.Marshal(f.key)
		b.Write(k)
		b.WriteByte(':')
		b.Write(f.raw)
	}
	b.WriteByte('}')
	return b.Bytes(), nil
}

type bodyField struct {
	key string
	raw json.RawMessage
}

// topLevel reads a JSON object's fields in order, values untouched.
func topLevel(body []byte) ([]bodyField, error) {
	dec := json.NewDecoder(bytes.NewReader(body))
	if t, err := dec.Token(); err != nil || t != json.Delim('{') {
		return nil, fmt.Errorf("the request isn't a JSON object")
	}
	var out []bodyField
	for dec.More() {
		t, err := dec.Token()
		if err != nil {
			return nil, err
		}
		key, _ := t.(string)
		var raw json.RawMessage
		if err := dec.Decode(&raw); err != nil {
			return nil, err
		}
		out = append(out, bodyField{key, raw})
	}
	return out, nil
}

// mergeField edits the object under key (any case: it is written back as key, so the vendor
// never sees two spellings), making one when it's missing or not an object.
func mergeField(fields []bodyField, key string, edit func(map[string]json.RawMessage)) ([]bodyField, error) {
	o := map[string]json.RawMessage{}
	for _, f := range fields {
		if strings.EqualFold(f.key, key) {
			if json.Unmarshal(f.raw, &o) != nil || o == nil {
				o = map[string]json.RawMessage{}
			}
		}
	}
	edit(o)
	v, err := json.Marshal(o)
	if err != nil {
		return nil, err
	}
	return setField(fields, key, v), nil
}

// setField replaces key's value (any case) in place, or appends it.
func setField(fields []bodyField, key string, v json.RawMessage) []bodyField {
	for i, f := range fields {
		if strings.EqualFold(f.key, key) {
			fields[i] = bodyField{key, v}
			return fields
		}
	}
	return append(fields, bodyField{key, v})
}
