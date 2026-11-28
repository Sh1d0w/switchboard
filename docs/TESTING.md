# Testing Switchboard end to end

A walk through everything the app does, in the order you'd use it. Each step says what you
should see. Automated coverage: `go test ./...`, `clients/desktop/bin/test`, and
`scripts/smoke.sh` (25 checks against a real model, including real pushes).

## 0. Start

```sh
cd ~/Work/tries/2026-11-28-switchboard
go build -o bin/ ./cmd/... && ./bin/switchboardd        # leave running (Ctrl+C stops it)
clients/desktop/bin/build && clients/desktop/build/switchboard
```

Optional: `clients/desktop/bin/install` puts Switchboard in the app launcher (Super+Space).

## 1. Models (Settings → Models, or Ctrl+Shift+S)

1. Your RTX 5090 endpoint is already registered as `rtx5090`. To add another, enter a name,
   an OpenAI-compatible URL (e.g. `http://localhost:8000/v1`) and an optional key.
2. Press **Test** on a model. Expect `tools ✓`, `vision ✕` (your model ignores images; the
   test uses a known-answer image so it can't be fooled) and `reasoning`.

## 2. Git connections (Settings → Git connections)

**GitLab** (for QualiBooth):
1. Pick the GitLab card → gitlab.com (or Self-hosted + URL) → Continue.
2. **Open GitLab token page** — the name and scopes (`api`, `read_repository`,
   `write_repository`) are pre-filled. Create it and copy the token.
3. **I have a token** → paste → Connect. Expect “Connected · @you” and a repository count.

**GitHub**:
1. Pick the GitHub card → **Create app on GitHub**. Your browser opens GitHub; confirm the
   app name. It's private to your account (Contents and Pull requests read & write).
2. GitHub then asks where to install it: choose all or some repositories.
3. Come back to Switchboard: the steps tick over to “Ready” by themselves.

## 3. A project

1. **＋ New project** (or Ctrl+N). Name it.
2. **＋ Add repository** → pick from GitHub/GitLab (search works) or paste any URL.
   Add two repos to try a multi-repo project.
3. Optional **bootstrap script**, e.g. `apt-get update && apt-get install -y golang-go`.
   It builds once (watch the build log in project settings); later chats reuse the image.
4. Optional variables, secrets (scope `chat`, `start` or `build`), network policy
   (Full internet / Allowlist with presets like npm, PyPI, GitHub / No network).
5. **Create project**. The project's chat opens automatically.

For QualiBooth: open its settings (Ctrl+,), remove the old SSH “Portal” entry and add Portal
from the GitLab list.

## 4. Chat with the project's agent

1. Click a suggestion or type a task, e.g. *“Explain how this codebase is organised.”*
2. Watch: the status pill says what it's doing, three dots show the current step, tool calls
   appear as one-liners (click to expand), thinking is collapsed, todos tick off at the top.
3. Ask it to *“remember that we always use table-driven tests”*. A “Saved to memory” line
   appears; a new project chat later knows it.
4. Ask for a plan: *“Plan adding rate limiting as a plan artifact.”* A plan card appears;
   **Open** shows it in the side panel. Edit it (✎, Ctrl+S); step through versions (‹ ›).

## 5. Helpers in parallel

Ask: *“Use two helpers in parallel: one adds X, one adds Y, each with tests. Wait for both,
merge their branches, run the tests.”*

- Helpers appear under the project in the sidebar with live status; click one to open its
  chat (breadcrumb back at the top). Each has its own container and branch.
- Their reports arrive in the main chat; the agent merges and reports back.
- **Stop** (■ in the header, or Ctrl+Shift+.) halts the agent and all helpers.

## 6. Push and pull requests

1. Type *“Push your branch and open a PR.”* The composer offers **Allow: push / open PR/MR**
   chips — click them to give that permission with this message (words alone never grant).
2. Expect a “Pushed sb/… to …” card and an “Opened pull request #N” card with links.
3. Without the chips, ask again: an **approval card** appears in the chat (and the inbox,
   Ctrl+I) showing the exact commit; **Approve** publishes exactly that commit.
4. Anything but the chat's own branch always asks first.

## 7. Model switching

Click the model chip (or Ctrl+K), pick another model. A “Switched model” line appears; the
next answer continues with the conversation's context.

## 8. Attachments

Ask the agent to create an image or video in the repo and attach it with its attach tool.
Images show inline (click for full size); videos play in place.

## 9. Things that should never happen

- Agents can't see your Git tokens or API keys (`docker exec` into a chat container and
  look: there are none; `/sb/upstream` is read-only).
- Containers can't reach your LAN or tailnet (`curl http://192.168.1.1` from a chat → refused).
- Agent markdown can't make the app load remote images or open non-web links.

## CLI equivalents

`./bin/sbctl help` — everything above from the terminal: `provider add`, `models --test`,
`project create --repo name=url --bootstrap-file f`, `chat new <project> --orchestrator --wait
"task"`, `send <chat> --allow push,pr "push it"`, `inbox`, `approve`/`deny`, `chats`, `watch`.
