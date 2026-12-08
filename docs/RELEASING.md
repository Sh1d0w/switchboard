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
- anything else: `0.2.1-dev.<commits since v0.2.0>+g<7-char sha>[.dirty]`; after a release candidate, `0.2.0-rc.1.dev.<n>+g<sha>`. Both sort after the tag they count from and before the next release, which `swbctl version --compare` and the app's update offer rely on.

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

Plain Ed25519. The private key (PEM, PKCS#8) is the repository secret `SB_RELEASE_KEY`. Only the "Sign" step of `release.yml` reads it. The public key is `docs/release.pub` (PEM), and `internal/release/keys.go` holds it as raw base64 (M3).

There are always two keys. **Current** signs, and is in the secret. **Next** is kept offline only, and its public key is already in `keys.go`. Because every swbctl in the field already trusts next, a rotation needs no flag day.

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

Commit `docs/release.pub` and the two raw keys in `keys.go` (current first, then next). These commands were checked on OpenSSL 4.1.1 with a throwaway key: Go's `x509.ParsePKCS8PrivateKey` and `x509.ParsePKIXPublicKey` read the same files, and openssl and Go verify each other's signatures.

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

From M3 on, `swbctl release verify manifest.json` does the same with the keys built into swbctl.

### Rotating the key

**Planned rotation** (yearly, or when someone with access to the repo leaves):
1. Generate key 3 offline, as above.
2. In one PR, `keys.go` gets [key 2 (current), key 3 (next)], plus key 1 marked retired: it still verifies old releases, so `release fetch --version <old>` keeps working. `docs/release.pub` becomes key 2's public key.
3. `gh secret set SB_RELEASE_KEY < release-key-2.pem`, then release. Swbctl copies already in the field trust key 2, because it was their next key.
4. Keep key 1 offline until no supported version needs it, then destroy it.

**The key leaked:** do the same at once, but drop key 1 from `keys.go` entirely instead of retiring it. Release a patch signed with key 2 and update the app's pin. Swbctl copies older than that patch still trust key 1, so tell users to update. The app itself is safe either way, because it pins swbctl by SHA-256 (`swbctl.lock`), not by signature. If the secret itself is suspect, `gh secret delete SB_RELEASE_KEY` first: a release then fails closed at "Sign".

## A run failed

Re-running is safe. "Re-run all jobs" and "Re-run failed jobs" both build the same commit, and nothing is tagged until the last step.

| Where | What to do |
|---|---|
| **Plan**: "Run Release from main" | Start it from `main`. |
| **Plan**: shallow clone, or a tag that isn't `vX.Y.Z` | Fix or delete that tag (`git push --delete origin <tag>`). |
| **Test** | A real failure at that commit. Fix it on `main` and start a new run. Don't re-run, because a re-run tests the same commit. |
| **Build** | Re-run. If `version --json` disagrees with `compat.json`, the code and `compat.json` are out of step: fix that on `main`. |
| **Sign**: `SB_RELEASE_KEY is not set` | Set the secret (above), then re-run failed jobs. |
| **Sign**: unknown command | `swbctl release sign` is M3's. Until it lands, the workflow can't publish, by design. |
| **Verify**: openssl says the signature doesn't verify | The secret and `docs/release.pub` are different keys. Fix whichever is wrong, then re-run. |
| **Draft / upload / verify the draft** | Re-run failed jobs. The draft is found and reused, and its assets are overwritten (`--clobber`). |
| **Publish**: the tag points at another commit | Something tagged by hand in between. Delete the release and the tag, then start a new run. |
| "The tag exists without a release" | Someone pushed the tag by hand. If it's at the right commit, delete it (`git push --delete origin vX.Y.Z`) and re-run. The run creates it again. |
| A stale draft for a version no longer planned | `gh release delete vX.Y.Z -R Sh1d0w/switchboard-core --yes`. A draft has no tag, so nothing else changes. |

**A bad published release:** never reuse its version. Fix it on `main` and release the next patch. Delete the bad release and its tag only if no app has pinned it yet (check `swbctl.lock` in the app repo). If you turn on GitHub's immutable releases for this repo, the draft → upload → publish order already fits it: assets are only ever changed while the release is a draft.

## Before the repo goes public

- Run gitleaks over the whole repo: CI runs it on every push. Run a privacy grep for the tailnet name, the servers' IPs and home paths: `git grep -nE '\.ts\.net|([0-9]{1,3}\.){3}[0-9]{1,3}|/home/[a-z]|/root/'`. Findings are fixed, or the user decides.
- Move `SB_RELEASE_KEY` into a protected environment, and add `actions/attest-build-provenance` to the release job.
