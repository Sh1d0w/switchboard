<div align="center">

<img src="pkgbuild/switchboard.svg" width="72" alt="Switchboard">

# Switchboard for the desktop

**Frontier work, at a local price.**

Run a team of AI agents on your own machines and your own models — the local ones you run
yourself, or the hosted ones you already pay for. You approve what merges. Nothing leaves
your mesh.

[Install](#install) · [First run](#first-run) · [Features](#features) · [Build from source](#build-from-source) · [Tests](#tests) · [Website](https://switchboard.beyond-reality.studio)

**If Switchboard saves you a few hours, a star helps others find it, and [sponsoring](https://github.com/sponsors/Sh1d0w) keeps it going. 🫶**

</div>

<img src="docs/images/chat.webp" width="100%" alt="A Storefront project's chat: the coordinator started three agents in parallel, one reported and opened a pull request, one needs a decision and one is working; beside it the project's work, with an approval and a question to answer, a pull request ready to merge and what is being worked on.">

You tell a project's **coordinator** what you want. It plans the work and hands it to
**agents**, each in its own container on its own branch, on whichever model suits the job:
Claude, a model on your own GPU, anything with an OpenAI-compatible API. They run in parallel,
open draft pull requests, and ask you when they need a decision. Nothing merges without you.

This repository is the desktop app. The server that holds your projects and runs the agents is
[switchboard-core](https://github.com/Sh1d0w/switchboard-core), and the app sets it up for you
the first time you open it. The Android app is
[on Google Play](https://play.google.com/store/apps/details?id=com.beyondrealitystudio.switchboard),
with the same Dashboard, projects and chats, and a notification when an agent needs you.

<h2 id="features" align="center">The features</h2>

## Set it up where you live

<img src="docs/images/machines-setup.webp" width="100%" alt="Settings, Machines: the server itself and a GPU box online, a NAS offline, and the add-a-machine form.">

Give the app a Linux computer you can SSH into and it installs the server there: Docker, git,
the network, checked by hash on both ends. No accounts and no cloud relay — your mesh is the
lock: Tailscale, Headscale or your own. Add more machines over SSH afterwards and work follows
the labels you set.

## See what needs you first

<img src="docs/images/dashboard.webp" width="100%" alt="The Dashboard: a card for each project. Storefront has an approval to review, a question with its answers as buttons and a pull request ready to merge; Billing API has an urgent alert and a failed automation; Mobile app has a request to merge and an agent at work; two projects are quiet. Today's cost is at the top, the feed beside the cards.">

The **Dashboard** (Ctrl+D) has a card for each project, with the work that needs you first: a
question you answer right there, an approval, then what is being worked on, then pull requests
ready to merge and new results, the latest first. A project with nothing going on is one line.
**Needs you**, at the top of the page, holds everything that waits, in full, on your phone too.

<img src="docs/images/needs-you.webp" width="100%" alt="Needs you: an approval to push a branch, with its exact commit, Deny and Approve; and an agent's question about tax rounding with two answers, one recommended.">

In the sidebar each project is one row, and its arrow opens its agents. A line above Settings shows
only while the server, its backups or a machine need a look.

## Open a project on its work

<img src="docs/images/work.webp" width="100%" alt="A project's Work tab: the list groups what needs you, what is ready to merge, new results and what is being worked on; the opened piece shows its pull requests with passing checks, the reviewer and tester that passed it, its screenshots, the agent's report and the latest activity.">

A project opens on two tabs. **Work** is what its agents did, a row for each piece; the one you
open shows beside the list, with its outcome, its pull requests and their checks,
who checked it, its proof (pictures, videos) and the agent's report. **Chat** is the coordinator's chat, with
the same work in a slim column beside it. **Review and merge** opens the pull request: nothing
merges from a card.

## One coordinator. Agents beside it.

<img src="docs/images/agents.webp" width="100%" alt="Three agents in the coordinator's chat: one reported, one needs a decision, one is two steps into five; under them the pull request the first one opened, and the coordinator's summary.">

Every project has a coordinator chat. You describe the job, it plans the workflow, and starts
agents in parallel, each in its own container on its own branch, on the model that fits. They
report back to it and to you; a reviewer agent on a different model can check a pull request
before you read it.

Type `@` and a model in an agent's chat and you get a **consult agent**: a second opinion that
works in the same container and workspace, reports back, and is then freed — its chat stays as
a read-only record.

<img src="docs/images/consult.webp" width="100%" alt="An agent's chat with three consult cards: one consult agent reported back and its fix was adopted, one is working with End and Open buttons, and one ended when its runner stopped calling in.">

## You approve what leaves

<img src="docs/images/advisor.webp" width="100%" alt="An agent that consulted the advisor while stuck on a Safari autofill bug: the question it asked, the advisor's answer, and the fix that followed.">

Agents open draft pull requests and nothing merges without your click. When an agent is stuck
it can ask the **advisor**, a stronger model of your choice, and carry on with a second opinion.
The advice arrives as a card in the chat, and its open state is kept per client, so a chat you
re-open shows what you left open. A project can also give its planning, testing and code review
models of their own (Project settings → Models).

## Point at the part you want changed

<img src="docs/images/canvas.webp" width="100%" alt="A design canvas in the app: directions side by side at real size with the comment tool on: one comment being written above a part, and another waiting to be sent.">

Plans, documents, pages and videos come back as artifacts in a locked-down sandbox. On a
canvas, click a region and say what's wrong, as many as you like: you read them through and
send them together, and the agent revises what you marked in one new version. Every version is
kept.

## Your models, at frontier level

<img src="docs/images/models.webp" width="100%" alt="Settings, Models: a Claude subscription, an Anthropic API key, and a self-hosted vLLM server on a GPU box, each with its models and capabilities.">

Run vLLM, llama.cpp or Ollama on your own GPU and work them like a frontier team, at your
electricity bill instead of a per-token one. Anthropic, OpenAI, Google and OpenRouter sit beside
your own server in the same list, and you can switch any chat's model as you go (Ctrl+P → Switch model). Keys
stay on your server; containers never see them.

## Your mesh, your machines

<img src="docs/images/machines.webp" width="100%" alt="Machines with their Tailscale versions, load and limits, in the app.">

This machine, a workstation, a GPU box, a mini PC: chats run where the labels fit and stay
there. Each machine reports its load, disk and the Tailscale it runs under. A machine that loses
its connection reads offline after 45 seconds, but for five minutes nothing is taken of its
chats: a flaky link doesn't lose running work, and a message to a chat whose home it is waits
the rest of the grace instead of failing. What a machine can't run (Docker, Android devices,
browsers) is in its Resources, in Settings → Machines, not on your Dashboard.

## Work on a schedule, news in one feed

<img src="docs/images/automations.webp" width="100%" alt="The Automations editor: schedules, instructions, project and model for each run.">

Automations run on their own model and schedule: "every night at 2, update the dependencies and
open a draft PR if the tests pass". What your agents and automations post (a digest, a checklist,
a reminder) lands in the feed beside the Dashboard's cards, which goes when it's empty; an urgent
alert is a row on its project's card.

## Agents that run apps and cut video

<img src="docs/images/video-browser.webp" width="100%" alt="Two captures: an agent's chat where its twelve-second autumn-drop cut arrives as a message with poster and length; and the tester's browser session, live on the checkout page with its clicks in the action log.">

Turn a project switch on and each chat gets its own browser or Android emulator beside it, with
full control from you: watch its screen live, and **take control** of its browser in the viewer
when you'd rather click yourself. The same goes for video: agents edit clips, cut motion videos
to music, and return recordings you can annotate frame by frame.

## Know what the model holds

<img src="docs/images/context.webp" width="623" alt="The context panel: 89,400 of 200,000 tokens, broken down by conversation, tool results, instructions and cache.">

The context gauge shows what the model actually holds, category by category, and how much came
from cache. Today's cost is at the top of the Dashboard; click it for the tokens and requests
behind it (Settings → Usage), so a local model's work shows up as what it costs you to run.

## What agents learn stays

<img src="docs/images/memory.webp" width="100%" alt="The memory dialog: RULES.md, MEMORY.md, notes, the work log and the archive of a project, with a Tidy memory button.">

Each project keeps its memory in plain markdown: rules every agent follows, and notes that
surface when a message is about them. Skills are written-down ways of working, built-in or your
project's own, loaded when a task matches or started with a slash command.

## Run honestly, kept private

<img src="docs/images/operator.webp" width="100%" alt="Operator answering a health check, then proposing a message to the Billing API project's coordinator as a card: the whole text, what it does, Deny and Approve.">

**Operator**, the server's own assistant (Ctrl+O), is one chat for every project. It reads the
server for you — why an agent is stuck, what the week cost, which models are slow — and proposes
changes, or a message to an agent, as cards that show exactly what you approve.
It can even fix the project's build: it proposes a new bootstrap script, and the image rebuilds
only once you approve it.

Each agent runs in its own container with no network of its own; a project's network policy
says what its chats may reach, and an agent that needs a host the allowlist refused asks you
with a card naming the host. Artifacts open in a sandbox, model keys never enter a container,
and backups are encrypted, restorable, and yours.

- **Connected tools.** MCP servers per project, with the approvals they need.
- **Web search.** Through your server, under your project's rules.
- **Archived chats.** Every project's on one page (Settings → Archived chats): find, open,
  restore or delete them, and choose how long they are kept.
- **Export.** Chats, usage and cost as JSON Lines in a zip, whenever you want them (Settings → Export) — and, from a server with the feature, a training-ready dataset (`training/train.jsonl`, `eval.jsonl`, `stats.json`) built from the same chats.
- **Looks like your desktop.** The app follows your Omarchy theme as it changes, F1 lists every
  shortcut, and every modal closes on Esc.

## Install

You need Arch Linux (or Omarchy) and, on the computer that runs the server, Docker.

**From a release** (x86_64). Each [release](https://github.com/Sh1d0w/switchboard/releases)
carries the Arch package `switchboard-agents` and a `SHA256SUMS` file. Download both (with a
browser, or with curl as below), check the package and install it. The package is built against
Arch's current Qt, so update the system first (`sudo pacman -Syu`). Then, in an empty folder (the
last command installs every such package it finds there), with the release you want in place of
`v1.7.0`:

```sh
curl -fLO https://github.com/Sh1d0w/switchboard/releases/download/v1.7.0/switchboard-agents-1.7.0-1-x86_64.pkg.tar.zst
curl -fLO https://github.com/Sh1d0w/switchboard/releases/download/v1.7.0/SHA256SUMS
sha256sum -c --ignore-missing SHA256SUMS && sudo pacman -U switchboard-agents-*.pkg.tar.zst
```

pacman also takes the package's link straight from the release page
(`sudo pacman -U https://github.com/Sh1d0w/switchboard/releases/download/v1.7.0/switchboard-agents-1.7.0-1-x86_64.pkg.tar.zst`;
no checksum check then). Release candidates (`v1.7.0-rc.1`, package version `1.7.0rc.1`) are
marked pre-release. To update, install the next release the same way.

**From source** (any CPU Arch runs on, aarch64 too):

```sh
git clone https://github.com/Sh1d0w/switchboard.git
cd switchboard
bin/install
```

`bin/install` builds the Arch package `switchboard-agents` and installs it with pacman. To update
later: `git pull && bin/install`.

Either way Switchboard is then in your app launcher. Both are the same package, so either
replaces the other, and pacman orders their versions: a build from source between two releases
sorts between them.

The package carries the app only. Everything else (the server, the machines' program, the
command line) is `swbctl`, from [switchboard-core](https://github.com/Sh1d0w/switchboard-core).
The app uses one exact release of it, pinned in [`swbctl.lock`](swbctl.lock) by version and
SHA-256, and gets it the first time it needs it (below).

<details>
<summary>Coming from the package that carried the server (<code>switchboardd</code>)</summary>

Installing this package replaces it. Before you choose **On this computer** again, stop the old
service, or the setup refuses (both want port 7777):

```sh
systemctl --user disable --now switchboardd
```
</details>

## First run

<img src="docs/images/first-run.png" width="560" alt="The first screen: Where should Switchboard run? On a server, or On this computer, which is selected and offers Start it here.">

The app asks where Switchboard should run:

- **On this computer:** runs `swbctl setup server --here`. That puts `swbctl` in `~/.local/bin`
  and starts the user service `switchboard.service` (`swbctl serve` on `127.0.0.1:7777`), which
  starts again with every login. It needs Docker.
- **On a server:** set one up over SSH (with your own keys; the app installs what's missing
  there and asks for the sudo password if it needs one), or connect to one that already runs.
  Phones and other computers can then connect to the same server over your mesh (Tailscale,
  Headscale, WireGuard…).
- **Restore from a backup** starts from a Switchboard backup instead.

**Getting Switchboard's tools.** The first time the app needs `swbctl` it shows one more step
and gets the pinned release once:

1. from the release's public download on GitHub (no account or token needed);
2. or, when that doesn't work (offline, or a proxy in the way), **Choose a file…**: a
   `swbctl-linux-amd64` (or `-arm64`) you downloaded yourself from
   [switchboard-core's releases](https://github.com/Sh1d0w/switchboard-core/releases).

**Cancel** stops the download and **Try again** starts it over; a download that sends nothing
for a minute, or takes longer than 30 minutes, stops by itself. Whichever way it came, the file
must have the pinned SHA-256 and say the pinned version, or it is removed and nothing runs.

- It is kept in `~/.local/share/switchboard-desktop/bin/`, a folder only you can read and write
  (the app refuses one that others can write to), with its release's signature `swbctl.sig`
  beside it.
- `bin/install` tries to put the release in the package first, as a seed
  (`/usr/lib/switchboard/swbctl` and `swbctl.sig`, from the release's public download), so the
  first run needs no network. A release's package always carries the seed. The app copies the
  seed in only when its SHA-256 is the pinned one.
- The app never runs a `swbctl` from your `PATH`.

**Updating the server.** When the server runs an older release than the one the app pins,
**Settings → Server** offers **Update server**: the app hands the server the pinned, signed
release and waits for it to come back. It never offers a downgrade. If the server has moved on
to an API level this app can't speak, the app says so and asks you to update the app.

## Build from source

Build dependencies: `qt6-base qt6-declarative qt6-multimedia qt6-multimedia-ffmpeg qt6-svg qt6-wayland qt6-webengine`,
`gcc`, `make` and `git` (the version comes from the git history, so clone the whole repository,
not a shallow copy). QtPdf, which draws documents' pages (the cards and the page viewer for
PDF, Word and PowerPoint files), is part of `qt6-webengine` on Arch. Elsewhere it is packaged on
its own: on Debian and Ubuntu `qt6-pdf-dev` to build and `libqt6pdf6 libqt6pdfquick6
qml6-module-qtquick-pdf` to run; on Fedora `qt6-qtpdf-devel` and `qt6-qtpdf`.

```sh
bin/build                                       # → build/switchboard
SB_ADDR=http://127.0.0.1:7777 build/switchboard # against a server you already run
```

- `SB_ADDR` points the app at a server for that run.
- `SB_SWBCTL=/path/to/swbctl` makes the app use that `swbctl` instead of the pinned release
  (for working on the app and core together; it must speak setup protocol 1). Settings shows a
  notice while it is set.
- The version is `scripts/version.sh`'s, from this repository's tags: `1.0.0` on a clean
  checkout of `v1.0.0`, otherwise `1.0.1-dev.<commits>+g<sha>[.dirty]`. Without git history set
  `SB_VERSION`. `switchboard --version` prints it; Settings shows it too.

The source is plain Qt Quick: `src/*.qml` for the views, `src/*.cpp` for the client
(`backend.cpp` talks to the server, `swbctl.cpp` gets and checks swbctl, `hostsetup.cpp` reads
the setup's progress). Icons are Lucide SVGs in `src/icons`.

## Tests

```sh
bin/test canvasComposerPlacesAndComposes     # one test by name (or several), while editing
bin/test --fast                              # those under a second: before each push to a draft
bin/test                                     # every test (offscreen): before "ready for review"
```

`bin/test` builds the tests and runs them in four processes at once (fewer with fewer CPUs), so a
test must not count on another one having run before it. `tests/timings.txt` balances the four and
says which tests take a second or more; a test it doesn't have runs in `--fast` too.
`bin/test --record` writes it again: do that when a quick test became slow or a slow one quick.

A test is written in its feature's file, `tests/<feature>_tests.cpp`, and declared under that
file's name in `tests/switchboard_tests.h`; what the tests share is in `tests/harness.h`.

The tests need Qt only: no Go, no server, no network. They use an in-process fake server, fake
`ssh`, `scp` and `swbctl` scripts, and the contract fixtures in `tests/fixtures/`, which
`bin/bump-swbctl <version>` copies from a verified swbctl release together with `swbctl.lock`.
CI (`.github/workflows/ci.yml`) runs them on Arch's Qt 6, plus shellcheck and the scripts' own
tests: the fast ones on a draft pull request, all of them once it is ready for review (that run
must pass before merging), by hand, and in every release.

## Documentation

The user guide, the client contract and the feature inventory live with the server, in
[switchboard-core's docs](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/index.md):

- [Install and first run](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/getting-started/install.md),
  [adding machines](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/add-machines.md),
  [networks](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/networks.md),
  [updating](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/how-to/update.md),
  [troubleshooting](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/troubleshooting.md)
- [Versions and compatibility](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/reference/versions.md),
  [the client contract](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/reference/client-contract.md),
  [features](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/reference/features.md),
  [keyboard shortcuts](https://github.com/Sh1d0w/switchboard-core/blob/main/docs/site/reference/keyboard-shortcuts.md)

Releasing the app: [docs/RELEASING.md](docs/RELEASING.md).

## Licence

[MIT](LICENSE).