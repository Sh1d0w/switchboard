// Package release: Switchboard's releases. Today only the version ordering (`swbctl version
// --compare`, setup-host.sh's "a newer install is kept"); M3 adds the release manifest, its
// signature check, the downloads and the atomic install (DESIGN section 3: source.go,
// manifest.go, verify.go, install.go, keys.go).
package release

import (
	"strconv"
	"strings"
)

// Compare orders two versions: -1 when a is older than b, 0 the same, 1 newer. ok is false
// when either can't be ordered ("dev", "none", anything else unparsable).
//
// Understood: SemVer 2.0 (0.2.0, 0.2.1-dev.5+g1a2b3c4, 0.2.0-rc.1), ordered by its
// precedence (build metadata ignored); and the builds before the split, 0.1.0.r142.g1e276b0
// [.dirty], ordered by their commit count among themselves and as 0.1.0 against SemVer.
func Compare(a, b string) (cmp int, ok bool) {
	va, oka := parse(a)
	vb, okb := parse(b)
	if !oka || !okb {
		return 0, false
	}
	for i := range 3 {
		if va.core[i] != vb.core[i] {
			return sign(va.core[i] - vb.core[i]), true
		}
	}
	if va.legacy >= 0 && vb.legacy >= 0 {
		return sign(va.legacy - vb.legacy), true
	}
	// a release outranks its pre-releases
	switch {
	case len(va.pre) == 0 && len(vb.pre) == 0:
		return 0, true
	case len(va.pre) == 0:
		return 1, true
	case len(vb.pre) == 0:
		return -1, true
	}
	for i := 0; i < len(va.pre) && i < len(vb.pre); i++ {
		if c := comparePre(va.pre[i], vb.pre[i]); c != 0 {
			return c, true
		}
	}
	return sign(len(va.pre) - len(vb.pre)), true
}

type version struct {
	core   [3]int
	pre    []string
	legacy int // the r number of a 0.1.0.rN.gSHA build, -1 otherwise
}

func parse(s string) (version, bool) {
	v := version{legacy: -1}
	s = strings.TrimPrefix(strings.TrimSpace(s), "v")
	if s == "" {
		return v, false
	}
	parts := strings.Split(s, ".")
	if len(parts) >= 4 && strings.HasPrefix(parts[3], "r") { // 0.1.0.r142.g1e276b0[.dirty]
		n, err := strconv.Atoi(parts[3][1:])
		if err != nil || n < 0 {
			return v, false
		}
		v.legacy = n
		parts = parts[:3]
		s = strings.Join(parts, ".")
	}
	s, _, _ = strings.Cut(s, "+")
	core, pre, hasPre := strings.Cut(s, "-")
	nums := strings.Split(core, ".")
	if len(nums) != 3 {
		return v, false
	}
	for i, n := range nums {
		x, err := strconv.Atoi(n)
		if err != nil || x < 0 || (len(n) > 1 && n[0] == '0') {
			return v, false
		}
		v.core[i] = x
	}
	if hasPre {
		if pre == "" {
			return v, false
		}
		v.pre = strings.Split(pre, ".")
		for _, p := range v.pre {
			if p == "" {
				return v, false
			}
		}
	}
	return v, true
}

func comparePre(a, b string) int {
	na, ea := strconv.Atoi(a)
	nb, eb := strconv.Atoi(b)
	switch {
	case ea == nil && eb == nil:
		return sign(na - nb)
	case ea == nil:
		return -1 // numeric identifiers have lower precedence
	case eb == nil:
		return 1
	}
	return strings.Compare(a, b)
}

func sign(x int) int {
	switch {
	case x < 0:
		return -1
	case x > 0:
		return 1
	}
	return 0
}

// CompareWord is `swbctl version --compare A B`'s answer: "older", "same" or "newer" (A
// against B), or "unknown" when they can't be ordered.
func CompareWord(a, b string) string {
	c, ok := Compare(a, b)
	switch {
	case !ok:
		return "unknown"
	case c < 0:
		return "older"
	case c > 0:
		return "newer"
	}
	return "same"
}
