package release

import (
	"encoding/json"
	"fmt"
	"regexp"
)

// Manifest is a release's manifest.json, as .github/workflows/release.yml writes it:
//
//	{"version": "0.2.0", "commit": "<sha>", "api": 2, "api_min": 1, "protocol": 3, "setup_schema": 1,
//	 "assets": {"swbctl-linux-amd64": {"sha256": "<hex>", "size": 41234567}, "swbctl-linux-arm64": …,
//	            "contract-fixtures.tar.gz": …}}
//
// The levels are compat.json's at that commit (docs/site/reference/versions.md), so a client can
// tell what a release speaks before it downloads it. manifest.json.sig signs its exact bytes:
// they are verified as read and never re-encoded. Fields a reader doesn't know are ignored.
type Manifest struct {
	Version     string           `json:"version"`
	Commit      string           `json:"commit"`
	API         int              `json:"api"`
	APIMin      int              `json:"api_min"`
	Protocol    int              `json:"protocol"`
	SetupSchema int              `json:"setup_schema"`
	Assets      map[string]Asset `json:"assets"`
}

// Asset is one file of a release.
type Asset struct {
	SHA256 string `json:"sha256"`
	Size   int64  `json:"size"`
}

// The release's file names.
const (
	ManifestName  = "manifest.json"
	SignatureName = "manifest.json.sig"
	FixturesName  = "contract-fixtures.tar.gz"
)

// Arches are the CPUs a release is built for (Linux only: DESIGN section 7).
var Arches = []string{"amd64", "arm64"}

// ValidArch says whether arch is one a release has. (An arch read from a server goes into a
// file name and a URL: nothing else may.)
func ValidArch(arch string) bool {
	for _, a := range Arches {
		if a == arch {
			return true
		}
	}
	return false
}

// BinaryAsset is swbctl's asset name for a CPU: swbctl-linux-<arch>.
func BinaryAsset(arch string) string { return "swbctl-linux-" + arch }

var (
	hexSHA256 = regexp.MustCompile(`^[0-9a-f]{64}$`)
	assetName = regexp.MustCompile(`^[A-Za-z0-9][A-Za-z0-9._-]*$`)
)

// ParseManifest reads and checks a manifest.json (not its signature: Verify does both).
func ParseManifest(b []byte) (*Manifest, error) {
	var m Manifest
	if err := json.Unmarshal(b, &m); err != nil {
		return nil, fmt.Errorf("manifest.json isn't a release manifest: %v", err)
	}
	if !IsRelease(m.Version) {
		return nil, fmt.Errorf("manifest.json's version %q isn't a release version", m.Version)
	}
	if len(m.Assets) == 0 {
		return nil, fmt.Errorf("manifest.json lists no files")
	}
	for name, a := range m.Assets {
		if !assetName.MatchString(name) || name == ManifestName || name == SignatureName {
			return nil, fmt.Errorf("manifest.json lists a file named %q", name)
		}
		if !hexSHA256.MatchString(a.SHA256) || a.Size <= 0 {
			return nil, fmt.Errorf("manifest.json's entry for %s has no valid sha256 and size", name)
		}
	}
	return &m, nil
}

// Binary is the entry for swbctl on arch.
func (m *Manifest) Binary(arch string) (Asset, error) {
	a, ok := m.Assets[BinaryAsset(arch)]
	if !ok {
		return Asset{}, fmt.Errorf("release %s has no swbctl for linux/%s", m.Version, arch)
	}
	return a, nil
}
