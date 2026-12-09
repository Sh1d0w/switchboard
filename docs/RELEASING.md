# Releasing the desktop app

A release is a tag `vX.Y.Z` and a GitHub release with these assets, built by
`.github/workflows/release.yml`:

| Asset | What |
|---|---|
| `switchboard-agents-<pkgver>-1-x86_64.pkg.tar.zst` | the Arch package, built by `makepkg` from `pkgbuild/PKGBUILD` in an `archlinux:latest` container; with the seed (`/usr/lib/switchboard/swbctl` and `swbctl.sig`), the swbctl the app pins, from switchboard-core's public release ([The seed](#the-seed)) |
| `SHA256SUMS` | the package's SHA-256, for `sha256sum -c` |

The release notes say how to install it, which swbctl the package carries, and the changes.

x86_64 only: there is no official Arch Linux image for arm64 (Arch Linux ARM is a separate
project), so on aarch64 the app is installed from source with `bin/install`.

## Versions

SemVer, independent of switchboard-core's and Android's. `scripts/version.sh` prints a build's
version (`switchboard --version` prints it too, and Settings shows it):

- a clean checkout of a release tag: `1.0.0` (`1.0.0-rc.1` at an rc tag);
- anything else: `1.0.1-dev.<commits since v1.0.0>+g<7-char sha>[.dirty]`; after a release
  candidate, `1.0.0-rc.1.dev.<n>+g<sha>`.

It fails without git history or a `vX.Y.Z` tag. A build without history sets `SB_VERSION`, which
must be SemVer. `v0.1.0` (from before the split) is only the tag the versions count from; no
release is built for it.

The package's `pkgver` is the version in a form pacman orders the same way
(`scripts/pkgver.sh`): `1.0.0`, `1.0.0rc.1` for a release candidate, and between releases
`1.0.1dev.5.g1a2b3c4[.dirty]`. So a release candidate sorts before its release, and a build from
source between two releases sorts between them.

