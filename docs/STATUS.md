# Switchboard — build status

Living log of what is built, what was decided, and what is stubbed. Plan: `docs/plan.html`
(published copy: https://claude.ai/artifact/68c9m4AH24j6VmuXKePqub). Fable's original draft:
`docs/architecture-fable-draft1.md`.

## Where we are

**Checkpoint A (backend, local mode) is built and verified** with `scripts/smoke.sh` against the
local endpoint (`http://localhost:8000/v1`, model `inkling-2-mini`). The desktop app (checkpoint B)
is built and connects to the same daemon.

## Spike results (phase 0, 2026-11-28)

| Test | Result |
|---|---|
| Endpoint `/v1/models` | `inkling-2-mini`, 1M ctx, reasoning model (`reasoning_content`), ~0.2 s/call |
| Tool calls | correct tool + args every time (5/5 raw, 3/3 in the capability test) |
| Vision | **No.** Endpoint drops images silently; model hallucinates a description |
| Container → host TCP `:8000` | **Blocked** by the host firewall. Hence unix sockets |
| `opencode run` / `opencode acp` in a container | Works; fixes a failing Go test end to end |
| ACP wire format (OpenCode 1.19.6) | `agent_thought_chunk`, `agent_message_chunk` (with `messageId`), `tool_call` / `tool_call_update` (`rawInput`, `rawOutput`, status), todos via the `todowrite` tool's `rawInput.todos`; MCP tools appear as `switchboard_<name>`; `session/prompt` returns `stopReason` + usage |
| `--network none` | OpenCode works fully offline against the socket gateway |
| Global `~/.config/opencode/AGENTS.md` | Read by OpenCode → memory/role preamble injection works |
| OpenCode hosted models | Listed by default (privacy) → disabled with `"disabled_providers": ["opencode"]` |
| MCP `spawn_agent` | Model uses it correctly; without a wait tool it polls with `sleep` → `wait_for_messages` |

## Decisions taken during the build

- **Event stream is SSE, not WebSocket.** `qt6-websockets` isn't installed; Qt reads SSE with
  `QNetworkAccessManager`. Commands are REST.
- **Containers have no network** (`--network none`). Their only ways out are three unix sockets in a
  per-chat directory (`$XDG_RUNTIME_DIR/switchboard/t/<chat>/`): the LLM gateway, the runner control
  API, and an egress proxy enforcing the project's policy (open / restricted allowlist with
  wildcards and `@presets` / none). Private, LAN, loopback and tailnet (CGNAT) destinations are
  always refused, and DNS answers are checked before dialling. No root or Docker networks needed.
- **The host never runs git inside agent-writable repos** (Fable review, critical): workspace
  cloning, branch checkout and publishing run in the runner inside the container. The host only
  creates mirrors (before any agent can touch them). Agent config files are written to a host-only
  `cfg/` directory and bind-mounted read-only.
- **Containers run as the host user's uid:gid**, cap-drop ALL, no-new-privileges, pid/memory/CPU
  limits, `--init`.
- **Mailbox delivery is confirmed**: messages handed to a runner stay "in flight" until the runner
  starts a turn with them; a crash or restart requeues them.
- **Multiple repositories per project**, each cloned to `/work/<name>`, one branch `sb/<chat>` each.
  Switchboard publishes a chat's committed branch to the project mirror after every turn; helpers
  start from their parent's published branch.
- **npm**: the user's `~/.npmrc` has `min-release-age="7d"`, which this npm rejects. Not edited;
  only versions ≥7 days old are pinned (`opencode-ai@1.19.6`, `modernc.org/sqlite v1.62.0`).
- **Runner has zero npm dependencies**: hand-written ACP client and MCP server, TypeScript run by
  Node 24's type stripping. The runner is mounted read-only (not baked), so it updates without
  rebuilding images.
- **Base image tag = hash of its Dockerfile**; project image tag = hash of base id + bootstrap +
  build-secret names. Variables and secrets are injected at container start, never baked.

## Verified live (beyond the smoke test)

Resuming a chat after its container was removed (session restored), switching a chat's model
(handoff brief used, context kept), image and video attachments in the desktop app, and the
desktop network guard (agent markdown with a remote image is shown as a link, nothing fetched).

Implemented but not yet exercised end to end: recovery after an agent crash mid-run, mail
redelivery after a runner dies, and the desktop's artifact-conflict notice. The Fable review fixes
were not re-reviewed.

## Known gaps vs. the plan (deliberate, for later phases)

- Remote machines: enrolment, install script, signed daemon auth (phase 4). Local mode only.
- Vault encryption at rest: provider keys and secrets are plain in SQLite (data dir is 0700).
- Upstream git: pushing branches / opening PRs on GitHub or GitLab, and fetching new upstream
  commits into mirrors (phase 3).
- Approvals: Auto mode only (everything allowed inside the container); no "ask" mode or grants yet.
- Commercial provider adapters (claude, codex), Android, HTML artifacts in a sandboxed web view,
  vector memory search, scheduled runs.
- No pruning of old project images or of the events table yet.
