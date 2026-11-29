---
title: Flags and Environment
description: The switchboardd flags, every environment variable Switchboard reads or sets, the Makefile variables and the systemd services.
sidebar_position: 8
tags: [reference, operations]
---

This page lists how you configure Switchboard from outside: the `switchboardd` command-line flags, the environment variables each program reads, the variables Switchboard sets inside chat containers, the Makefile's variables, and the systemd services the installers write. For settings you change in the app or the API, see [Settings](./settings.md). For where files go, see [Data directory](./data-directory.md).

## switchboardd

`switchboardd` is the control plane. It also runs chats on its own computer.

```bash
switchboardd -addr 127.0.0.1:7777 -public-url https://box.your-tailnet.ts.net
```

| Flag | Default | What it does |
|---|---|---|
| `-addr` | `127.0.0.1:7777` | Address to listen on. Must be loopback (`127.0.0.1`, `localhost` or `::1`): the server refuses to start on any other address. Put `tailscale serve` in front for other devices. |
| `-public-url` | `http://` plus `-addr` | The base URL other devices and machines use, such as `https://box.your-tailnet.ts.net`. Must be `http` or `https` with no path. It goes into the install command for new machines. |
| `-data` | `$XDG_DATA_HOME/switchboard`, else `~/.local/share/switchboard` | The [data directory](./data-directory.md): database, vault key, memory, workspaces, blobs. |
| `-run` | `$XDG_RUNTIME_DIR/switchboard`, else `/tmp/switchboard-<uid>` | The runtime directory for sockets and start secrets. Keep it short and on a tmpfs. |
| `-repo` | empty | Development: use `runner/` and `images/` from this Switchboard checkout instead of the ones built into the binary. It must contain `runner/main.ts`. |
| `-idle-stop` | `30m` | Stop a chat's container after it has been idle this long (a Go duration such as `45m` or `2h`). The 3 most recently used lean coordinators stay up for at least 2 hours. |

The flag package accepts both `-flag` and `--flag`.

| Variable | Default | What it does |
|---|---|---|
| `SB_OPENROUTER_API` | unset | Development: a stand-in for OpenRouter's API (`…/api/v1`), used for its key exchange, its catalog and new OpenRouter providers, which can then only point there. `https` anywhere, plain `http` only on a loopback host. The server logs a loud line at start when it's set. |
| `SB_MCP_LOOPBACK` | unset | Development only: `1` allows [connected tool servers](../concepts/connected-tools.md) (and their sign-in servers) on this computer's loopback addresses (`127.0.0.1`, `::1`, `localhost`), over plain `http` too. Every other private or local address is still refused. The server logs a loud line at start when it's set. It can't be set through the API or the app. Never set it on a server you use. |

<!-- source: internal/core/openrouter.go:42-75; internal/core/mcpclient.go (mcpLoopback, mcpAddrOK) -->

The server answers only requests addressed to it by a loopback name, an IP address, the host of `-public-url`, or a `*.ts.net` name. Any other `Host` gets `421 unknown host`, which blocks DNS-rebinding pages.

<!-- source: cmd/switchboardd/main.go:38-67, cmd/switchboardd/main.go:75-83, internal/api/machines.go:138-160, internal/api/machines.go:48, internal/core/runtime.go:852-857 -->

### Subcommands

| Command | What it does |
|---|---|
| `switchboardd version` | Prints the build's version and exits. `-version` and `--version` work too. |
| `switchboardd machine` | Runs this computer as a machine in a control plane's pool. |

`switchboardd machine` takes two flags and two environment variables:

| Flag or variable | Default | What it does |
|---|---|---|
| `-data` | `$XDG_DATA_HOME/switchboard-machine`, else `~/.local/share/switchboard-machine` | Repositories and chat workspaces. |
| `-run` | `$XDG_RUNTIME_DIR/sbm`, else `/tmp/sbm-<uid>` | Sockets and secrets (tmpfs, short path). |
| `SB_SERVER` | none | The control plane's address. |
| `SB_TOKEN` | none | This machine's token (`sbm_…`), shown once when you add the machine. |

The installer writes both variables to a private env file, so the token never appears on a command line. When the machine is removed from the pool, the agent exits with code `3`, and the service doesn't restart on that code.

```bash
SB_SERVER=https://box.your-tailnet.ts.net SB_TOKEN=sbm_... switchboardd machine
```

<!-- source: cmd/switchboardd/main.go:29-37, cmd/switchboardd/main.go:160-188, internal/api/assets/install-machine.sh:36-51 -->

## Environment variables the Go programs read

