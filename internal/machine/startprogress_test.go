package machine

import (
	"fmt"
	"strings"
	"testing"
)

// docker pull's plain output, layer by layer: layers already here count as done.
func TestPullLayers(t *testing.T) {
	out := `sha256:faa6c3d6: Pulling from sb/p-pj_x
25f1d6b1951a: Already exists
0a1b2c3d4e5f: Pulling fs layer
6a7b8c9d0e1f: Pulling fs layer
0a1b2c3d4e5f: Waiting
0a1b2c3d4e5f: Downloading
0a1b2c3d4e5f: Verifying Checksum
0a1b2c3d4e5f: Download complete
0a1b2c3d4e5f: Extracting
0a1b2c3d4e5f: Pull complete
6a7b8c9d0e1f: Download complete
6a7b8c9d0e1f: Pull complete
Digest: sha256:faa6c3d6b0628f296a9d84a923b05228812c3b71e179350b4d1b064d3e43df4e
Status: Downloaded newer image
`
	var seen []string
	tail := pullLayers(strings.NewReader(out), func(done, total int) { seen = append(seen, fmt.Sprintf("%d/%d", done, total)) })
	if got := strings.Join(seen, " "); got != "1/1 1/2 1/3 2/3 3/3" {
		t.Errorf("progress: %s", got)
	}
	if !strings.HasSuffix(tail, "Status: Downloaded newer image") {
		t.Errorf("tail: %q", tail)
	}
}

// A start's reports are nil-safe outside a start.
func TestProgressNil(t *testing.T) {
	var p *startProgress
	p.report("pulling", 1, 2)
}
