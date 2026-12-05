# Switchboard

A self-hosted agentic coding platform for your own machines. You chat with agents on any
model (local or hosted). Each project has a coordinator that plans and delegates: agent
agents do the work in parallel, each in its own Docker container on its own git branch, and
projects keep persistent memory, artifacts and todos that survive switching models.

**The documentation is [`docs/site/`](docs/site/index.md)**: concepts, how-tos and the
reference (REST API, events, `swbctl`, the client contract and the
[feature inventory](docs/site/reference/features.md)). It follows the code; where this README
is brief, the docs have the detail.

Build notes, decisions and known gaps: [`docs/STATUS.md`](docs/STATUS.md).
How to test the whole app by hand: [`docs/TESTING.md`](docs/TESTING.md).
Backups and bringing a lost server back: [`docs/disaster-recovery.md`](docs/disaster-recovery.md).
[`docs/plan.html`](docs/plan.html) and [`docs/architecture-fable-draft1.md`](docs/architecture-fable-draft1.md)
are the original planning documents, kept for history.

## What it does

- **A lean coordinator per project.** The main chat has no checkout: it plans, starts agents,
  integrates their results and reports. Agents branch from the project base `sb/main`, and
  the coordinator **accepts** an agent's reported work into it
  ([branches and the base](docs/site/concepts/branches-and-base.md)).
- **Skills**: written instructions every agent in a project can use; run one with `/name`
  ([skills](docs/site/concepts/skills.md)).
- **Artifacts**: versioned documents agents write, with a browser to search and clean them up
  ([artifacts](docs/site/concepts/artifacts.md)).
- **Done, archive and retention**: a finished chat frees its container and files, and old
  archived chats go on their own, never with unsaved work
  ([done, archive, retention](docs/site/concepts/done-archive-retention.md)).
- **Any model**: self-hosted OpenAI-compatible servers, Anthropic, OpenAI, Google, and
  [OpenRouter](docs/site/how-to/openrouter.md).
- **Schedules**, **push and PR grants**, **memory**, **machines** and **attachments**: see the docs.
- Coming on a separate branch: automations.

## Install

The desktop app is a client: on first launch it asks where the control plane runs (where
projects, chats, keys and memory live, and agents run) and connects to it.

**The app, on your computer** (Omarchy / Arch):

```sh
make install     # builds and installs the package: the app, and switchboardd for running here
```

