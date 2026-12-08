# Releasing swbctl

A release is a tag `vX.Y.Z` with these assets, built and signed by `.github/workflows/release.yml`:

| Asset | What |
|---|---|
| `swbctl-linux-amd64`, `swbctl-linux-arm64` | the binary (static, `CGO_ENABLED=0 -trimpath`) |
| `manifest.json` | `version`, `commit`, the levels (`api`, `api_min`, `protocol`, `setup_schema`, from `docs/site/reference/compat.json`) and every other asset's SHA-256 and size |
| `manifest.json.sig` | one line: the base64 of the Ed25519 signature of `manifest.json` |
| `checksums.txt` | for `sha256sum -c` (a convenience: the signed manifest is what counts) |
| `contract-fixtures.tar.gz` | `compat.json`, the setup protocol goldens and `diff-lines.json`, for the app's tests |

## Versions

SemVer, independent of the app's and Android's. `scripts/version.sh` prints a build's version:

- a clean checkout of a release tag: `0.2.0` (`0.2.0-rc.1` at an rc tag);
- anything else: `0.2.1-dev.<commits since v0.2.0>+g<7-char sha>[.dirty]` (`.dirty`: uncommitted changes or untracked files git doesn't ignore); after a release candidate, `0.2.0-rc.1.dev.<n>+g<sha>`. Both sort after the tag they count from and before the next release, which `swbctl version --compare` and the app's update offer rely on.

It fails without git history or a `vX.Y.Z` tag (no guessing). A build without history sets `SB_VERSION`, which must be SemVer. The tags start at `v0.1.0`, put on the import commit as the baseline; no release is built for it.

`scripts/next-version.sh` works out the next version from the commit subjects since the last final tag (`-rc.N` tags don't count):

| Commits since the last release | Before 1.0 | From 1.0 |
|---|---|---|
| any breaking change: `type!:` or a `BREAKING CHANGE:` footer | minor | major |
| `feat` | minor | minor |
| `fix`, `perf`, `refactor`, any other prefix (`core:`, `desktop:`) or none | patch | patch |
| only `docs`, `test`, `style`, `chore`, `ci` | nothing to release | nothing to release |

Merge commits don't count; the commits they bring in do. The release notes list the counted commits under Breaking, Features and Fixes.

## Cutting a release

1. Make sure `main` is green in CI.
2. On GitHub, open **Actions → Release → Run workflow**, keep the branch on **main**, then pick:
   - **bump:** `auto` (the table above), or force `patch`, `minor` or `major`. `major` before 1.0 gives `1.0.0`, which is the public launch.
   - **prerelease:** a release candidate `X.Y.Z-rc.N`, marked pre-release and never "latest".
3. Click **Run workflow**. From a terminal, the same run is:
   ```sh
   gh workflow run release.yml -R Sh1d0w/switchboard-core --ref main -f bump=auto -f prerelease=false
   gh run watch -R Sh1d0w/switchboard-core
   ```

The run plans, then calls `ci.yml` (tests at that exact commit), builds both binaries, signs, creates a **draft** release, uploads the assets, downloads them back and checks them, and publishes. Publishing creates the tag at the planned commit, so a failed run leaves no tag behind. The run's summary shows the version and the notes. "Nothing to release" ends the run green.

**The first release, v0.2.0.** `auto` counts from `v0.1.0`. If only fixes have landed since the import, it says `0.1.1`: run it with **bump: minor**. The usual path is `v0.2.0-rc.1` first (prerelease on), tested by hand, then a run from the same commit with prerelease off, which gives `v0.2.0`.

**After a release:** the app pins it with `bin/bump-swbctl <version>` in the app repo, in a commit of its own.

## The signing key

Plain Ed25519. The private key (PEM, PKCS#8) is the repository secret `SB_RELEASE_KEY`. Only the "Sign" step of `release.yml` reads it, through `swbctl release sign`, which also takes the key as the base64 of its raw 32-byte seed, never prints it, and refuses a key the binary doesn't trust. The public key is `docs/release.pub` (PEM), and `internal/release/keys.go` holds it as raw base64.

**Until the first keys exist,** `keys.go` holds a marked placeholder instead. A swbctl built with it trusts no key, so it fails closed: `release verify`, `release fetch`, `self-update` and `server update` refuse with "this swbctl has no release key built in", a release-build server refuses every update, and the release job stops at its build step ("swbctl trusts no release key").

`swbctl version --json` lists the keys a build knows, each with its **id** (the first 16 hex characters of the SHA-256 of the raw 32-byte public key, as printed below) and its status. The status decides what the key may do:

| Status | Verifies | Signs (`release sign`) |
|---|---|---|
| `current` | any release | yes |
| `next` | nothing | no |
| `retired` | releases up to its `max_version` only | no |
| `test` (a dry-run build only, below) | any release | yes |

There are two keys from the first release on. **Current** signs, and is in the secret. **Next** is kept offline only; its public key is listed in `keys.go` ahead of the rotation that makes it current, but it verifies nothing before then, so a stolen next key signs nothing a swbctl accepts. A retired key carries the highest version it signed (`{"retired", "<key>", "0.4.2"}`): a release above that signed with it is refused, so a retired key that leaks later can't vouch for anything new.

This private repository's plan has no environment protection, so the key is a plain repository secret, and that is weaker than it looks. `release.yml`'s checks (manual dispatch, `main` only, the key in one step) prevent accidents, not abuse. Any workflow run on any branch can read a repository secret, so anyone, or any agent, who can push a branch here could read the key with a workflow of their own. Keep write access to this repo to yourself. When the repo goes public, or the plan allows it, move the secret into an environment `release` with a required reviewer and `main` as its only branch.

### Generating the keys (once, on your own computer)

Run this yourself, on your own computer. Neither key file goes into the repo, a chat, a scratch folder or a Claude session. Use a folder on storage you keep offline: an encrypted USB stick, or move the files into your password manager afterwards.

```sh
cd /run/media/$USER/<your-usb>/switchboard-release   # an offline place of your choice
umask 077                                             # key files readable by you only
openssl genpkey -algorithm ed25519 -out release-key-1.pem   # current
openssl genpkey -algorithm ed25519 -out release-key-2.pem   # next (stays offline)
openssl pkey -in release-key-1.pem -pubout -out release-1.pub
openssl pkey -in release-key-2.pem -pubout -out release-2.pub

# the secret: piped from the file, so the key never appears in your shell history or argv
gh secret set SB_RELEASE_KEY -R Sh1d0w/switchboard-core < release-key-1.pem

# public keys for the repo: docs/release.pub, and the raw form + id for internal/release/keys.go
cp release-1.pub ~/Work/tries/switchboard-core/docs/release.pub
# (the raw key is the last 32 bytes of the DER; the id is the start of its SHA-256)
for k in release-1.pub release-2.pub; do
  echo "$k key: $(openssl pkey -pubin -in "$k" -outform DER | tail -c 32 | base64)"
  echo "$k id:  $(openssl pkey -pubin -in "$k" -outform DER | tail -c 32 | sha256sum | cut -c1-16)"
done
```

Commit `docs/release.pub`, and replace the placeholder line in `internal/release/keys.go` with the two raw keys:

```go
var releaseKeys = []struct{ status, raw, max string }{
	{"current", "<release-1.pub key>", ""}, // id <release-1.pub id>
	{"next", "<release-2.pub key>", ""},    // id <release-2.pub id>
}
```

Then `go test ./internal/release` checks they parse, and `swbctl version --json` shows both ids. These commands were checked on OpenSSL 4.1.1 with a throwaway key: Go's `x509.ParsePKCS8PrivateKey` and `x509.ParsePKIXPublicKey` read the same files, and openssl and Go verify each other's signatures.

### Verifying a release by hand

Use a `docs/release.pub` you trust: the one in your own checkout, at a commit you have reviewed. A copy downloaded beside the release is no proof.

```sh
V=0.2.0
gh release download v$V -R Sh1d0w/switchboard-core -D ~/swb-$V -p 'swbctl-linux-amd64' -p 'manifest.json*'
cd ~/swb-$V
base64 -d manifest.json.sig > sig.bin
openssl pkeyutl -verify -pubin -inkey ~/Work/tries/switchboard-core/docs/release.pub -rawin -in manifest.json -sigfile sig.bin
#   → Signature Verified Successfully
sha256sum swbctl-linux-amd64; jq -r '.assets["swbctl-linux-amd64"].sha256' manifest.json   # the same hash twice
jq -r .version manifest.json                                                               # → 0.2.0
```

`swbctl release verify --all manifest.json` does the same with the keys built into swbctl, and checks every file beside it against the manifest. `swbctl release verify swbctl-linux-amd64` checks one file against the `manifest.json` beside it.

### Rotating the key

**Planned rotation** (yearly, or when someone with access to the repo leaves). Copies in the field accept only their current key, so the new key becomes current in two releases:
1. Generate key 3 offline, as above.
2. **Transition release T:** `keys.go` lists key 1 **and** key 2 as `current`, and key 3 as `next`. It is signed with key 1 (the secret doesn't change), so every copy in the field accepts it, and T accepts key 2's signatures.
3. Update what you run to T or later: servers (`swbctl server update`; their machines follow), your own swbctl (`swbctl self-update`), the app's pin. A copy that skips T can't take the releases after it.
4. **The release after T:** `keys.go` gets key 2 `current`, key 1 `{"retired", "<key 1>", "<T>"}` (it still verifies releases up to T, so `release fetch --version <old>` keeps working) and key 3 `next`. `docs/release.pub` becomes key 2's public key. `gh secret set SB_RELEASE_KEY < release-key-2.pem`, then release.
5. Keep key 1 offline until no supported version needs it, then destroy it.

**The key leaked:**
1. `gh secret delete SB_RELEASE_KEY` at once: a release then fails closed at "Sign".
2. `keys.go`: drop key 1 entirely (never retire a leaked key), make key 2 `current` and a new key 3 `next`; `docs/release.pub` becomes key 2's; `gh secret set SB_RELEASE_KEY < release-key-2.pem`. Release a patch P and update the app's pin. The app itself was safe either way: it pins swbctl by SHA-256 (`swbctl.lock`), not by signature.
3. **Everything that trusts key 1 is updated to P by hand**, because P is signed with key 2, which those copies don't accept (it was their next key). Until then, whoever can put a file in their way can hand them a release signed with key 1. On each computer: download P's `swbctl-linux-<arch>`, `manifest.json` and `manifest.json.sig`; check them with openssl against the new `docs/release.pub` ("Verifying a release by hand"); then `install -m 755 swbctl-linux-<arch> ~/.local/bin/swbctl` and put the release's signature beside it: P's own binary writes it (`XDG_CACHE_HOME=$PWD/c ./swbctl-linux-<arch> release fetch --from <that dir> --version P`, then copy `c/switchboard/releases/P/swbctl.sig` to `~/.local/bin/swbctl.sig`; an older swbctl can't, it doesn't accept key 2). Then `systemctl --user restart switchboard` (a server) or `switchboard-machine` (a machine). A machine can also be set up again. **Machines first or with their server:** a release machine still on a build that trusts key 1 refuses P's binary from its updated server (it logs `not taking the control plane's binary: … doesn't verify`) and stays on its build, which the server then turns away as another version, so it is offline until it is updated by hand.
4. From P on, a server refuses an update to any release older than itself, so nobody can move it back through the API to a build that trusts key 1 ([Signed updates](#signed-updates-and-the-version-floor)).

## Signed updates and the version floor

What checks a release, and against what (code: `internal/release/verify.go`):

- **A server** (`PUT /server/update/swbctl` and `swbctl.sig`, then `POST /server/update`): a development build (`dev`, or a version with a `dev` pre-release identifier) takes any upload. Every other server takes only the release's binary for its CPU, by a signature its keys accept for that version, **and never a release older than itself**. Without the floor, anyone who can reach the update endpoint could move a server back to a signed release that still trusts a key revoked since. Going back is by hand on the server's computer (`swbctl.prev` or `swbctl.old`: docs/site/how-to/update.md, "Going back").
- **A machine** (`GET /machine/v1/binary` and `binary.sig`): a machine that isn't a development build runs its control plane's binary only with the release's signature, which the server keeps beside its own binary (`swbctl.sig`) and serves. No floor: the machine follows its control plane's build exactly. So a release server needs its `swbctl.sig`: `swbctl server update` and `swbctl self-update` keep it; anything else that installs a release on a server must too.
- **Downloads** (`release fetch`, `self-update`, `server update`): always checked, whatever the build.

## A run failed

Re-running is safe. "Re-run all jobs" and "Re-run failed jobs" both build the same commit, and nothing is tagged until the last step.

| Where | What to do |
|---|---|
| **Plan**: "Run Release from main" | Start it from `main`. |
| **Plan**: shallow clone, or a tag that isn't `vX.Y.Z` | Fix or delete that tag (`git push --delete origin <tag>`). |
| **Test** | A real failure at that commit. Fix it on `main` and start a new run. Don't re-run, because a re-run tests the same commit. |
| **Build** | Re-run. If `version --json` disagrees with `compat.json`, the code and `compat.json` are out of step: fix that on `main`. |
| **Sign**: `SB_RELEASE_KEY is not set` | Set the secret (above), then re-run failed jobs. |
| **Build**: "swbctl trusts no release key" | `internal/release/keys.go` still holds the placeholder: generate the keys and commit them (above). |
| **Sign**: "isn't one this swbctl trusts" | The secret and `keys.go` hold different keys. Fix whichever is wrong, then start a new run (the binary carries `keys.go`). |
| **Verify**: openssl says the signature doesn't verify | The secret and `docs/release.pub` are different keys. Fix whichever is wrong, then re-run. |
| **Draft / upload / verify the draft** | Re-run failed jobs. The draft is found and reused, and its assets are overwritten (`--clobber`). |
| **Publish**: the tag points at another commit | Something tagged by hand in between. Delete the release and the tag, then start a new run. |
| "The tag exists without a release" | Someone pushed the tag by hand. If it's at the right commit, delete it (`git push --delete origin vX.Y.Z`) and re-run. The run creates it again. |
| A stale draft for a version no longer planned | `gh release delete vX.Y.Z -R Sh1d0w/switchboard-core --yes`. A draft has no tag, so nothing else changes. |

**A bad published release:** never reuse its version. Fix it on `main` and release the next patch. Delete the bad release and its tag only if no app has pinned it yet (check `swbctl.lock` in the app repo). If you turn on GitHub's immutable releases for this repo, the draft → upload → publish order already fits it: assets are only ever changed while the release is a draft.

## A dry run, on your own computer

The release steps can be run end to end without GitHub and without the real key, with a throwaway key that is created and deleted in a temporary folder. This is how M3 was checked. Two settings exist for it only:

- `-ldflags "-X <module>/internal/release.testKey=<raw public key, base64>"` builds a swbctl that also trusts that key, listed as `"status": "test"` in `version --json`. `release.yml` refuses such a binary.
- `SB_RELEASE_TEST_URL=http://127.0.0.1:PORT` makes `release fetch`, `self-update` and `server update` download from a local server instead of GitHub. That server must use GitHub's paths: `/<owner>/<repo>/releases/download/v<V>/<file>`, `/<owner>/<repo>/releases/latest/download/<file>`, and the API under `/api` (`/api/repos/<owner>/<repo>/releases/tags/v<V>`, `…/releases/latest`, and the asset URLs those name). It must be on this computer (`127.0.0.1`, `::1` or `localhost`; anything else is refused), it gets no token at all (so it serves the public paths, as for a public repository), may answer over plain http, and swbctl says on stderr that a test setting is in use. Signatures are checked as always.

```sh
T=$(mktemp -d) && cd "$T" && umask 077
openssl genpkey -algorithm ed25519 -out test-key.pem
pub=$(openssl pkey -in test-key.pem -pubout -outform DER | tail -c 32 | base64)
m=$(cd ~/Work/tries/switchboard-core && go list -m)
for a in amd64 arm64; do
  (cd ~/Work/tries/switchboard-core && CGO_ENABLED=0 GOOS=linux GOARCH=$a go build -trimpath \
    -ldflags "-X $m/internal/core.Build=0.9.0 -X $m/internal/release.testKey=$pub" -o "$T/swbctl-linux-$a" ./cmd/swbctl)
done
# manifest.json and checksums.txt: the release job's "manifest.json and checksums.txt" step, run in $T
SB_RELEASE_KEY="$(cat test-key.pem)" ./swbctl-linux-amd64 release sign manifest.json > manifest.json.sig
./swbctl-linux-amd64 release verify --all manifest.json
openssl pkey -in test-key.pem -pubout -out test.pub
base64 -d manifest.json.sig > sig.bin && openssl pkeyutl -verify -pubin -inkey test.pub -rawin -in manifest.json -sigfile sig.bin
cd / && rm -r "$T"   # the throwaway key goes with it
```

Point `XDG_CACHE_HOME` at a temporary folder too, so test releases never land in your real release cache, and `SB_ADDR` at a scratch server, never yours.

## Before the repo goes public

- Run gitleaks over the whole repo: CI runs it on every push. Run a privacy grep for the tailnet name, the servers' IPs and home paths: `git grep -nE '\.ts\.net|([0-9]{1,3}\.){3}[0-9]{1,3}|/home/[a-z]|/root/'`. Findings are fixed, or the user decides.
- Move `SB_RELEASE_KEY` into a protected environment, and add `actions/attest-build-provenance` to the release job.
