# Agent instructions

This repository is the Switchboard desktop app (Qt 6, Qt Quick). The server and `swbctl` live in
[switchboard-core](https://github.com/Sh1d0w/switchboard-core), the Android app in
[switchboard-android](https://github.com/Sh1d0w/switchboard-android).

Sub-agents working in this repo follow these rules:

- **Set up a test environment first.** Be proactive: build/run the app, seed it with mock data (or real data where available) and actually exercise the changes before considering them done. `bin/build` builds the app, `bin/test` the tests; run the app against a scratch server (`swbctl serve` built from switchboard-core, with its own `-data` directory and a port of its own) with `SB_ADDR=http://127.0.0.1:<port> build/switchboard`, never against someone's live server.
- **Draft PR first, ready for review when verified.** Commit as you go. After your first commit, open a draft PR with `switchboard_open_pull_request` (`draft` true; unless the task explicitly says not to commit or push). When the work is verified, update the description and mark it ready for review with `switchboard_set_pull_request_state` (`state` "ready"). Never mark unverified work ready: leave it a draft and say why.
- **Verify before done.** Build, run and click through (screenshot visual changes) before marking the PR ready. `bin/test NAME` while editing, `bin/test --fast` before each push to a draft, and all of `bin/test` before "ready" is the floor. For visual changes attach screenshots or a video (`switchboard_attach`, and `upload_media` into the PR: images up to 10 MB, mp4/mov/webm videos re-encoded to fit 10 MB (and to H.264 when browsers can't play them), a video's URL pasted bare on a line of its own; a `gh` upload doesn't count as proof).
- **Write it for the reviewer.** PR description: `## Summary`, `## Changes`, `## Testing` (one line per check you ran, with its result: ✅ passed, ❌ failed, ⚠️ not run and why), `## Screenshots` for visual changes, `## Notes` only when needed. Paste the PR link and the Testing list in the chat.
- **Real icons only.** Lucide SVGs through `Icon.qml` (`src/icons`), never text glyphs or emoji in the app.
- **Say "agents".** The user-facing word is "agent(s)", everywhere in the app's text.
- **The docs are in switchboard-core.** The user guide, the client contract (`docs/site/reference/client-contract.md`), the feature inventory with its Desktop and Android columns (`features.md`) and the access-decisions register live there. A change users can see needs its docs PR in core, and the Android side of it (or its parity line in `features.md`). Cite core's files in comments as `switchboard-core: <path>`.

## Versions, the API range and the pinned swbctl

The contract is switchboard-core's `docs/site/reference/versions.md`; its machine-readable half is `compat.json`, vendored here in `tests/fixtures/`.

- **The app pairs with a server by API level, never by version.** It speaks `Backend::clientApi` and works with servers from `Backend::clientApiMin` (src/backend.h), sends `Switchboard-Client-Api: <clientApi>` on every request, and compares that range with the server's `api_min`..`api` from `/whoami` (`Backend::compareApi`). Raise `clientApi` only together with the server level it uses (core's `compat.json`), and `clientApiMin` only when the app drops older servers on purpose. `apiLevelsCompare` checks the app against the vendored `compat.json`.
- **The app drives one exact swbctl release, pinned in `swbctl.lock`** (version, repository, each CPU's SHA-256 and size; compiled in). It runs only a file with that hash, never a `swbctl` from `PATH`. It orders versions for one thing only, the **Update server** offer: the server's version against the pin (SemVer order), never a downgrade, never a `dev` build.
- **`swbctl.lock` and `tests/fixtures/` change only through `bin/bump-swbctl <version>`**, which downloads the release, verifies it with swbctl's own signature check and rewrites both in one step. One reviewed commit per bump; never edit either by hand. The test "lock version = fixtures version" catches a half bump.
- **The app's build version** is SemVer from this repository's tags, by `scripts/version.sh`: `1.0.0` on a clean checkout of the tag `v1.0.0`, otherwise `1.0.1-dev.<commits since the tag>+g<7-char sha>[.dirty]`. It fails without the full git history or a `vX.Y.Z` tag (`SB_VERSION`, which must be SemVer, overrides it): don't add silent fallbacks. Releasing: docs/RELEASING.md.
- **Never commit built binaries** (`build/`, packages, a downloaded `swbctl`).