| Variable | Read by | Effect |
|---|---|---|
| `XDG_DATA_HOME` | `switchboardd`, both modes | Base of the default data directory. |
| `XDG_RUNTIME_DIR` | `switchboardd`, both modes | Base of the default runtime directory. |
| `HOME` | `switchboardd`, both modes (through Go's `os.UserHomeDir`) | Used for `~/.local/share/...` when `XDG_DATA_HOME` is unset. |
| `TMPDIR` | `switchboardd`, both modes (through Go's `os.TempDir`) | Used for the runtime directory when `XDG_RUNTIME_DIR` is unset (`/tmp` when empty). |
| `SB_SERVER` | `switchboardd machine` | The control plane's address. |
| `SB_TOKEN` | `switchboardd machine` | The machine's token. |
| `SB_ADDR` | `sbctl` | The server `sbctl` talks to. Default `http://127.0.0.1:7777`. See [sbctl](./sbctl.md). |
| `GIT_SSH_COMMAND` | `switchboardd` | If set, Switchboard keeps your SSH command for host git. The same goes for a global `core.sshCommand`. With neither, it uses `ssh -o BatchMode=yes -o StrictHostKeyChecking=accept-new`: no password prompts, and a new host key is trusted on first use while a changed one is still refused. |

`switchboardd` runs `git` and `docker` with its own environment, so those tools' own variables and config apply. On top of that it sets these for them:

| Variable | Value | For |
|---|---|---|
| `GIT_TERMINAL_PROMPT` | `0` | host git: never prompt |
| `SSH_ASKPASS`, `GIT_ASKPASS` | empty | host git: never prompt |
| `GIT_AUTHOR_NAME`, `GIT_COMMITTER_NAME` | `Switchboard` | host git commits (memory, seeded repositories) |
| `GIT_AUTHOR_EMAIL`, `GIT_COMMITTER_EMAIL` | `switchboard@localhost` | the same |
| `GIT_SSH_COMMAND` | the default above, when you have none | host git |
| `DOCKER_BUILDKIT` | `1` | `docker build` of the base and project images |

When the app updates the server, `switchboardd` restarts itself in place with the same arguments and environment.

<!-- source: cmd/switchboardd/main.go:38-46, cmd/switchboardd/main.go:139-146, cmd/switchboardd/main.go:164-181, cmd/sbctl/main.go:1-29, internal/core/env.go:24-80, internal/core/images.go:58-59, internal/core/images.go:146-148 -->

## Inside a chat container

Every chat container gets, in this order:

1. the project's environment variables,
2. the project's `chat`-scope secrets,
3. the variables below, which Switchboard sets.

<!-- source: internal/core/runtime.go:357-405 -->

| Variable | Value |
|---|---|
| `HOME` | `/home/sb`, the chat's own home folder |
| `SB_THREAD` | The chat's id. |
| `SB_KIND` | The chat's kind: `orchestrator` (a project's main chat), `chat`, or `sub` (an agent). |
| `SB_BRANCH` | The chat's branch, `sb/<chat id>`. |
| `SB_REPOS` | A JSON array with one object per repository: `name`, `base` (the branch an agent starts from) and `upstream` (`true` when a read-only upstream copy is mounted). Empty for a lean coordinator. |
| `HTTP_PROXY`, `HTTPS_PROXY`, `http_proxy`, `https_proxy` | `http://127.0.0.1:3128`, the egress proxy. Not set when the project's network is `none`. |
| `NO_PROXY`, `no_proxy` | `127.0.0.1,localhost`. Not set when the network is `none`. |
| `OPENCODE_DISABLE_CLAUDE_CODE_SKILLS`, `OPENCODE_DISABLE_EXTERNAL_SKILLS` | `1`. Passed with `-e` on `docker run`: OpenCode doesn't load skills from places the agent can write. The project's skills come from Switchboard's skill tool instead. |

The base image adds `OPENCODE_DISABLE_AUTOUPDATE=1` and `NPM_CONFIG_UPDATE_NOTIFIER=false`. Switchboard doesn't set `PATH`: it comes from the image.

No value may contain a line break: a chat with such a variable or secret doesn't start. Provider API keys are never in a container. The agent's model calls go to `127.0.0.1:4000`, which the runner forwards to the gateway socket, and the gateway adds the key on the host.

```bash
docker exec sb-t0123456789 printenv SB_BRANCH SB_KIND
```

(The container is `sb-<chat id>`, or `sb-<chat id>-<8 hex>` when another server on the same Docker has that name: `docker ps --filter label=switchboard.thread=<chat id>` finds it.)

<!-- source: internal/core/runtime.go:383-405, internal/core/shadow.go:50-59, images/base/Dockerfile:18-19, runner/main.ts:15-28, internal/core/agentcfg.go:115-122, internal/core/runtime.go:121 -->

### In the start hook

The start hook runs with the container's environment, changed like this:

| Variable | Value |
|---|---|
| each `start`-scope secret | its value, under the secret's name |
| `SB_HOME` | the chat's home (`/home/sb`): put files for the agent here |
| `HOME` | a fresh, empty folder under `/tmp`, so programs don't read settings the agent left in its home |
| `PATH` | the container's `PATH` without relative entries and without anything under `/home`, `/work`, `/tmp` or `/sb` |
| `BASH_ENV`, `ENV` | removed |

<!-- source: runner/main.ts:231-264 -->

## Desktop app

| Variable | Effect |
|---|---|
| `SB_ADDR` | Development: connect to this server instead of the saved choice, and skip the welcome screen. |
| `XDG_CONFIG_HOME` | Where the app saves which server it uses (`$XDG_CONFIG_HOME/switchboard`, else `~/.config/switchboard`). |
| `SB_SERVER_BUNDLES` | A folder of server bundles for setting up servers and machines over SSH. It must hold `linux-amd64/setup-host.sh`. Without it the app looks in `../lib/switchboard/server` next to its binary (the package), then `../../../dist/server` (a checkout after `make server-bundle`). |
| `OMARCHY_PATH` | Where Omarchy is installed. The app reads `default/i18n/locales.json` there to format numbers and dates like the desktop. |
| `HYPRLAND_INSTANCE_SIGNATURE` | When set, the app asks `hyprctl` for Hyprland's corner rounding every second. Without it the corners stay square. |
| `QTWEBENGINE_CHROMIUM_FLAGS` | Kept, and the app adds its own: previews of HTML and diagrams get a proxy that goes nowhere, so nothing a preview does leaves the app. |

Qt also follows `XDG_CONFIG_HOME` and `XDG_CACHE_HOME` for the app's settings file and attachment cache.

```bash
SB_ADDR=http://127.0.0.1:7788 clients/desktop/build/switchboard
```

<!-- source: clients/desktop/src/main.cpp:44-47, clients/desktop/src/backend.cpp:140-148, clients/desktop/src/hostsetup.cpp:16-23, clients/desktop/src/translator.cpp:68-79, clients/desktop/src/theme.cpp:23-28, clients/desktop/src/theme.cpp:43-45, clients/desktop/src/previewsandbox.cpp:56-68 -->

## Makefile variables

Run `make help` to list the targets.

| Variable | Default | Used by | Notes |
|---|---|---|---|
| `ADDR` | `127.0.0.1:7777` | `start`, `status` | The server's `-addr`. Set with `:=`, so change it on the command line (`make start ADDR=127.0.0.1:7788`), not from the environment. |
| `PUBLIC_URL` | empty | `start` | Passed as `-public-url` when set: `make start PUBLIC_URL=https://box.your-tailnet.ts.net`. Can come from the environment. |
| `ENDPOINT` | empty | `smoke` | The model endpoint for `scripts/smoke.sh`, which then uses `http://localhost:8000/v1`. |
| `ARCH` | `amd64` | `server-bundle` | `amd64` or `arm64`: `make server-bundle ARCH=arm64`. |
| `XDG_STATE_HOME` | `~/.local/state` | `start`, `stop`, `status`, `logs` | Where the PID file and log go (`$XDG_STATE_HOME/switchboard`). |

`make app` doesn't pass `ADDR` on. If you run the server on another address, start the app with `SB_ADDR`.

Every binary gets its version from `scripts/version.sh`: the `VERSION` file plus `.r<commits>.g<commit>` (and `.dirty` with uncommitted changes).

<!-- source: Makefile:1-14, Makefile:24-35, Makefile:55-57, Makefile:70-74, scripts/version.sh:1-11 -->

### scripts/smoke.sh

`make smoke` runs an end-to-end check against a real model. The script runs its own server on `127.0.0.1:7788` with its own data and runtime folders, so it never touches your normal state.

| Variable or argument | Effect |
|---|---|
| first argument | The model endpoint. Default `http://localhost:8000/v1`. |
| `SMOKE_MACHINE=1` | Also runs a machine agent on this computer, with its own data and runtime, and runs every chat there. |
| `TMPDIR` | Where the work folder goes (default `/tmp`). It's kept when a check fails. |
| `XDG_RUNTIME_DIR` | Base of the runtime folders (default `/tmp`). |

The script sets `XDG_DATA_HOME` and `SB_ADDR` for itself.

```bash
make smoke ENDPOINT=http://gpu-box:8000/v1
SMOKE_MACHINE=1 scripts/smoke.sh http://gpu-box:8000/v1
```

<!-- source: scripts/smoke.sh:1-20, scripts/smoke.sh:55-70 -->

## Systemd services

Switchboard runs as **user** services (`systemctl --user`), never as root. There are three ways one gets installed.

| Unit | Installed by | Where | Runs |
|---|---|---|---|
| `switchboardd.service` | `scripts/setup-host.sh server` | `$XDG_CONFIG_HOME/systemd/user/` (default `~/.config/systemd/user/`) | `~/.local/bin/switchboardd -addr 127.0.0.1:7777 -public-url https://<tailnet name>` |
| `switchboardd.service` | the desktop package | `/usr/lib/systemd/user/` | `/usr/bin/switchboardd -addr 127.0.0.1:7777` |
| `switchboard-machine.service` | the machine installer (`/machine/install.sh`) | `$XDG_CONFIG_HOME/systemd/user/` | `~/.local/bin/switchboardd machine` |

<!-- source: scripts/setup-host.sh:120-175, clients/desktop/pkgbuild/switchboardd.service:1-13, clients/desktop/pkgbuild/PKGBUILD:33, internal/api/assets/install-machine.sh:27-57 -->

### The server (setup-host.sh server)

The desktop app runs `setup-host.sh` over SSH when you choose **On a server**. You can also unpack a server bundle and run `./setup-host.sh server` by hand. It installs git, curl, Docker and Tailscale when they're missing, gives your user Docker access, turns on lingering so the service keeps running after you log out, then:

- installs `switchboardd` and `sbctl` in `~/.local/bin`, keeping an installed version that is newer,
- writes `switchboardd.service` with the flags on its `ExecStart` line. No environment file is written. If your user has just been added to the `docker` group, the command runs through `sg docker` until your next login,
- restarts the service, with `Restart=on-failure` and `RestartSec=3`,
- publishes port 7777 on your tailnet with `tailscale serve --bg 7777`. It refuses to install while Tailscale Funnel is on, because Funnel would put Switchboard on the internet.

The script reads `XDG_RUNTIME_DIR` (default `/run/user/<uid>`, so `systemctl --user` works over SSH) and `XDG_CONFIG_HOME`. When stdin isn't a terminal, its first line may carry the sudo password.

```bash
journalctl --user -u switchboardd -f
systemctl --user restart switchboardd
```

<!-- source: scripts/setup-host.sh:1-40, scripts/setup-host.sh:88-118, scripts/setup-host.sh:120-175 -->

### The packaged server

The desktop package ships `switchboardd.service` without a public URL. Choosing **On this computer** in the app runs `systemctl --user enable --now switchboardd.service`. To give other devices an address, add the flag with an override:

```bash
systemctl --user edit switchboardd
# then add:
#   [Service]
#   ExecStart=
#   ExecStart=/usr/bin/switchboardd -addr 127.0.0.1:7777 -public-url https://box.your-tailnet.ts.net
```

<!-- source: clients/desktop/pkgbuild/switchboardd.service:5-8, clients/desktop/src/backend.cpp:158-205 -->

### A machine (setup-host.sh machine, or install.sh)

`setup-host.sh machine` prepares the computer the same way, then runs the control plane's `/machine/install.sh` with `SB_TOKEN` (and `SB_SG`, the path of `sg` when Docker access is new) in its environment. By hand, run the command Settings → Machines → Add a machine shows:

```bash
curl -fsSL https://box.your-tailnet.ts.net/machine/install.sh | sh -s -- https://box.your-tailnet.ts.net
```

The installer:

- accepts the server only over `https`, or `http` to loopback or a Tailscale address, so the token doesn't travel in the clear,
- reads the token from `SB_TOKEN`, or asks for it,
- downloads `switchboardd` into `~/.local/bin`,
- writes `SB_SERVER` and `SB_TOKEN` to `$XDG_CONFIG_HOME/switchboard-machine/env` (mode `0600`),
- writes `switchboard-machine.service` with `EnvironmentFile=` pointing at that file, `Restart=always`, `RestartSec=5` and `RestartPreventExitStatus=3`, so a machine removed from the pool stays stopped.

To take a machine out for good, remove it in Settings → Machines, then run:

```bash
systemctl --user disable --now switchboard-machine
```

<!-- source: scripts/setup-host.sh:177-187, internal/api/assets/install-machine.sh:1-60 -->
