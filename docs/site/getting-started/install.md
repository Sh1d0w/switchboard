---
title: Install the server and app
description: Install the desktop app, then run the control plane on a server, on this computer, or by hand.
sidebar_position: 2
tags: [getting-started, install, operations]
---

# Install the server and app

You install two things: the **desktop app** on your computer, and the **control plane**
(`swbctl serve`) wherever your projects should live. The app can set the control plane up
for you, on a server over SSH or on this computer.

## What you need

- **For the app:** Omarchy or another Arch Linux. The package needs Qt 6 (`qt6-base`,
  `qt6-declarative`, `qt6-multimedia`, `qt6-wayland`, `qt6-webengine`); building it needs
  `gcc` and `make` (no Go: the app doesn't carry the server, it downloads `swbctl`, below).
  `github-cli` (`gh`) is optional: it lets the app download Switchboard's tools while the
  repository is private.
- **For the control plane:** Linux with systemd, on x86-64 (amd64) or arm64. The setup
  installs what's missing: git, Docker, Docker access for your user, Tailscale (when that's
  the network you pick), and "lingering" so the service keeps running after you log out.
- **A private network for your devices:** Tailscale (set up for you), your own Headscale
  server, or a WireGuard, NetBird, ZeroTier or Nebula mesh you already run; or just SSH.
  See [Choose the server's network](../how-to/networks.md).
- **For pool machines** (optional, later): Linux x86-64 with Docker. They don't build images:
  they pull them from the control plane (a machine of another kind of CPU than the server
  builds its own). Docker needs no extra configuration for that.
- **A model.** Your own OpenAI-compatible endpoint, or an API key from Anthropic, OpenAI or
  Google. The server must be able to reach it.

<!-- source: clients/desktop/pkgbuild/PKGBUILD; internal/setup/setup-host.sh; Makefile server-bundle; internal/machine/images.go -->

## 1. Install the app

From a Switchboard checkout:

```sh
make install     # builds the Arch package switchboard-agents (the app) and installs it with pacman
```

Switchboard now shows up in your app launcher. The package carries the app only. Everything
else is done by `swbctl` (the server, the machines' binary and the CLI in one), and the app
uses one exact release of it: the one pinned in the app's `swbctl.lock` (its version and each
CPU's SHA-256, built into the app).

**Getting Switchboard's tools.** The first time the app needs `swbctl` (setting up a server or
this computer, or updating a server), it shows one more step, **Getting Switchboard's tools**,
and gets that release once:

1. from the release's public download on GitHub;
2. while Switchboard's repository is private (the public download answers 404), through
   GitHub's API with your token: `SB_GITHUB_TOKEN`, else `GH_TOKEN`, else what `gh auth token`
   prints (so `gh auth login` once is enough). The token goes to `api.github.com` only;
3. or, when neither works, **Choose a file…**: a `swbctl-linux-amd64` (or `-arm64`) you
   downloaded yourself.

**Cancel** stops the download; **Try again** starts it over. A download that sends nothing for
a minute, or takes longer than 30 minutes, stops by itself.

Whatever the way, the file must have the pinned SHA-256 and say the pinned version, or it is
removed and nothing runs. It is kept in `~/.local/share/switchboard-desktop/bin/` (a folder only you can read and
write: the app refuses one others can write to), with its release's signature beside it (fetched the same way first: a release whose manifest doesn't
name the pinned file is refused before anything is downloaded). The app never uses a `swbctl`
from your `PATH`.

`make install` (`clients/desktop/bin/install`) tries to put that release in the package first,
as a seed (`/usr/lib/switchboard/swbctl` and its signature `swbctl.sig`), with `gh release
download`: then the first run needs no network. Without `gh`, or without access, the app
downloads it itself.

**From the package that carried the server** (before the single binary): it ran
`switchboardd.service`. Stop it before you choose **On this computer** again, or the setup
refuses (both would want port 7777):

```sh
systemctl --user disable --now switchboardd    # your data in ~/.local/share/switchboard stays
```

The package was called `switchboard` before; that name belongs to elementary's Pantheon
Control Center in Arch. If you installed the old package, pacman refuses the new one over
`/usr/bin/switchboard`: check that `pacman -Qi switchboard` says Switchboard, not "The
Pantheon Control Center", then `sudo pacman -R switchboard` and run `make install` again.

<!-- source: Makefile install; clients/desktop/bin/install; clients/desktop/bin/seed-swbctl; clients/desktop/pkgbuild/PKGBUILD; clients/desktop/src/swbctl.cpp; clients/desktop/src/ToolsStep.qml -->

## 2. Choose where the control plane runs

On first launch the app asks **Where should Switchboard run?**

![The first-run screen: On a server, or On this computer](../assets/first-run.png)

You can change this later in **Settings → Server → Change server**.

<!-- source: clients/desktop/src/Welcome.qml -->

### On a server (recommended)

Pick this for an always-on box, so agents keep working while your laptop sleeps.

1. Choose **On a server** and its **Network**: **Tailscale** (the default), **Headscale**
   (enter your Headscale server's `https://` address), **Other mesh** (enter the mesh's
   interface on the server, like `wg0`, `wt0`, `zt…` or `nebula1`) or **SSH tunnel**. Enter
   the server's SSH address (`user@host`, or a name from your SSH config) and press **Set it
   up**.
