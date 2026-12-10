<div align="center">

<img src="pkgbuild/switchboard.svg" width="72" alt="Switchboard">

# Switchboard for the desktop

**Run a team of AI agents on your own machines, and keep an eye on all of them from one window.**

A Qt 6 app for Arch Linux and [Omarchy](https://omarchy.org).

[Install](#install) · [First run](#first-run) · [Features](#what-it-does) · [Build from source](#build-from-source) · [Tests](#tests) · [Server and docs](https://github.com/Sh1d0w/switchboard-core)

</div>

<img src="docs/images/hero.png" width="100%" alt="The Switchboard app with a project's coordinator chat: the user asks to fix a slow booking page and a Safari date picker; the coordinator starts three agents on different models, two report back with draft pull requests, and a reviewer on another model checks one of them.">

You tell a project's **coordinator** what you want. It plans the work and hands it to
**agents**, each in its own container on its own branch, on whichever model suits the job:
Claude, a model on your own GPU, anything with an OpenAI-compatible API. They run in parallel,
open draft pull requests, and ask you when they need a decision. Nothing merges without you.

This repository is the desktop app. The server that holds your projects and runs the agents is
[switchboard-core](https://github.com/Sh1d0w/switchboard-core), and the app sets it up for you
the first time you open it. The Android app is
[on Google Play](https://play.google.com/store/apps/details?id=com.beyondrealitystudio.switchboard),
with the same chats, Dashboard and inbox, and a notification when an agent needs you.

## What it does

### See every agent at once

<img src="docs/images/dashboard.png" width="100%" alt="The Dashboard: two agents need the user, six are idle; two questions wait in the inbox; task lists show their progress; the machines atlas (online), lighthouse and pier (offline); two automations; today's cost and tokens.">

The **Dashboard** (Ctrl+Shift+H) shows what is running, who is waiting on you, each agent's
task list, your machines and today's spend. Questions and approvals land in one inbox
(Ctrl+I), and on your phone too.

### Design together on a canvas

<img src="docs/images/canvas.png" width="100%" alt="A design canvas: a coffee shop's landing page, product page and mobile checkout side by side at real size; the comment tool is on and a comment is being written above the hero buttons.">

Ask for a landing page or an app screen and an agent lays out a few directions side by side at
real size. Pick the comment tool, click the part you want changed and say what you want: the
comment goes straight to the agent, which updates the same canvas. Every version is kept.

### Your machines, one pool

<img src="docs/images/machines.png" width="100%" alt="Settings, Machines: atlas (the server itself, 16 CPUs, 64 GB), lighthouse (offline, labelled gpu, 32 CPUs, 128 GB) and pier (offline, 8 CPUs, 16 GB), with the form to add a machine over SSH.">

Chats run on the server itself or on any other Linux computer you add: a workstation, a GPU
box, a mini PC. Add one over SSH from **Settings → Machines** and the app installs what's
missing there. Labels send a project's chats to the machines that suit them.

### And the rest

- **Any model.** Anthropic, OpenAI, Google, OpenRouter, or your own server (vLLM, llama.cpp,
  Ollama). Switch a chat's model with Ctrl+K; an agent on a small local model can ask a bigger
  one for a second opinion.
- **Memory and skills.** Each project keeps what its agents learned, and written-down ways of
  working (`/code-review`, `/release`) that any agent can use.
- **Automations.** "Every weekday at 9, triage new issues": scheduled runs you approve.
- **Your keys stay on the server.** Containers have no network of their own; model calls and
  the web go through the server, which adds the keys and applies each project's rules.
- **Looks like your desktop.** The app follows your Omarchy theme as it changes. F1 lists every
  shortcut.

## Install

You need Arch Linux (or Omarchy) and, on the computer that runs the server, Docker.

**From a release** (x86_64). Each [release](https://github.com/Sh1d0w/switchboard/releases)
carries the Arch package `switchboard-agents` and a `SHA256SUMS` file. Download both (with a
browser, or with curl as below), check the package and install it. The package is built against
Arch's current Qt, so update the system first (`sudo pacman -Syu`). Then, in an empty folder (the
last command installs every such package it finds there), with the release you want in place of
`v1.0.0`:

```sh
curl -fLO https://github.com/Sh1d0w/switchboard/releases/download/v1.0.0/switchboard-agents-1.0.0-1-x86_64.pkg.tar.zst
curl -fLO https://github.com/Sh1d0w/switchboard/releases/download/v1.0.0/SHA256SUMS
sha256sum -c --ignore-missing SHA256SUMS && sudo pacman -U switchboard-agents-*.pkg.tar.zst
```

pacman also takes the package's link straight from the release page
(`sudo pacman -U https://github.com/Sh1d0w/switchboard/releases/download/v1.0.0/switchboard-agents-1.0.0-1-x86_64.pkg.tar.zst`;
no checksum check then). Release candidates (`v1.0.0-rc.1`, package version `1.0.0rc.1`) are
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
bin/test                                     # builds and runs the tests (offscreen)
build/tests/switchboard_tests canvasComposerPlacesAndComposes   # one test by name
```

The tests need Qt only: no Go, no server, no network. They use an in-process fake server, fake
`ssh`, `scp` and `swbctl` scripts, and the contract fixtures in `tests/fixtures/`, which
`bin/bump-swbctl <version>` copies from a verified swbctl release together with `swbctl.lock`.
CI (`.github/workflows/ci.yml`, run by hand, and by every release) runs them on Arch's Qt 6,
plus shellcheck and the scripts' own tests.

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
