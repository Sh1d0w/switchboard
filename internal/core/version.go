package core

// Build is this build's version (scripts/version.sh), set at build time with
// -ldflags "-X switchboard/internal/core.Build=...": the same for the app, the control plane
// and its machines. "dev" when built without it.
var Build = "dev"

// SameBuild says whether a machine runs this control plane's build. A "dev" build on either
// side matches any (only the runner and protocol, Version, must then agree).
func SameBuild(other string) bool {
	return Build == "dev" || other == "dev" || other == Build
}