**The control plane on a server:** in the app choose **On a server**, pick its network
(Tailscale, Headscale, another mesh such as WireGuard, NetBird, ZeroTier or Nebula, or an SSH
tunnel), enter its SSH address (`user@host`, or a name from your SSH config) and press **Set it
up**. Over SSH, with your own keys, it installs what's missing (git, Docker, Tailscale when
that's the network), installs Switchboard as a service, makes it reachable on that network only
(`tailscale serve`, or a listener on the mesh's interface) and connects.
It asks only for what it can't do itself: your sudo password if the server needs one, and,
if the server isn't on your tailnet or Headscale network yet, an approval in the browser tab it
opens. Machines for the pool are added the same way in Settings → Machines. Plain LAN and
internet-facing setups are not offered: whoever reaches the server controls it. See
[Networks](docs/site/how-to/networks.md).

By hand instead: `make server-bundle ARCH=amd64` (or arm64), copy
`dist/switchboard-server-linux-amd64.tar.gz` to the server, unpack it and run
`./setup-host.sh server` (or `server headscale https://…`, `server mesh wg0`, `server local`);
then in the app choose **On a server → I already have one running**
and enter its address. To run it on your own computer, choose **On this computer**.

There are no accounts or app tokens: the server listens on 127.0.0.1 and is reached from other
devices on your mesh only (through `tailscale serve`, or a listener bound to the mesh's
interface), and every app that reaches it can use and manage it, from any computer or a
phone. (Pool machines are the exception: each has its own token.) Agents can't reach it: their
containers have no network, and their proxy refuses local and mesh addresses.

The server needs to reach your models: give providers addresses it can reach (a model server
on another mesh machine, served on its mesh address, ideally with an API key).

## Run it (development)

Requirements: Go 1.26+, Docker (with buildx), and an OpenAI-compatible model endpoint.

```sh
make start      # build and start switchboardd in the background (127.0.0.1:7777)
make app        # run the desktop app
make stop       # stop the daemon (chat containers keep running and reconnect)
make help       # everything else: restart, status, logs, test, smoke, install, version
```

The first start builds the base image (about a minute). Then, from another terminal:

```sh
./bin/swbctl provider add rtx5090 http://localhost:8000/v1      # [--key KEY]
# or a vendor: provider add NAME --kind anthropic|openai|google|openrouter --key KEY
# (OpenRouter: then `provider enable <id> <model>...`, or connect it in the app's Settings)
./bin/swbctl models --test <model-id>                           # checks tool calling and vision
./bin/swbctl project create myproj --repo api=https://github.com/me/api.git --bootstrap-file bootstrap.sh
./bin/swbctl chats <project-id>                                 # the main chat (first) and its agents
./bin/swbctl send <main-chat-id> --wait "Add rate limiting to the API, with tests"
./bin/swbctl watch <project-id>                                 # live activity
```

Other computers (and later the phone) connect to the same server over your mesh: see
"Another desktop" in [`docs/TESTING.md`](docs/TESTING.md).

Run `./bin/swbctl help` for everything (secrets, network policy, memory, artifacts, inbox,
stopping, switching models).

### Updating

Everything carries one version, this commit's (`make version`, e.g. `0.1.0.r57.g1e276b0`): the
app, the server it carries, the control plane and machines. After `git pull`, `make install`
updates the app; the app then shows **Update the server to this version** in the sidebar when
the server is older (Settings → Server): it uploads its server, which checks it, swaps it in
and restarts, with chats running on. Machines follow the control plane on their own. A server
on this computer (installed with the app) only needs a restart, which the app offers too.

### Desktop app (Omarchy)

```sh
clients/desktop/bin/build && clients/desktop/build/switchboard   # try it
make install                                                     # install into the app launcher
```

It connects to `http://127.0.0.1:7777` unless you chose a server (Settings → Server → Change server).
Press F1 for keyboard shortcuts.

### Verify everything

```sh
scripts/smoke.sh [http://localhost:8000/v1]
```

Runs the checklist end to end against a real model with an isolated daemon (own port and
data dir): provider and model test, bootstrap image build and reuse, a chat doing real work,
project memory across chats, an orchestrator with parallel agents, artifact conflict
protection, the network policy, stop-tree, and real pushes (with permission and with
approval) to a local repository standing in for GitHub/GitLab. `go test ./...` and
`clients/desktop/bin/test` run the unit tests. `SMOKE_MACHINE=1 scripts/smoke.sh` runs the same
checks with every chat on a second machine (a machine agent with its own data on this computer).

### More machines

Other Linux computers with Docker on the server's network can run chats too: Settings → Machines →
Add machine (or `swbctl machine add <name> [--label gpu]`) gives a command to run there and a
token. Projects can ask for labels (`swbctl project set <id> --machine-label gpu`); new chats go
to the least busy machine that fits. Turn a machine's **Runs chats** off, or remove it, when you need it back.

### Recipes

- [Unity](docs/recipes/unity.md): the editor in the project image, the license as start
  secrets, activation in the start hook.

## How it fits together

```
desktop app / swbctl ──REST + SSE──▶ switchboardd (127.0.0.1:7777)
                                      ├─ SQLite: projects, chats, events, mailbox, artifacts
                                      ├─ projects/<id>/memory (markdown + git history)
                                      └─ per chat: 3 unix sockets ──▶ container (--network none)
                                           gw.sock      LLM gateway (adds the API key)
                                           ctl.sock     runner control (work, events, tools)
                                           egress.sock  proxy enforcing the network policy
container: sb-runner (TypeScript) ⇄ OpenCode over ACP; Switchboard tools via MCP
```

- `cmd/switchboardd`, `internal/core`, `internal/store`, `internal/api` — the Go control plane.
- `runner/` — runs inside every chat container (no npm dependencies).
- `images/base/` — the base image; each project adds its own bootstrap layer.
- `internal/core/prompts/` — the role prompts every agent gets.
- `clients/desktop/` — the Qt Quick desktop app.
