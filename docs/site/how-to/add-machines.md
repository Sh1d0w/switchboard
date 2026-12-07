---
title: Add machines
description: Add Linux computers with Docker to the pool that runs chats, label them, watch their load, and pause or remove (uninstall) them.
sidebar_position: 6
tags: [how-to, machines, operations]
---

# Add machines

Chats run in Docker on a pool of machines. The control plane's own computer is the first,
**This machine**. Add more Linux computers on the server's network (its tailnet or mesh) to
run more chats at once, or to give some projects bigger hardware.

![Settings → Machines with three machines, one offline](../assets/machines-pane.png)

<!-- source: internal/core/machines.go; clients/desktop/src/MachinesPane.qml -->

## Before you start

- The machine runs **Linux x86-64** with systemd. Docker and git are installed by the setup
  if missing, and Tailscale too when the server is on Tailscale.
- Docker runs **on the machine itself, as the system daemon** (what the setup installs). It
  pulls the chats' images through the machine agent on `127.0.0.1`, which a rootless Docker,
  Docker Desktop or a remote Docker host can't reach. The server's own Docker needs the same,
  since it pushes the images it builds the same way.
- The control plane must be reachable from it on the server's network, so the machine's
  token and its chats' secrets never travel in the clear:
  - **Tailscale:** over HTTPS (a server set up from the app already is; for one you started
    with `make start`: `tailscale serve --bg 7777`, and start the daemon with
    `PUBLIC_URL=https://<server>.<tailnet>.ts.net`).
  - **Headscale, WireGuard, NetBird, ZeroTier, Nebula:** join the machine to the same mesh
    first. It then reaches the server at its mesh address over plain http (the mesh encrypts
    it): the install command carries `SB_PLAIN_OK=1`, which allows http to that **IP
    address** only, and only because the server's main address is one of its mesh
    listeners. A name is never allowed over plain http. The command, the installer and the
    agent (before every connection) check that the route to that address goes out of a mesh
    interface (WireGuard or tun/tap, no default route) and bind to it: while the mesh is down,
    or if the machine's LAN uses the same range, nothing is sent. Check it by hand with
    `SB_SERVER=http://10.8.0.1:7777 SB_PLAIN_OK=1 switchboardd machine check`.
  - **Local only / SSH tunnel:** the server can't be reached from other computers, and
    Settings → Machines says so. A machine can still join over its own tunnel: run
    `ssh -N -L 7777:127.0.0.1:7777 you@server` on it (kept up by a service) and use
    `http://127.0.0.1:7777` as the server address.

