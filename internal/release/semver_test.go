package release

import "testing"

func TestCompare(t *testing.T) {
	for _, c := range []struct {
		a, b string
		want string
	}{
		{"0.2.0", "0.2.0", "same"},
		{"0.2.1", "0.2.0", "newer"},
		{"0.2.0", "0.10.0", "older"},
		{"0.2.0-rc.1", "0.2.0", "older"},
		{"0.2.1-dev.5+g1a2b3c4", "0.2.0", "newer"},
		{"0.2.1-dev.5+g1a2b3c4", "0.2.1", "older"},
		{"0.2.1-dev.5+g1a2b3c4", "0.2.1-dev.12+gabcdef0", "older"},
		{"0.2.0-rc.1.dev.3+g1", "0.2.0-rc.1", "newer"},
		{"0.2.0+build.1", "0.2.0+build.2", "same"},
		{"0.2.0-alpha", "0.2.0-1", "newer"},
		{"v0.2.0", "0.2.0", "same"},
		{"0.1.0.r142.g1e276b0", "0.1.0.r9.gabcdef0", "newer"},
		{"0.1.0.r142.g1e276b0.dirty", "0.2.0", "older"},
		{"0.2.0", "0.1.0.r900.g1e276b0", "newer"},
		{"dev", "0.2.0", "unknown"},
		{"none", "0.2.0", "unknown"},
		{"0.2", "0.2.0", "unknown"},
		{"01.2.3", "1.2.3", "unknown"},
	} {
		if got := CompareWord(c.a, c.b); got != c.want {
			t.Errorf("%s vs %s: %s, want %s", c.a, c.b, got, c.want)
		}
	}
}