2. Over SSH, with your own keys, the app installs what's missing, installs `swbctl` (the
   server, the machines' binary and the CLI in one) into `~/.local/bin`, writes a systemd
   **user** service `switchboard` (`swbctl serve`), starts it, and makes it reachable on that network only: `tailscale serve --bg 7777` for
   Tailscale (and Headscale with certificates), a listener on the mesh's interface otherwise.
3. It asks you only for what it can't do itself:
   - your **sudo password**, if the server needs one (used for this setup only, not kept);
   - an **approval in the browser** tab it opens, if the server isn't on your tailnet or
     Headscale network yet (only links from `login.tailscale.com` or your Headscale server
     are opened).
4. When it says **All set**, the app connects: to `https://<server>.<tailnet>.ts.net`, or to
   the mesh address it found (like `http://10.8.0.1:7777`). For an SSH tunnel it shows the
   `ssh -L` command to start instead, then you connect to `http://127.0.0.1:7778`.

The setup refuses to continue if **Tailscale Funnel** is on for that host (Funnel would put
Switchboard on the public internet; turn it off first with `tailscale funnel reset`), and
refuses a mesh interface that isn't one: a LAN card, Docker's bridge, an interface with a
public address or one that carries the default route.

<!-- source: internal/setup/setup-host.sh; clients/desktop/src/Welcome.qml; clients/desktop/src/SetupProgress.qml; clients/desktop/src/hostsetup.cpp -->

> **Why a mesh?** The control plane has no accounts or passwords. It listens on
> `127.0.0.1:7777`, and is reachable from other devices only over your private mesh
> (`tailscale serve`, or a listener bound to the mesh's interface). Reaching it is what
> authorises you, so never expose it on a LAN or the internet. See
> [Choose the server's network](../how-to/networks.md) and
> [Security model](../concepts/security-model.md).

If you already run a server, choose **On a server → I already have one running**, enter its
address (for example `box.your-tailnet.ts.net` or `http://10.8.0.1:7777`) and press
**Connect**. Plain `http` is accepted only for this computer or a mesh address; to a name, the
app asks once.

### On this computer

Choose **On this computer → Start it here**. If a server already answers on
`127.0.0.1:7777`, the app uses it. Otherwise it runs `swbctl setup server --here`: `swbctl` in
`~/.local/bin`, the systemd **user** service `switchboard` (`swbctl serve`, it starts with
every login), started, and checked. No sudo, no questions. It needs Docker: when Docker (or
git) is missing, it still starts, and the app says what to install before **Continue** goes
on. Your work then lives in `~/.local/share/switchboard` on this computer.

To let other devices use it later, make it reachable on your mesh and tell it its address,
for example with Tailscale:

```sh
tailscale serve --bg 7777
systemctl --user edit switchboard    # clear ExecStart, then a new ExecStart line:
#   ExecStart=
#   ExecStart=%h/.local/bin/swbctl serve -addr 127.0.0.1:7777 -public-url https://<this machine>.<tailnet>.ts.net
```

or on another mesh: `-listen-iface wg0 -public-url http://10.8.0.1:7777` (see
[Choose the server's network](../how-to/networks.md)).

<!-- source: clients/desktop/src/backend.cpp (runHere, startLocalThen); internal/setup/setup-host.sh (the unit); clients/desktop/src/Welcome.qml -->

### From a terminal

`swbctl setup` asks what to set up and does it, with your SSH keys, showing each step;
`swbctl setup server box --network tailscale` does the same without questions (see
[swbctl](../reference/swbctl.md#setting-up)). On this computer: `swbctl setup server --here`.

### By hand

Build a server bundle and run the same setup script yourself:

```sh
make server-bundle ARCH=amd64          # dist/server/linux-amd64/: swbctl and setup-host.sh (or ARCH=arm64)
scp dist/switchboard-server-linux-amd64.tar.gz box:
ssh box 'tar xzf switchboard-server-linux-amd64.tar.gz && cd linux-amd64 && ./setup-host.sh server'
# or: ./setup-host.sh server headscale https://headscale.example.com
#     ./setup-host.sh server mesh wg0
#     ./setup-host.sh server local     (SSH tunnel)
```

Then in the app choose **On a server → I already have one running**.

<!-- source: Makefile server-bundle; internal/setup/setup-host.sh -->

## 3. For development: run it from the checkout

Requirements: Go (the version in `go.mod`, currently 1.26), Docker with buildx, and a model
endpoint.

```sh
make start      # build bin/swbctl and run `swbctl serve` in the background on 127.0.0.1:7777
make app        # build and run the desktop app
make status     # is it running, and which chat containers are up
make logs       # follow the daemon log
make stop       # stop it (chat containers keep running and reconnect on next start)
make help       # everything else
```

The first start builds the base image, which takes about a minute. To let other devices
reach a development server: `tailscale serve --bg 7777`, then
`make restart PUBLIC_URL=https://<machine>.<tailnet>.ts.net` (or run `bin/swbctl serve` with
`-listen-iface` for another mesh).

<!-- source: Makefile; go.mod:3; internal/daemon/serve.go -->

## Check that it works

```sh
curl -s http://127.0.0.1:7777/api/v1/health                      # on the server
SB_ADDR=https://box.your-tailnet.ts.net swbctl project list        # from another tailnet device
```

The app's sidebar header shows a green dot when it's connected, and **Settings → Server**
shows the server's and the app's versions.

![Settings → Server shows where the app is connected and both versions](../assets/settings-server.png)

Next: [create your first project](first-project.md).