See [Choose the server's network](networks.md).

<!-- source: scripts/setup-host.sh; internal/api/network.go (machineCreated, plainOK); internal/machine/agent.go (secureServer); internal/api/assets/install-machine.sh -->

## Add a machine from the app

1. **Settings → Machines → Add a machine**: a name, optional labels (for example `gpu`), and
   its SSH address (`user@host`).
2. **Set it up.** Over SSH, with your keys, the app installs what's missing there, installs
   the machine agent (`switchboardd machine`) as a systemd user service, and joins the pool.
   It asks for a sudo password or a Tailscale approval only if it needs one. On a server
   that isn't on Tailscale, the machine must already be on its mesh: the setup only checks it
   can reach the server.

   **Tailnet Lock or device approval on your tailnet?** After signing in, the machine has no
   connection until an admin approves it (device approval: approve it under **Machines** in
   Tailscale's admin console) or a signing device signs it (Tailnet Lock), so the setup waits,
   up to 30 minutes for each. Under Tailnet Lock it shows the command to run on one of your
   signing devices, `tailscale lock sign nodekey:… tlpub:…`, with a copy button; the admin
   console gives it too (**Machines**, the locked-out device, **Sign machine**). If this
   computer is a signing device, the card names the device as this computer's Tailscale sees
   it ("box (100.64.0.7)") once it shows up held back, and **Sign from this computer** signs
   it, after checking again that it's still held back and still the same device. Sign it
   only if that's the machine you're adding. Either way the setup continues by itself.
3. Within seconds the machine shows **online** with its CPUs and memory.

### Or by hand

Press **Install it by hand** (or use `swbctl`). You get a one-time **machine token** and a
command to run on the machine:

```sh
swbctl machine add big-box --label gpu --capacity 8
# prints the token (shown once) and:
curl -fsSL https://<server>.<tailnet>.ts.net/machine/install.sh | sh -s -- https://<server>.<tailnet>.ts.net
# on a mesh listener:
sbmesh() { …the interface check… }; { d=$(sbmesh 10.8.0.1) || { echo "…" >&2; false; }; } && curl -fsSL --noproxy '*' --interface 'if!'"$d" http://10.8.0.1:7777/machine/install.sh | SB_PLAIN_OK=1 sh -s -- http://10.8.0.1:7777
```

(Copy the whole command from **Add a machine**: its beginning, `sbmesh`, checks that the route
to the server goes out of a mesh interface that can carry nothing else, the same check the
server applies to its own listeners, and binds the download to it, never through a proxy.)

The installer asks for the token, downloads this control plane's own binary, and runs
`switchboardd machine` as a user service.

On a tailnet with Tailnet Lock, sign the machine before you run the command: until then it
can't reach the server. `tailscale lock status` on the machine prints the `tailscale lock sign`
command to run on a signing device.

<!-- source: internal/api/machines.go (POST /machines); internal/api/network.go (machineCreated); cmd/swbctl/main.go (machine add); scripts/setup-host.sh (machine) -->

## How the pool works

- **Machines dial the control plane**; nothing dials them. Commands (start, stop, config,
  memory, policy) arrive on a 20-second long poll. A machine that hasn't polled for 45
  seconds is offline.
- **Tailscale stays current on its own.** The setup turns on Tailscale's auto-update, and a
  tailscale restart on a machine is a few seconds' blip the agent absorbs (it reconnects on
  its own; running chats keep going). Don't update a machine while its setup is running, and
  update the server's own Tailscale last in a tailnet-wide round:
  [Keeping Tailscale up to date](networks.md#keeping-tailscale-up-to-date).
- **Versions must match.** A machine whose build differs replaces itself with the control
  plane's binary and restarts, when it has the server's kind of CPU.
- **Keys never leave the control plane.** A machine forwards each chat's model calls to the
  control plane's gateway. It does receive the **Start and Chat secrets of the chats it
  runs** (never provider keys, Git credentials or build secrets).
- **Images are built on the control plane** and pulled by the machine from the control
  plane's image registry, by digest. Docker fetches only the layers the machine lacks, so a
  machine that already has a project's current image starts its next chat with no transfer.
  A machine with another kind of CPU than the server can't run the server's images: it
  builds its own, as before, and then receives the project's build secrets too. See
  [Containers → Built once, on the server](../concepts/containers.md#built-once-on-the-server).
- **Repositories:** the control plane's copies stay the source of truth. A machine fetches
  the branches it lacks before a prompt and sends its chat's branch back after each turn.
- **The network policy** is enforced on the machine and pushed to it when it changes.

<!-- source: internal/core/machines.go:31-34; internal/core/machineapi.go:75-95; internal/core/imageshare.go (shareChatImage, machineSharesImages); internal/machine/images.go; internal/machine/agent.go (reconnects); scripts/setup-host.sh (Tailscale auto-update); docs/STATUS.md "Machines (a pool to run chats on)" -->

## Where chats go

A new chat goes to the machine with the **most room** among those that have **Runs chats**
on, are online, and have all of the project's labels: a score of free CPU, memory and disk
and running chats against capacity, with a bonus where the project's current image is already
there (no pull needed) and a small tie-break for cheaper machines. With one candidate, it simply goes there. Then it
stays there: its workspace, uncommitted work and agent session live on that machine. See
[Where a chat runs](../concepts/placement.md) for the details.

The chat header shows **on `<machine>`** when a chat runs elsewhere; hover it to see why it
started there.

## Labels: send projects to the right machines

Give machines labels (`gpu`, `big`, `trusted`), then set a project's **Runs on** to those
labels. Its chats start only on machines that have **all** of them.

```sh
swbctl project set <project-id> --machine-label gpu
```

With no matching machine online, a chat waits a minute, then says so.

Use labels for trust too: a machine receives the Start and Chat secrets of the chats it runs
(and the build secrets, if it has another kind of CPU than the server), so give sensitive
projects a label only trusted machines have.

<!-- source: internal/core/machines.go:320-365; clients/desktop/src/ProjectDialog.qml ("Runs on") -->

## Watch a machine

Press **ⓘ** next to a machine for a live view: CPU and load, memory and swap, disks (the root,
Docker's data root and Switchboard's data, once per filesystem), Docker (chats and containers
running, images, build cache) and host facts. The machine reads these itself from `/proc` and
`statfs`.

![A machine's live usage](../assets/machine-usage.png)

API: `GET /api/v1/machines/{id}/usage`.

<!-- source: internal/core/hostusage.go; internal/api/machines.go:86-97 -->

## Change capacity and labels

The pencil button on a machine's row opens it in place, to rename it, change its labels, its capacity (1–256; new machines
default to 4) or its price per hour (any currency, the same for every machine; empty means
free). Capacity is a preference, not a limit: a machine at capacity comes after the ones
with room. The price only breaks near-ties.

<!-- source: internal/core/machines.go (CreateMachine, UpdateMachine); internal/core/placement.go; internal/api/machines.go (PATCH price) -->

## Take a machine out

| Action | In the app | `swbctl` | What happens |
|---|---|---|---|
| Pause (stop new chats) | **Runs chats** off | `swbctl machine drain <id>` | Running chats carry on; new ones go elsewhere. Nothing on the machine is removed. |
| Undo | **Runs chats** on / **Keep** | `swbctl machine resume <id>` | Takes chats again. |
| Remove when idle | pencil → **Remove machine** | `swbctl machine rm <id>` | Drains it (idle chats stop at once), then deletes it and revokes its token once its chats are done. The machine then uninstalls itself. |
| Remove now | **Remove now** (under a machine being removed) | `swbctl machine rm <id> --now` | Stops its chats and deletes it at once. The machine then uninstalls itself. |
| Uninstall by hand | — | on the machine: `~/.local/bin/switchboardd machine uninstall` | For a machine whose server is gone. It stops the service and does the same clean-up. |

A chat whose machine is drained or removed moves on its next start: it starts from its
branch on another machine with a hand-off brief. **Uncommitted work stays behind**, and the
old machine deletes its copy.

### What removing a machine cleans up

The server keeps a record of each removed machine's token. Within a minute of its removal (or
whenever it next comes online), the machine's agent connects, learns it was removed and
uninstalls itself:

- its chat containers, running or stopped;
- the images it pulled from the server or built itself, the base image and Switchboard's
  Docker build cache;
- its data: project copies, chat workspaces and memory (`~/.local/share/switchboard-machine`),
  and its runtime files (`$XDG_RUNTIME_DIR/sbm`). **Uncommitted work there is lost**;
- its token (`~/.config/switchboard-machine`) and the setup files (`~/.cache/switchboard-setup`);
- its service (`switchboard-machine`) and its binary (`~/.local/bin/switchboardd`).

It leaves Docker, Tailscale (or your mesh), git and curl, the docker group membership and
lingering alone. When the same Docker also serves a control plane or another machine agent
(or a control plane is enabled there for the same user), only this agent's containers and images go.
The base image, the build cache and (if the control plane runs as the same user) the binary
stay. The agent logs what it removed (`journalctl --user -u switchboard-machine`) and exits.

Docker goes first and the token, service and binary last. If Docker doesn't answer, nothing is
removed. If a step fails, the agent keeps what it needs to try again, and does so every five
minutes while the server still says it was removed.

Only a server that removed the machine tells it to uninstall. A server that never knew its
token (a wrong address, or a new server not restored yet) gets the agent to stop, and nothing
is deleted.

Turn **Runs chats** off on **This machine** to keep the server's CPU and memory for itself.

<!-- source: internal/core/machines.go:380-460; cmd/swbctl/main.go:1045-1059; docs/STATUS.md "Machines" -->

## Known limits

- Pool machines are Linux x86-64 only (no macOS or arm64 machines yet).
- Branch deletions don't propagate between copies.
- A machine removed before this release (its agent stopped) doesn't uninstall itself: run
  `~/.local/bin/switchboardd machine uninstall` on it.

<!-- source: scripts/setup-host.sh:72; docs/STATUS.md "Not yet" -->