`scripts/next-version.sh` (the same script as switchboard-core's) works out the next version from
the commit subjects since the last final tag (`-rc.N` tags don't count):

| Commits since the last release | Before 1.0 | From 1.0 |
|---|---|---|
| any breaking change: `type!:` or a `BREAKING CHANGE:` footer | minor | major |
| `feat` | minor | minor |
| `fix`, `perf`, `refactor`, any other prefix (`build:`) or none | patch | patch |
| only `docs`, `test`, `style`, `chore`, `ci` | nothing to release | nothing to release |

A breaking change is one that breaks something users rely on. Merge commits don't count; the
commits they bring in do. The release notes list the counted commits under Breaking, Features,
Fixes (`fix`, `perf`) and Other (`refactor`, any other prefix, none). Each `@` and `#` in a
subject is followed by an invisible zero-width space (`&#8203;`), so a subject's `@name` notifies
nobody and `#123` links no issue.

## Cutting a release

1. **Pin the swbctl release the app should drive**, when it changes, in a commit of its own:
   ```sh
   bin/bump-swbctl 1.0.0            # --pubkey FILE for the first bump (no pinned swbctl yet)
   git commit -m "build: pin swbctl 1.0.0" swbctl.lock tests/fixtures
   ```
   It verifies the release's signed manifest before anything of it runs and rewrites
   `swbctl.lock` and `tests/fixtures/` together.
2. **Check by hand** with a package built from that commit (`bin/install`): first run on a clean
   user (download, verify, **On this computer**), and **Update server** against a server on the
   previous release.
3. **Run the release** from `master` (the default branch; the workflow refuses any other). On
   GitHub, open **Actions → Release → Run workflow**, keep the branch on **master**, then pick:
   - **bump:** `auto` (the table above), or force `patch`, `minor` or `major`.
   - **prerelease:** a release candidate `X.Y.Z-rc.N`, marked pre-release and never "latest".

   From a terminal, the same run is:
   ```sh
   gh workflow run release.yml -R Sh1d0w/switchboard --ref master -f bump=auto -f prerelease=false
   gh run watch -R Sh1d0w/switchboard
   ```
4. **Tell core** the release is out: in switchboard-core's `docs/site/reference/compat.json`, set
   `clients.desktop.released_api` to the app's `clientApi` (and `range_since` the first time).
   That is what lets the server raise `api_min` later, so do it only once the release is
   installed, not before.

The run:

1. **Plan:** refuses any branch but `master`, works out the version and the notes
   (`scripts/next-version.sh`), and refuses a 0.x version. "Nothing to release" ends the run
   green.
2. **Test:** calls `ci.yml` at that exact commit (the app's tests on Arch's Qt 6, shellcheck and
   the scripts' tests), without secrets.
3. **Build**, in `archlinux:latest` as a build user (makepkg refuses root): seeds swbctl
   (`bin/seed-swbctl`); tags the commit locally and checks `scripts/version.sh` gives the planned
   version; runs `makepkg` with `SB_VERSION` set to it; then checks the package's file name, its
   `.PKGINFO` pkgver, that `switchboard --version` prints the version, and the seed's SHA-256
   against `swbctl.lock` and its `swbctl.sig`.
4. **Publish:** writes `SHA256SUMS`, creates a **draft** release with the notes, uploads the
   two files, downloads them back and compares them byte for byte (and runs the install's
   `sha256sum -c`), then publishes: latest, or pre-release for an rc.

Publishing creates the tag at the planned commit, so a failed run leaves no tag behind. The run's
summary shows the version, the notes, the package's SHA-256 and the swbctl it carries.

**The first release, v1.0.0.** `auto` counts from `v0.1.0` and would give `0.2.0`, so the first
release runs with **bump: major** both times (the plan refuses any 0.x version): `v1.0.0-rc.1`
first (prerelease on), tested by hand, then a run from the same commit with prerelease off,
which gives `v1.0.0`. From then on `auto` is right.

```sh
gh workflow run release.yml -R Sh1d0w/switchboard --ref master -f bump=major -f prerelease=true
```

## The seed

The package carries the swbctl the app pins, so its first run needs no network. The "Seed swbctl"
step (`bin/seed-swbctl`) downloads that release's `swbctl-linux-amd64`, `manifest.json` and
`manifest.json.sig` from switchboard-core's public release page (no token or secret: both
repositories are public), checks the binary against `swbctl.lock` and has that very swbctl check
it against the release's signed manifest. Any failure fails the build: a release never ships
without the seed. The `CORE_RELEASES_TOKEN` secret earlier releases used is no longer read:
delete it (`gh secret delete CORE_RELEASES_TOKEN -R Sh1d0w/switchboard`) and revoke its token.

## Installing a release

The package is built against Arch's Qt of the release day: update the system first
(`sudo pacman -Syu`). Download the package and `SHA256SUMS` from the release page (with a
browser, or with curl), check the package and install it; in an empty folder:

```sh
curl -fLO https://github.com/Sh1d0w/switchboard/releases/download/vX.Y.Z/switchboard-agents-<pkgver>-1-x86_64.pkg.tar.zst
curl -fLO https://github.com/Sh1d0w/switchboard/releases/download/vX.Y.Z/SHA256SUMS
sha256sum -c --ignore-missing SHA256SUMS && sudo pacman -U switchboard-agents-*.pkg.tar.zst
```

pacman also takes the package's URL directly (without the checksum check):
`sudo pacman -U https://github.com/Sh1d0w/switchboard/releases/download/vX.Y.Z/switchboard-agents-<pkgver>-1-x86_64.pkg.tar.zst`.

From source, as before: `git pull && bin/install` in a clone (it seeds the package from
switchboard-core's public release when it can).

The app doesn't check for new app releases itself. It only says "update the app" when the server
speaks an API level this app can't (or a newer one: then everything still works).

## A run failed

Re-running is safe. "Re-run all jobs" and "Re-run failed jobs" both build the same commit, and
nothing is tagged until the last step.

| Where | What to do |
|---|---|
| **Plan**: "Run Release from master" | Start it from `master`. |
| **Plan**: "would be a 0.x release" | Run with **bump: major** (the first release). |
| **Plan**: shallow clone, or a tag that isn't `vX.Y.Z` | Fix or delete that tag (`git push --delete origin <tag>`). |
| **Test** | A real failure at that commit. Fix it on `master` and start a new run. Don't re-run, because a re-run tests the same commit. |
| **Build**: "Seed swbctl" fails | The pinned release's files couldn't be downloaded (GitHub or the network: re-run failed jobs), or they don't match `swbctl.lock` and the signed manifest (a real failure: fix the pin with `bin/bump-swbctl` on `master` and start a new run). [The seed](#the-seed). |
| **Build**: "scripts/version.sh says …" or "vX.Y.Z exists already" | A tag was pushed by hand in between. Delete it (`git push --delete origin vX.Y.Z`) and start a new run. |
| **Build**: makepkg or a package check | A real failure at that commit (an Arch or Qt update can cause one): fix it on `master` and start a new run. A flaky download: re-run failed jobs. |
| **Draft / upload / verify the draft** | Re-run failed jobs. The draft is found and reused, and its assets are overwritten (`--clobber`). |
| **Publish**: the tag points at another commit | Something tagged by hand in between. Delete the release and the tag, then start a new run. |
| "The tag exists without a release" | Someone pushed the tag by hand. If it's at the right commit, delete it (`git push --delete origin vX.Y.Z`) and re-run. The run creates it again. |
| A stale draft for a version no longer planned | `gh release delete vX.Y.Z -R Sh1d0w/switchboard --yes`. A draft has no tag, so nothing else changes. |

**A bad published release:** never reuse its version. Fix it on `master` and release the next
patch. Delete the bad release and its tag only if nobody installed it yet.
