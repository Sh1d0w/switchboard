package core

import (
	"io"
	"strings"
	"testing"
)

// A plain (not streamed) response larger than the meter's buffer still has its usage read:
// vendors put it at the top level, usually last, after a large output such as an image.
func TestMeterReadsUsagePastItsBuffer(t *testing.T) {
	big := strings.Repeat("x", meterBodyCap+1<<20)
	for name, c := range map[string]struct {
		body    string
		in, out int64
	}{
		"usage last":  {`{"choices":[{"message":{"content":"` + big + `"}}],"usage":{"prompt_tokens":120,"completion_tokens":30}}`, 120, 30},
		"usage first": {`{"usage":{"input_tokens":7,"output_tokens":9},"content":[{"type":"text","text":"` + big + `"}]}`, 7, 9},
		"google":      {`{"candidates":[{"content":{"parts":[{"text":"` + big + `"}]}}],"usageMetadata":{"promptTokenCount":50,"candidatesTokenCount":5}}`, 50, 5},
		// a "usage" key inside the model's own output isn't the vendor's report
		"nested only": {`{"choices":[{"message":{"content":"` + big + `","usage":{"prompt_tokens":999}}}],"note":"\"usage\":{\"prompt_tokens\":1}"}`, 0, 0},
	} {
		t.Run(name, func(t *testing.T) {
			var got tokenUsage
			m := &meter{ReadCloser: io.NopCloser(strings.NewReader(c.body)), done: func(u tokenUsage, _ timing) { got = u }}
			if _, err := io.Copy(io.Discard, m); err != nil {
				t.Fatal(err)
			}
			_ = m.Close()
			if got.input != c.in || got.output != c.out {
				t.Fatalf("usage %+v, want input %d output %d", got, c.in, c.out)
			}
		})
	}
}
