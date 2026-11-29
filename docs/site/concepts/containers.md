---
title: Containers and the lean coordinator
description: What runs in a chat's container, what it can reach, how long it lives, and why the coordinator's is different.
sidebar_position: 3
tags: [concepts, containers, security]
---

# Containers and the lean coordinator

Every chat runs in its own Docker container. Inside it, the agent works freely: it can
install packages, run builds and tests, and break things. The container is the sandbox;
what leaves it is guarded.

## Images

- **The base image** `switchboard/base:<hash>` is built from `images/base/Dockerfile`:
  `node:24-trixie-slim` (Debian 13) with git, ca-certificates, curl, ripgrep, procps,
  less, jq, unzip, xz-utils, Python 3, make and g++, plus a pinned OpenCode
  (`opencode-ai@1.19.6`). Its tag is a hash of the Dockerfile, so changing it makes a new
  base. The server builds it in the background when it starts.
- **A project image** `switchboard/p-<project>:<hash>` is the base plus the project's
  bootstrap script, run once as root. Its tag is a hash of the base image, the script and the
  names of the build secrets, so an unchanged project reuses its image. Older images of the
  same project are removed after a newer build.

The runner (Switchboard's code inside the container) is mounted read-only, not baked in, so
it updates without rebuilding images.

<!-- source: images/base/Dockerfile; internal/core/images.go:15-159; internal/core/env.go:97-123; cmd/switchboardd/main.go:104-111 -->

## Inside a chat's container

| Mount | What | Access |
|---|---|---|
| `/work` | The workspace: one clone per repository, `/work/<repo>`, plus `/work/.attachments` for files you send and `/work/.scratch` for the agent's throwaway output | read-write |
| `/home/sb` | The chat's home (`HOME`): tool caches, the agent session | read-write |
| `/home/sb/.config/opencode` | The agent's config and role prompt with memory, written by the host (the chat's host-only `cfg` folder) | read-only |
| `/sb/cfg` | Host-written config, including the start hook | read-only |
| `/sb/sock` | The three sockets: `gw.sock`, `ctl.sock`, `egress.sock` | — |
| `/sb/runner` | The runner | read-only |
| `/sb/memory` | The project's memory files | read-only |
| `/sb/repos/<repo>.git` | Each of the chat's repositories' mirror (`origin`), mounted one by one | read-write |
| `/sb/upstream` | The upstream copies (`upstream`) | read-only |
| `/sb/secrets` | Start-only secrets, removed before the agent runs | — |
| `/etc/machine-id` | One id per machine, shared by its chats (so per-machine licences such as Unity's see one machine) | read-only |
| `/work/opencode.json(c)`, `/work/.opencode`, `/work/AGENTS.md`, `/work/CLAUDE.md`, `/work/CONTEXT.md`, `~/.opencode`, `~/.claude/skills`, `~/.claude/CLAUDE.md`, `~/.agents/skills` | Empty read-only **stand-ins** over every place OpenCode would read config, commands, skills or instructions from | read-only |

Why the stand-ins: OpenCode reads configuration from the workspace and the home, which the
agent can write. A planted `opencode.json` could turn ask mode into allow or add commands and
skills from the agent's next start. Covering those paths read-only means only Switchboard's
configuration counts. (Your repositories' own `AGENTS.md` files are untouched: they're the
project's convention.)

The directories holding them (`~/.config`, `~/.claude`, `~/.agents`) are mount points too
(the same folders of the chat's home, still writable), so the agent can't move one away and
put a config of its own in its place. And before every start of OpenCode the runner checks
that each config path is still the very file or folder Switchboard mounted there (by device
and inode, from a list in `/sb/cfg/mounts.json`); if one isn't, OpenCode isn't started and
the chat shows why. Stop the chat and send it a message to start it in a fresh container.

A mount's source is a folder on the host, and Docker follows a link there when it mounts it.
The sources a chat's container mounts read-write from places agents write (the home's
`~/.config`, `~/.claude` and `~/.agents`, and each mirror) are made real folders by the host
just before the start, with the chat's previous container already removed, and no container
ever mounts the mirrors' parent folder read-write (so no agent can put a link in place of a
mirror for the next chat to mount). Right after the start, the host checks that the container
sees those very folders there (device and inode); if not, the container is removed and the
chat shows why.

<!-- source: internal/core/runtime.go:444-470 (containerArgs); internal/core/shadow.go (shadowMounts, homeParents, shadowArgs, configMounts); runner/mounts.ts (checkConfigMounts); internal/core/runtime.go:408-438 (HostIdentity) -->

The container runs with:

- `--network none`: no network interface at all. Models are reached through `gw.sock`, the
  internet (per your policy) through `egress.sock`, and Switchboard through `ctl.sock`.
- your user's uid and gid (not root), `--cap-drop ALL`, `no-new-privileges`, and `--init`;
- limits: 8 GB of memory, 2048 processes, and 4 CPUs (or all of a smaller machine's);
- environment: your project's variables, **Chat** secrets, `HOME=/home/sb`, `SB_THREAD`,
  `SB_KIND`, `SB_BRANCH`, `SB_REPOS`, `OPENCODE_DISABLE_CLAUDE_CODE_SKILLS=1`,
  `OPENCODE_DISABLE_EXTERNAL_SKILLS=1`, and proxy variables pointing at the egress proxy
  (unless the network is off).

<!-- source: internal/core/runtime.go:440-452,370-395 -->

Config files are written by the host into a host-only folder and mounted read-only. Why:
the agent can write its home, and a link it left there must not lead the host to write
somewhere else.

<!-- source: internal/core/runtime.go:490-497; docs/STATUS.md "Agent config files are written to a host-only cfg/ directory" -->

## The start hook

If the project has a start hook, the runner runs it with `bash` in `/work` before the agent
starts, and shows its result in the chat. It's built to be safe even though the workspace
is agent-written:

- it sees the **Start** secrets as variables; they're deleted before the agent runs, whether
  or not there is a hook;
- its `PATH` leaves out directories the agent can write (`/home`, `/work`, `/tmp`, `/sb`), so
  a planted shim can't capture those secrets;
- it gets a fresh, empty `HOME`, so tools don't read settings the agent left (`~/.npmrc`,
  `~/.gitconfig`). `$SB_HOME` is the chat's home, for files the agent should have.

Keep hooks to what they need: a hook that runs tools in `/work` still reads config files an
agent could have left there.

<!-- source: runner/main.ts:231-266; docs/STATUS.md "Worth knowing" -->

## The lean coordinator

A project's coordinator runs **lean**:

- the plain base image (no project build, no start hook, no Start or Build secrets);
- no repositories mounted, no checkout, no branch, nothing fetched before it starts or
  before its turns;
- `/work` is just a scratch folder (files it attaches must be there).

Its container is up in under a second; OpenCode then takes about 9 seconds to be ready, so
Switchboard starts it when an app opens the project, ahead of your first message.

<!-- source: internal/core/runtime.go:341-362,670-685; internal/core/prompts/workspace-lean.md; internal/core/tools.go:448-465 -->

Why lean? A coordinator with its own checkout used to be slow to start (5–20 seconds for the
image and clone) and tempted to do the work itself. Without one, it stays quick and
delegates, and the project's progress lives in `sb/main`, not in one chat's branch.

<!-- source: docs/STATUS.md "The orchestrator is lean" -->

## How long containers live

```mermaid
stateDiagram-v2
  [*] --> starting: first message (or project opened, for the coordinator)
  starting --> running: runner connected
  running --> idle: turn ends
  idle --> running: next message
  idle --> stopped: idle too long
  stopped --> starting: next message (session resumed)
  idle --> freed: archived 10 min, or marked done
  stopped --> freed: archived 10 min, or marked done
  freed --> starting: a message brings it back (fresh workspace from its branch)
```

| Rule | Value |
|---|---|
| A chat container stops after being idle | 30 minutes (`switchboardd -idle-stop`) |
| An agent that has reported stops after being idle | 2 minutes |
| Lean coordinators kept warm | the 3 most recently used, for up to 2 hours idle (on a machine that takes chats) |
| An idle coordinator holds about | 600 MB |

Stopping a container keeps its workspace and home, and the agent session resumes when the
chat starts again. Freeing (after Done or when archived) removes them; see
[Done, archive, retention and deletion](done-archive-retention.md).

Chat containers keep running when the control plane stops or restarts (for example during
an update) and reconnect when it's back. Each is labelled with the runner it was started with;
one adopted after an update that runs an older runner is restarted with the new one when its
chat is next given work while idle, before the message is handed over.

## Whose container is whose

Several servers and machine agents can share one Docker (a test restore of a backup, a pool
machine on the server's computer). Each labels its containers `switchboard.host` with its
own instance (`local@<instance>`, `machine:<id>@<instance>`) and stops, removes, counts or
reuses only its own. A container labelled the older way (`local`, none, or `machine:<id>`)
is a host's only when its `/work` is that host's workspace of the chat; only then does it
count as running there, or go when its chat was deleted. A machine agent's instance is tied
to its data directory's path, so a copy of the directory elsewhere (a twin agent with the
same machine id) gets its own.

Limitation: two hosts whose data directories have the same path on one Docker (for example
in different mount namespaces) can't tell their older-labelled containers apart. Give each
its own data directory path.

<!-- source: internal/core/containers.go (owns, legacyHost, hostChats); internal/core/cleanup.go (removeStrayContainers); internal/machine/agent.go (hostLabel, pairingInstance) -->

<!-- source: cmd/switchboardd/main.go:53,147; internal/core/runtime.go:781-922 (Reconcile, warmChats, reconcileOne) -->
