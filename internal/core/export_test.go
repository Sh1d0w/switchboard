package core

import (
	"bytes"
	"slices"
	"testing"

	"switchboard/internal/store"
)

// The events an export counts are exactly the ones its transcript shows.
func TestTranscriptEventsAreRendered(t *testing.T) {
	for _, typ := range append(slices.Clone(store.TranscriptEvents), "assistant_delta", "status", "todo_update", "thread", "container") {
		var b bytes.Buffer
		renderEvent(&b, store.Event{Type: typ, Payload: []byte(`{}`), TS: 1})
		if shown, counted := b.Len() > 0, slices.Contains(store.TranscriptEvents, typ); shown != counted {
			t.Errorf("%s: shown %v, counted %v", typ, shown, counted)
		}
	}
}
