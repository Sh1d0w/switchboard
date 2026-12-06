<div align="center">

<img src="docs/images/logo.svg" width="72" alt="Switchboard">

# Switchboard

**A team of coding agents, on machines you own.**<br>
You talk to one coordinator. It plans the work, runs agents in parallel, and hands you pull requests to review.

[![Self-hosted](https://img.shields.io/badge/self--hosted-your_machines-7aa2f7?style=flat-square)](docs/site/getting-started/what-is-switchboard.md)
[![Any model](https://img.shields.io/badge/models-any_provider-bb9af7?style=flat-square)](docs/site/concepts/memory.md)
[![Go](https://img.shields.io/badge/Go-1.26-00ADD8?style=flat-square&logo=go&logoColor=white)](go.mod)
[![Qt 6](https://img.shields.io/badge/desktop-Qt_6-41CD52?style=flat-square&logo=qt&logoColor=white)](clients/desktop)
[![Android](https://img.shields.io/badge/Android-app-3DDC84?style=flat-square&logo=android&logoColor=white)](https://github.com/Sh1d0w/switchboard-android)
[![Sponsor](https://img.shields.io/github/sponsors/Sh1d0w?style=flat-square&logo=githubsponsors&logoColor=white&label=sponsor&color=ea4aaa)](https://github.com/sponsors/Sh1d0w)

[Install](#install) · [Features](#what-you-get) · [How it works](#how-it-works) · [Docs](docs/site/index.md) · [Android app](https://github.com/Sh1d0w/switchboard-android)

<br>

<img src="docs/images/hero.webp" width="100%" alt="The Switchboard desktop app with a coordinator chat: the user asks to fix slow checkout and a Safari bug; three agents start, two report back with draft pull requests. In front, the Android app's Dashboard shows three agents working and one waiting on the user.">

</div>

<br>

> *"Checkout feels slow on mobile, and the coupon field throws on Safari. Fix both, add regression tests, and open PRs for me to review."*
>
> The coordinator splits it three ways and starts three agents, each in its own container, on its own branch, on whichever machine has room. Minutes later: **two draft PRs** (p95 1.8 s → 240 ms, Safari fixed), a reviewer on a different model checking one of them, and **one question waiting for you** on your phone.

## Why Switchboard

<table>
<tr>
<td width="50%" valign="top">

### 🖥️ Your hardware, your network
The server runs on a box you own and listens on `127.0.0.1`. Your laptop and phone reach it over your private mesh: Tailscale, Headscale, WireGuard, NetBird, ZeroTier or Nebula. No accounts, no cloud, no telemetry.

</td>
<td width="50%" valign="top">

### 🧑‍🤝‍🧑 A team, not a chatbot
Each project has a coordinator that plans and delegates. Agents work in parallel, each in its own Docker container and git branch. You see every card, step and report as it happens.

</td>
</tr>
<tr>
<td valign="top">

### 🔌 Any model, keys stay home
Bring your own OpenAI-compatible server (vLLM, llama.cpp, …), or Anthropic, OpenAI, Google and OpenRouter. Mix them: a small local model coordinates, a frontier model codes, a third reviews. Agents never see an API key.

</td>
<td valign="top">

### ✅ Nothing merges without you
Agents open **draft** pull requests and mark them ready only once verified. Checks, conflicts and reviews are tracked live. Pushing and merging stay your call, granted per message.

</td>
</tr>
</table>

## What you get

<table>
<tr>
<td width="55%"><img src="docs/images/chat.webp" alt="A coordinator chat with three agent cards, two reported back, and two draft pull request cards"></td>
<td valign="middle">

### A coordinator that delegates
Say what you want in plain words. The coordinator searches the project's memory, writes a plan you can follow, starts the agents, and relays their reports. Open any agent's chat to talk to it directly; ask with `@model` to start one on a specific model.

</td>
</tr>
<tr>
<td valign="middle">

### One Dashboard over everything
Who's working, who needs you, what's queued, what finished today. Task progress, machines with live CPU and memory, automations, pull requests with their checks, and today's tokens and cost. Across every project, or one.

</td>
<td width="55%"><img src="docs/images/dashboard.webp" alt="The Dashboard: status tiles, agents on it now, needs you, tasks in flight, machines, automations, pull requests and today's usage"></td>
</tr>
</table>

### 📱 The whole team in your pocket

<img src="docs/images/android.webp" width="100%" alt="Three Android screens: the project drawer with agents and their states, a coordinator chat with agent cards, and draft pull request cards with the coordinator's summary">

The [Android app](https://github.com/Sh1d0w/switchboard-android) has the same chats, Dashboard, inbox, memory, reviews and settings as the desktop. It adds push notifications when an agent needs you, and dictation in the composer.

<table>
<tr>
<td width="50%" valign="top">
<img src="docs/images/machines.webp" alt="Settings, Machines: this machine, a GPU box, a laptop being removed once idle, and an offline NAS, each with capacity bars">

#### Your machines, one pool
Add any Linux box with Docker. Chats go to the machine with the most room, near their repositories and image. Labels steer GPU work to the GPU box, and a machine you drain leaves only after its last chat ends.

</td>
<td width="50%" valign="top">
<img src="docs/images/models.webp" alt="Settings, Models: providers with their models, capability tags, context and prices, the advisor and memory search">

#### Every model you have
Each model is tested for tool calling and vision, priced per million tokens, and given a reasoning effort. Rate-limited? Switchboard falls back to another model. OpenRouter's service tiers are supported too.

</td>
</tr>
<tr>
<td valign="top">
<img src="docs/images/review.webp" alt="The Changes panel: a diff with an inline review comment being written, and a resolved thread">

#### Review like on GitHub
Every chat's branch has a Changes view with the diff. Comment on lines and send a review, and the agent answers each comment in place.

</td>
<td valign="top">
<img src="docs/images/advisor.webp" alt="An advisor card in a chat: the question the agent asked and the advice it got">

#### A second opinion when it's stuck
Agents consult a stronger **advisor** model when they're stuck, before a risky change, or when you ask. The question and the advice show up in the chat as a card.

</td>
</tr>
<tr>
<td valign="top">
<img src="docs/images/artifacts.webp" alt="A plan document open in the large artifact viewer">

#### Long answers become documents
Plans, reports and research become versioned **artifacts** (markdown or sandboxed HTML). You can open them large, edit them, and search them later.

</td>
<td valign="top">
<img src="docs/images/skills.webp" alt="The skills list: bootstrap, code-review and design-canvas">

#### Skills the whole team shares
Write a procedure once (`/code-review`, `/release`) and every agent can load it. Agents propose new skills from what they learn, and you approve them.

</td>
</tr>
</table>

### And the rest

<table>
<tr>
<td width="33%" valign="top">

**🧠 Project memory**<br>
Your rules in `RULES.md` reach every agent. Facts and a work log are recalled when your message is about them. Plain markdown with git history; search by keywords or meaning.

</td>
<td width="33%" valign="top">

**⏰ Automations**<br>
"Every weekday at 9, triage new issues." Cron schedules you approve; each run gets its own container, the project's memory and its skills.

</td>
<td width="33%" valign="top">

**🧰 Connected tools**<br>
Jira, Linear, Sentry and any MCP server, with OAuth sign-in. On for every project or for one; sign-ins stay on the server.

</td>
</tr>
<tr>
<td valign="top">

**🔎 Web search**<br>
A built-in SearXNG, or your own, within each project's network policy.

</td>
<td valign="top">

**🛡️ Sandboxed by default**<br>
Containers have no network of their own: model calls, tools and the web go through the server, which adds keys and applies the project's policy.

</td>
<td valign="top">

**📥 Needs you**<br>
Questions, push approvals and skill proposals land in one inbox, on the desktop and as phone notifications.

</td>
</tr>
<tr>
<td valign="top">

**🧹 Cleans up after itself**<br>
Finished chats free their containers and disk. Unsaved work is kept and flagged, never thrown away silently.

</td>
<td valign="top">

**💾 Backups and export**<br>
Encrypted backups to any S3 store, with restore. Export any chat as JSON Lines, with secrets masked.

</td>
<td valign="top">

**⌨️ Keyboard first**<br>
Ctrl+K for models, Ctrl+Shift+H for the Dashboard, `/` for skills, `/compact` and `/clear`; F1 lists the rest. Follows your Omarchy theme live.

</td>
</tr>
</table>

## Install

Switchboard has two parts: the **desktop app** on your computer, and the **server** (`switchboardd`) wherever your projects should live. The app can set the server up for you.

**You need:** Arch Linux or [Omarchy](https://omarchy.org) for the app · a Linux box with systemd for the server (x86-64 or arm64; the setup installs Docker and the rest) · a model: your own OpenAI-compatible endpoint, or an Anthropic, OpenAI, Google or OpenRouter key.

### 1. Install the app

```sh
git clone https://github.com/Sh1d0w/switchboard && cd switchboard
make install     # builds and installs the package: the app, the server and the swbctl CLI
```

Switchboard is now in your app launcher. On first launch it asks **where it should run**: pick one of the two below.

### 2a. On this computer (local)

The quickest way to try it. Your projects live on this machine; only this machine can use it.

1. Install Docker if you don't have it: `sudo pacman -S docker && sudo systemctl enable --now docker`, and add yourself to the `docker` group.
2. In the app choose **On this computer → Start it here**. It runs `switchboardd` as a systemd user service on `127.0.0.1:7777`, starting with every login.
3. Add a model, create a project from your repositories, and send your first message.

Want your phone in later? Put the same machine on a mesh (below) and tell the server its address:

```sh
tailscale serve --bg 7777
systemctl --user edit switchboardd    # add: -public-url https://<this-machine>.<tailnet>.ts.net
```

### 2b. On a server, over your mesh (recommended)

An always-on box, so agents keep working while your laptop sleeps, reachable from all your devices and from nothing else. The server has no accounts or passwords: **being on your private mesh is what lets you in**, so it's never exposed to your LAN or the internet.

1. In the app choose **On a server**, pick the **network**, and enter the server's SSH address (`user@host` or a name from your SSH config):

   | Network | What you enter | You connect to |
   |---|---|---|
   | **Tailscale** (default) | nothing more | `https://<server>.<tailnet>.ts.net` |
   | **Headscale** | your Headscale server's `https://` address | `https://<server>.<your domain>` |
   | **Other mesh**: WireGuard, NetBird, ZeroTier, Nebula | the mesh interface on the server (`wg0`, `wt0`, `zt…`, `nebula1`) | `http://<mesh address>:7777` |
   | **SSH tunnel** | nothing more | `http://127.0.0.1:7778` through `ssh -L` |

2. Press **Set it up**. Over SSH, with your own keys, the app installs what's missing (Docker, Tailscale), installs `switchboardd` as a systemd user service, and makes it reachable on that network only. It asks for your sudo password if it needs one (not kept), and opens the browser if the server must join your tailnet.
3. When it says **All set**, the app connects. Add a model and a project, and you're running.

<details>
<summary><b>Set up the server by hand</b></summary>

<br>

```sh
make server-bundle ARCH=amd64          # or ARCH=arm64
scp dist/switchboard-server-linux-amd64.tar.gz box:
ssh box 'tar xzf switchboard-server-linux-amd64.tar.gz && cd linux-amd64 && ./setup-host.sh server'
#   ./setup-host.sh server headscale https://headscale.example.com
#   ./setup-host.sh server mesh wg0
#   ./setup-host.sh server local                      (SSH tunnel only)
```

Then in the app: **On a server → I already have one running**, and enter its address. The setup refuses a Tailscale Funnel (that would make the server public) and any interface that isn't a private mesh. Details: [Install](docs/site/getting-started/install.md) · [Choose the server's network](docs/site/how-to/networks.md).

</details>

### 3. Add your phone and more machines

- **Phone:** install the [Android app](https://github.com/Sh1d0w/switchboard-android), turn on your mesh's VPN app (Tailscale, WireGuard, …), and enter the server's address from the table above.
- **More machines:** in **Settings → Machines → Add a machine**, give a Linux box with Docker on your mesh. The app sets it up over SSH. Chats then spread to whichever machine has room.

Check the server from anywhere on the mesh with `curl https://<server>.<tailnet>.ts.net/api/v1/health`.

<details>
<summary><b>Run from a checkout, with the CLI</b> (development)</summary>

<br>

Requirements: Go 1.26+, Docker with buildx, and a model endpoint.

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

`make help` lists everything else. `scripts/smoke.sh [endpoint]` checks a whole install end to end against a real model. To reach a development server from other devices: `tailscale serve --bg 7777`, then `make restart PUBLIC_URL=https://<machine>.<tailnet>.ts.net`.

</details>

## How it works

```mermaid
flowchart LR
    subgraph you["Your devices"]
        D["Desktop app"]
        A["Android app"]
        C["swbctl"]
    end
    subgraph server["switchboardd · your server"]
        API["REST + live events"]
        GW["Model gateway<br/>(adds the keys)"]
        EG["Egress proxy<br/>(network policy)"]
        DB[("SQLite<br/>projects, chats,<br/>memory, artifacts")]
    end
    subgraph pool["Machines"]
        K1["Chat container<br/>coordinator"]
        K2["Chat container<br/>agent · branch A"]
        K3["Chat container<br/>agent · branch B"]
    end
    M["Models<br/>local or hosted"]
    you -- "private mesh" --> API
    API --- DB
    K1 & K2 & K3 -- "unix sockets only" --> GW & EG
    GW --> M
```

- **`switchboardd`** (Go) holds projects, chats, memory, keys and the image registry. It's the only thing your devices talk to.
- **Every chat is a container** started with `--network none`, on its own git branch, running [OpenCode](https://opencode.ai) under Switchboard's runner. It reaches the model, the web and its tools only through the server's sockets.
- **Machines** pull the project's image from the server and run chats. The server decides where each chat runs and keeps it there.
- **Clients** use one REST + SSE API: the Qt 6 desktop app, the [Android app](https://github.com/Sh1d0w/switchboard-android) and `swbctl`.

<details>
<summary><b>Repository layout</b></summary>

<br>

| Path | What's there |
|---|---|
| `cmd/switchboardd`, `internal/core`, `internal/store`, `internal/api` | the Go control plane |
| `internal/core/prompts/` | the instructions every coordinator and agent gets |
| `runner/` | what runs inside every chat container (no npm dependencies) |
| `images/base/` | the base image; each project adds its own bootstrap layer |
| `clients/desktop/` | the Qt Quick desktop app |
| `docs/site/` | the documentation: concepts, how-tos, API and the [feature inventory](docs/site/reference/features.md) |

</details>

## Documentation

| | |
|---|---|
| **Start here** | [What is Switchboard?](docs/site/getting-started/what-is-switchboard.md) · [Install](docs/site/getting-started/install.md) · [First project](docs/site/getting-started/first-project.md) · [First chat](docs/site/getting-started/first-chat.md) |
| **Concepts** | [Projects and agents](docs/site/concepts/projects-and-agents.md) · [Memory](docs/site/concepts/memory.md) · [Dashboard](docs/site/concepts/dashboard.md) · [Done, archive and retention](docs/site/concepts/done-archive-retention.md) |
| **Reference** | [Feature inventory](docs/site/reference/features.md) · [Agent tools](docs/site/reference/agent-tools.md) · [Client contract](docs/site/reference/client-contract.md) |
| **Operations** | [Networks](docs/site/how-to/networks.md) · [Backups and recovery](docs/disaster-recovery.md) · [Testing by hand](docs/TESTING.md) · [Build notes and known gaps](docs/STATUS.md) |

<div align="center">

<br>

**If Switchboard saves you a few hours, a ⭐ helps others find it,<br>and [sponsoring](https://github.com/Sponsors/Sh1d0w) keeps it going.**

</div>
