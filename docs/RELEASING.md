# Releasing the desktop app

The app has SemVer tags of its own, `vMAJOR.MINOR.PATCH`, independent of switchboard-core's. The
first release is `v1.0.0`; `v0.1.0` (from before the split) is only the tag the versions count
from. `scripts/version.sh` gives a clean checkout of a tag that version, and anything else
`<next patch>-dev.<commits>+g<sha>[.dirty]`. The package's `pkgver` is the release as it is, or
Arch's VCS form (`1.0.0.r5.g1a2b3c4`) between releases.

Which number: a change that breaks something users rely on → major; a feature → minor; a fix →
patch. Commits that are only `docs`, `test`, `style`, `chore` or `ci` need no release.

## Steps

1. **Pin the swbctl release the app should drive**, when it changes:
   ```sh
   bin/bump-swbctl 1.0.0            # --pubkey FILE for the first bump (no pinned swbctl yet)
   git commit -m "build: pin swbctl 1.0.0" swbctl.lock tests/fixtures
   ```
   It verifies the release's signed manifest before anything of it runs and rewrites
   `swbctl.lock` and `tests/fixtures/` together.
2. **Run CI** on the commit to release: `gh workflow run ci.yml --ref main`, then
   `gh run watch`. Both jobs must be green.
3. **Check by hand** with a package built from that commit (`bin/install`): first run on a clean
   user (download, verify, **On this computer**), and **Update server** against a server on the
   previous release.
4. **Tag it** on `main` and push the tag:
   ```sh
   git tag -a v1.0.0 -m "Switchboard desktop 1.0.0"
   git push origin v1.0.0
   ```
5. **Tell core** the release is out: in switchboard-core's `docs/site/reference/compat.json`, set
   `clients.desktop.released_api` to the app's `clientApi` (and `range_since` the first time).
   That is what lets the server raise `api_min` later, so do it only once the release is
   installed, not before.

Users update with `git pull && bin/install`.
