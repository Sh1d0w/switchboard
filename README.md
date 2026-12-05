# Switchboard

Run a team of coding agents on your own machines. You steer from one chat; they plan, write code and open pull requests — on hardware you own, behind your own network.

<p align="center">
  <img src="docs/images/hero.webp" width="880" alt="A Switchboard chat: the coordinator ran seven commands, an agent reported back, a policy question was answered, and a card shows the pull request an agent opened">
</p>

Switchboard is a self-hosted platform for AI coding agents. A Go control plane (`switchboardd`) holds your projects, chats, keys and memory; every chat runs in its own Docker container on its own git branch; each project has a coordinator that plans and delegates to agents working in parallel. Any model: your own OpenAI-compatible server, or Anthropic, OpenAI and Google with an API key. No accounts and no cloud — the server listens on `127.0.0.1` and is reachable from your devices over a private mesh (Tailscale, Headscale, WireGuard and friends) or this computer only.

## The features

### You approve what leaves

![The pull requests panel beside a chat: merged, draft and conflicted pull requests grouped by task, with checks and review counts](docs/images/pull-requests.webp)

Agents open draft pull requests as they work. Checks, reviews and conflicts sit next to the chat that made them, and a push or a pull request happens only when your own message allowed it, or you approve the exact commit. Merging stays your click.

### The plan stays on the table

![The plan panel: three todos, one awaiting review, one done](docs/images/plan.webp)

Every chat keeps a visible todo list — what runs, what waits, what is done — and each row links to the chat that owns it.

### Long answers become documents

![The artifact viewer open on a plan document, with its title bar, version controls and close button](docs/images/artifacts.webp)

Plans, reports and canvases open in a large artifact view beside the chat: versioned, searchable from a browser, and yours to read and edit while the work continues.

### Your computers do the work

![Settings, Machines tab: this machine, a GPU box, a laptop being removed once idle, and an offline NAS, each with capacity bars](docs/images/machines.webp)

Register the Linux machines chats may run on. Labels place work where it fits — a GPU box for builds, the idle laptop for tests — and a machine leaves the pool only after its last chat finishes.

### Any model. Your keys.

![Settings, Models tab: provider rows with model chips, per-model pricing, and the advisor and memory-search options](docs/images/models.webp)

Point agents at any provider you configure, local servers included. Keys stay on the server: agents reach models only through Switchboard's gateway, and a chat's model can change mid-conversation.

### Agents on a schedule

![The Automations browser: a list of scheduled runs with their next times and last results, beside the editor for one of them](docs/images/automations.webp)

Automations start a project's agent on a schedule — a nightly dependency check, a weekday summary — and each run gets its own container, with the project's memory and skills.

### Also in the box

- **Memory that lasts**: project rules and facts live on the server as markdown with git history, shared by every chat and every model.
- **Skills**: written instructions every agent in a project can use; run one yourself with `/name`.
- **Attachments**: drop files into a chat and the agent reads them.
- **A second opinion**: an advisor model agents consult when they are stuck, or when you ask.
- **Web search and connected tools** (Jira, Linear, …), each behind a per-project approval.
- **More clients**: an Android app and `swbctl` for the terminal, over the same REST API.
- **Export**: every chat as JSON Lines, secrets masked on the way out.

## Quick start

**The app** (Arch / Omarchy):

```sh
make install     # builds and installs the package: the app, plus the server and swbctl
```

On first launch the app asks where the control plane should run: **on a server** — over SSH it installs what's missing and wires it to your mesh — or **on this computer**. The full guide, including the manual route: [install the server and app](docs/site/getting-started/install.md).

**From a checkout** (development). Requirements: Go 1.26+, Docker with buildx, and a model endpoint (your own OpenAI-compatible server, or an API key):

```sh
make start      # build and start switchboardd in the background (127.0.0.1:7777)
make app        # run the desktop app
make stop       # stop the daemon (chat containers keep running and reconnect)
```

Then give it a model, a project and a task:

```sh
./bin/swbctl provider add myserver http://localhost:8000/v1      # or: --kind anthropic|openai|google|openrouter --key KEY
./bin/swbctl models --test <model-id>                            # checks tool calling and vision
./bin/swbctl project create myproj --repo api=https://github.com/me/api.git
./bin/swbctl send <main-chat-id> --wait "Add rate limiting to the API, with tests"
./bin/swbctl watch <project-id>                                  # live activity
```

`make help` lists everything else. To check a whole install end to end against a real model, run `scripts/smoke.sh [endpoint]`.

## How it fits together

```
desktop app / swbctl / Android ──REST + SSE──▶ switchboardd (127.0.0.1:7777)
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
- `clients/desktop/` — the Qt Quick desktop app; the Android client lives in its own repository.

## Documentation

- The docs site: [docs/site](docs/site/index.md) — concepts, how-to guides and the reference (REST API, events, `swbctl`, the client contract and the [feature inventory](docs/site/reference/features.md)).
- Start here: [What is Switchboard?](docs/site/getting-started/what-is-switchboard.md) · [Install](docs/site/getting-started/install.md) · [Your first project](docs/site/getting-started/first-project.md) · [Your first chat](docs/site/getting-started/first-chat.md)
- [Testing the app by hand](docs/TESTING.md) · [Build notes, decisions and known gaps](docs/STATUS.md) · [Backups and disaster recovery](docs/disaster-recovery.md)