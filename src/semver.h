#pragma once

#include <QString>

// Version order, as swbctl's `version --compare` (switchboard-core: internal/release/semver.go, ported line for
// line): SemVer 2.0 (0.2.0, 0.2.1-dev.5+g1a2b3c4, 0.2.0-rc.1) by its precedence, build metadata
// ignored; and the builds from before the split, 0.1.0.r142.g1e276b0[.dirty], by their commit
// count among themselves and as 0.1.0 against SemVer. The app uses it for one thing only: whether
// to offer Update server (the server's version against the swbctl it pins).
namespace SemVer {
// -1 when a is older than b, 0 the same, 1 newer; ok false when either can't be ordered ("dev",
// "none", anything else)
int compare(const QString &a, const QString &b, bool *ok);
// a release: SemVer without build metadata and without a "dev" pre-release identifier
bool isRelease(const QString &v);
// a development build: "dev", or SemVer with a "dev" pre-release identifier (0.2.1-dev.5+g…)
bool isDev(const QString &v);
// a pre-release (1.0.0-rc.1): SemVer with a pre-release part; a dev build is one too
bool isPrerelease(const QString &v);
} // namespace SemVer
