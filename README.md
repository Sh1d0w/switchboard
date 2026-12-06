# Switchboard

Run a team of coding agents on your own machines. You steer from one chat; they plan, write code and open pull requests — on hardware you own, behind your own network.

<p align="center">
  <img src="docs/images/hero.webp" width="880" alt="A Switchboard chat: the coordinator ran seven commands, an agent reported back, a policy question was answered, and a card shows the pull request an agent opened">
</p>

Switchboard is a self-hosted platform for AI coding agents. A Go control plane (`switchboardd`) holds your projects, chats, keys and memory; every chat runs in its own Docker container on its own git branch; each project has a coordinator that plans and delegates to agents working in parallel. Any model: your own OpenAI-compatible server, or Anthropic, OpenAI and Google with an API key. No accounts and no cloud — the server listens on `127.0.0.1` and is reachable from your devices over a private mesh (Tailscale, Headscale, WireGuard and friends) or this computer only.

## The features

### Your machines, on your own mesh

![Settings, Machines tab: this machine, a GPU box, a laptop being removed once idle, and an offline NAS, each with capacity bars](docs/images/machines.webp)

Switchboard runs on computers you own, and your devices reach it only over your private mesh. Register the Linux machines chats may run on: labels place work where it fits — a GPU box for builds, the idle laptop for tests — and a machine leaves the pool only after its last chat finishes.

### A coordinator per project

![The plan panel: three todos, one awaiting review, one done](docs/images/plan.webp)

Each project's main chat is a lean coordinator: no checkout of its own, so it answers at once. It writes the work as a visible plan — what runs, what waits, what is done, each row linked to the chat that owns it — starts agents in their own containers and branches, and accepts their verified work into the project's base.

### Memory that stays

![The memory file MEMORY.md open in the side panel: the project's standing facts, as markdown agents read at the start of every chat](docs/images/memory.webp)

Project rules and facts live on the server as markdown with git history, shared by every chat, every agent and every model. Switch a chat's model mid-conversation, or move a project to another model entirely: the memory stays, and every agent reads it at the start of its turn.

### Any model. Your keys.

![Settings, Models tab: provider rows with model chips, per-model pricing, and the advisor and memory-search options](docs/images/models.webp)

Point agents at any provider you configure — your own OpenAI-compatible server on the mesh included — beside Anthropic, OpenAI and Google. Keys stay on the server: agents reach models only through Switchboard's gateway, which adds the key.

### A second opinion

![A chat with an advisor card: the question asked, the advice given, and the model consulted](docs/images/advisor.webp)

Agents consult an advisor model when they are stuck, or when you ask them to: the question, the advice and the model sit in the chat as a card of their own. Projects choose their advisor, or turn it off.

### Long answers become documents

![The artifact viewer open on a plan document, with its title bar, version controls and close button](docs/images/artifacts.webp)

Plans, reports and canvases open in a large artifact view beside the chat: versioned, searchable from a browser, and yours to read and edit while the work continues.

### Skills

![The skills panel: the built-in bootstrap skill and two project skills with their descriptions](docs/images/skills.webp)

Skills are written instructions every agent in a project can load when a task matches one: run one yourself by starting a message with `/name`, and agents save what they learn back as new skills — with your approval.

### Reports, in the open

![The coordinator's chat: two agent cards at work and the reports they sent back](docs/images/reports.webp)

Agents report back what they did — what they ran, what passed, what they committed — into the coordinator's chat, and you can open any agent's chat and talk to it directly. The hand-off is part of the transcript, not a black box.

### Also in the box

- **Pull requests you approve**: agents open drafts as they work; checks and reviews sit beside the chat, and merging stays your click.
- **Automations on a schedule**: a nightly dependency check or a weekday summary, each run in its own container with the project's memory and skills.
- **Attachments**: drop files into a chat and the agent reads them.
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