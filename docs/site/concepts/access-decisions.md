---
title: Open-by-design decisions and future permissions
description: Every place Switchboard is deliberately open to anyone who reaches the server, why, what protects it today, and which permission it should need once user accounts exist.
sidebar_position: 13.5
tags: [concepts, security, decisions, permissions]
---

# Open-by-design decisions and future permissions

Switchboard has **no user accounts or tokens** today. That's a deliberate owner decision for a
single person's private setup. This page records every place where that choice means "anyone
who can reach the server can do this", the reason it was accepted, what limits it today, and
the permission it should need once accounts are added. Use it as the checklist for that work.

> **Keep this page current.** Whenever a new feature or decision leaves something open to any
> caller, add a row here (and a dated entry to the decision log). Never remove a row because
> it "seems fine": change its status instead.

## Who can reach the server today

- `switchboardd` listens on **loopback**, plus, when it's set up for one, on a **mesh
  interface** (WireGuard, NetBird, ZeroTier, Nebula, or `tailscale0` under Headscale) that it
  checks can carry nothing but the mesh. It is reached from other devices through
  `tailscale serve` or that mesh listener, so in practice "anyone who can reach the server"
  means **any device on your tailnet or mesh** (and anything running on the server's own
  machine). Never a plain LAN or the internet: see
  [Choose the server's network](../how-to/networks.md).
  <!-- source: cmd/switchboardd/network.go, internal/listen/check.go, docs/site/how-to/networks.md -->
- Requests from web pages are refused (an `Origin` / `Sec-Fetch-Site` check on every
  state-changing request), so a website you visit can't drive the API.
- `HostGuard` accepts the server's own names and addresses only, which blocks DNS-rebinding
  tricks (with today's flags also any IP literal and `*.ts.net`; with the newer network flags,
  an explicit list).
  <!-- source: internal/api/network.go, internal/api/api.go -->
- **Agents cannot reach the API at all.** Their containers run with `--network none` and the
  egress proxy refuses loopback, private, tailnet and mesh addresses (a mesh listener's
  networks included). So everything below is about *people and devices* on your mesh, not
  about prompt-injected agents.
- **Machines** (remote runners) are the one exception: they authenticate with a per-machine
  token.

So the open surface is "devices on your tailnet or mesh". That's acceptable for one person's
mesh and is exactly what accounts must close before Switchboard is shared.

## Decision log

Each entry is an explicit owner decision. Accounts work should revisit every one.

| Date | Decision | Owner's reasoning |
|---|---|---|
| 2026-11-28 | **No accounts or tokens.** Whatever reaches the server may use and manage it, from desktop or Android; connecting means entering the server's address. | "Completely local… we don't need that much of tokens"; accounts maybe later. |
| 2026-11-28 | **Backups: first-time setup is not gated.** Anyone who reaches an unconfigured server can point its backups at their own bucket; every connected app shows a notice. After setup, changing the destination or forgetting the setup needs the recovery key. | Consistent with the no-tokens model. |
| 2026-11-28 | **Backups: lowering "keep N backups" needs no key**, even though a following backup prunes older ones. | Keep it simple. |
| 2026-11-28 | **Repository rules are editable by anyone.** The "Local repository folders" and "Private git hosts" lists (which decide what a project may clone) can be changed by any caller. | Consistent with the no-tokens model; the rules still stop accidents and prompt-injected agents, which can't reach the API. |
| 2026-11-28 | **Deletes are immediate and permanent** (artifacts, chats, archived chats in bulk): no trash, only a click-again confirm in the app. | "No no trash, immediate action." |
| 2026-11-28 | **Subscription sign-ins (Claude Code / ChatGPT plans) are not supported**; only API keys and self-hosted models. | The token would be within agents' reach, and consumer terms may forbid it. |
| 2026-11-28 | **Connected tool accounts are usable by any caller.** Whoever reaches the server may add MCP servers, sign an account in, attach it to any project, set tool policy and approve its calls. | Consistent with the no-tokens model. |
| 2026-11-28 | **Attaching a server to a project is its network allowance**, including for Allowlist projects; calls leave from the control plane, not the chat's egress proxy. "No network" still means no connected tools. | Tokens stay on the control plane; the attachment is an explicit act per project. |
| 2026-11-28 | **An automation may be allowed to use "Ask" tools without asking**, by a user-only switch any caller can set. | Unattended runs need it; same shape as Allow push. |
| 2026-11-28 | **Agents can't add MCP servers by any route**: vendor-side `mcp_servers` is refused in every network mode. | One audited path only. |
| 2026-11-29 | **An agent opens a draft request of its own branch, and pushes that branch while the request is open, without asking**, even when the commits change CI configuration (a pushed branch can run the repository's workflows with their secrets). No limit on its fix attempts. Ready-for-review and merging stay the user's; automation runs keep their Allow switches. | The user's workflow: every change lands through a self-reviewed draft PR the agent keeps green until it's merged ("never ask" for CI changes, "no limit" on retries). |
| 2026-11-30 | **Agents can change a request's state** (`set_pull_request_state`): back to draft at any time; ready for review, close and reopen only in a turn the user asked for it (their own message, or the pull request permission they gave with it, passed on to an agent). Merging (`merge_pull_request`) stays ungated, by the tool's instruction only. | The user asked for agents to move requests out of draft; ready for review stays the user's call, so it rides on their word for the turn. Proposed: an approval card for it, like pushes. |
| 2026-12-03 | **A started agent marks its own request ready for review once its work is verified**, without asking: Switchboard pushes its latest commits first, and refuses it with uncommitted files, with no check run after the last file change, with a check that hasn't passed since, or with a UI change never shown. Agents open their draft from the first commit, with no self-review field. Ready for anyone else's request, closing, reopening and merging stay the user's; automation runs keep their Allow switches. | The user: open a draft early, and "whenever it's ready and verified and tested then it marks it ready for review, so I can review it". The run ledger, not the agent's word, decides "verified". |
| 2026-11-29 | **A connected tool server's "Everywhere" switch is open to any caller**, like all MCP admin: one click puts a signed-in account (and its tools' names) in every project's chats, agents and automations, unless a project switched it off. A server on for a project is that project's network allowance, as attaching was: so switching Everywhere on gives every Allowlist project reach to that server's host through Switchboard, with no act in that project. **A project's own server** is added by any caller too, and other projects can't see, switch on or call it; it's deleted with the project. | The owner asked for global servers that can be switched off to save agents' context, and per-project ones (a Jira per client); consistent with the no-tokens model. |
| 2026-11-29 | **The advisor is set by any caller**, server-wide or per project (including off). A consultation sends the chat's record (task, the user's messages, steps, the workspace's uncommitted changes, with project secrets masked) to the advisor model's provider, and the project pays for it. | Consistent with the no-tokens model; the choice of model already decides where a chat's work goes. |
| 2026-11-30 | **Agents may read the bootstrap script and propose a new one; the approval card, with the diff, is the gate.** Any chat may propose (no turn grant needed), including chats that can't push; a chat an automation started can't. The image is built from the script only on the user's approval, and the script is saved only if that build succeeds and the script and the build secrets' names are still what the agent saw. A chat an automation started, and its agents, can't propose. Agents see the names of the build secrets, not their values, and the build log they read has secrets masked as a safety net (each line of a multi-line secret, base64 and URL-encoded forms), which is not a guarantee: a value transformed some other way isn't caught. A script containing a secret's value, or invisible characters, is refused. | The owner's choice: it removes copying the script between the chat and Project settings. The build runs as root with the build secrets, so the user must approve exactly what runs. |
| 2026-11-30 | **Spend can be raised by any caller through reasoning effort and OpenRouter's service tier**: a chat's effort (`PATCH /threads/{id}`), a project's default effort, and a provider's service tier (`PATCH /providers/{id}`, e.g. Priority, which costs more) are open like the rest of the settings. The tier is never agent-settable: the gateway refuses an OpenRouter request that names `service_tier` itself and adds the provider's, and refuses an Anthropic request that names `service_tier` or `speed` (Priority Tier, fast mode). Nor is the effort of the agent's own steps: the gateway sets the chosen one, or takes out an effort the agent sent when none is chosen (requests without tools, such as titles and summaries, are left as they are). **Agents choose a sub-agent's effort** (`spawn_agent` `effort`), gated only by the prompt (pass it only when the user asks), like its model. Provider renames are open too (names are unique). | Consistent with the no-tokens model; effort and tier are the user's cost/quality dial, and an agent's choice of effort is no wider than its existing choice of model. Proposed: Maintainer for a project's default effort, Admin for the tier. |
| 2026-11-30 | **Networks beyond Tailscale, still keyless.** The server can be reached over Headscale or a mesh interface listener (WireGuard, NetBird, ZeroTier, Nebula) as well as `tailscale serve`, or over an SSH tunnel or a reverse proxy bound to the mesh. No device keys or tokens were added: **a mesh listener is open to every device on that mesh**, like a tailnet. The listener refuses any interface that isn't a WireGuard or tun/tap device, has a public address, routes the internet (any table) or is a bridge or container network; it is bound to the device and takes connections from the interface's own networks (and `-allow-cidr`) only. A plain LAN without a VPN, any internet- or LAN-facing proxy, mDNS and automatic failover between meshes are **not supported**. | "Not tied to Tailscale"; "security is the top priority: no external actor can ever reach the server or the mesh". |
| 2026-11-30 | **The network is changed only from the server's shell** (the setup script, the service's flags), never through the API. `whoami` shows it read-only. | A caller who could change it could open the server to anyone. Proposed: keep it so even with accounts. |
| 2026-11-30 | **Machines join a mesh listener over plain http** (the mesh encrypts it) when the install command says so (`SB_PLAIN_OK=1`, added only when the server's main address is a mesh listener's IP; a name is never allowed in the clear). | Meshes without serve certificates need it; WireGuard-family meshes encrypt every packet. |
| 2026-11-30 | **Plain http to a mesh address goes only out of a mesh interface** (app, machine agent, machine installer and its install command): the route must leave through a WireGuard or tun/tap device without a default route, the socket is bound to it, and the app dials the address it checked. Without that, a LAN using the mesh's range (or the mesh being down) would receive the machine token, chats' secrets, or serve the agent's binary. A private git host may be on the mesh, but never the server's own mesh address. | Security review of the network modes. |
| 2026-11-30 | **The shell checks match the server's** (`sbmesh`, the same line in the install command, the installer and `setup-host.sh`): a route on the interface to any non-mesh space (an OpenVPN-style `0.0.0.0/1`, a public prefix, a default route in any table) or a public address on it refuses, as do nexthop-object routes; no proxy is ever used for plain http to the server, and the app re-checks the route every second while connected, dropping open connections when it fails. A private git host can't be this computer (loopback, any of its own addresses, a name resolving to one), in every network mode. | Second security review of the network modes. |
| 2026-11-30 | **Apps may connect over plain http to a name** when every address it resolves to is loopback, private, CGNAT or unique-local, after a one-time warning; dotted names default to https, and plain http never goes to a public address. | Mesh DNS names (MagicDNS, ZeroTier, NetBird) without certificates; the name's owner decides where it points. |
| 2026-11-28 | **Closed: the approval card shows the staged commit's diff.** It was a gap: you approved "commit X" by its id while the Changes panel showed the mirror as it is now, which an agent could move or rewrite after asking. Now the card's **Show changes** reads the staged commit's own diff on the host, from the stage repository a verified bundle filled, and the Changes panel only shows objects a fetch re-hashed. | What you read is what approving publishes. |
| 2026-11-30 | **Android dictation uses the microphone (`RECORD_AUDIO`)**, asked on the first tap of the composer's mic and used only while dictating; it stops when the user is done, cancels, switches chat or leaves the app. Audio goes to the device's speech recogniser, never to the Switchboard server; when on-device recognition has no installed language, the system's default recogniser is used, which may send audio to its provider (e.g. Google). | The owner asked for dictation. A possible later setting: "On-device only". |
| 2026-12-01 | **Any caller may compact or clear a chat's context** (`POST /threads/{id}/compact`, `/clear`; the composer's `/compact`, `/clear`), with no server-side confirmation: `/clear` asks for a second Enter in the app only. Clearing drops the agent's session (its conversation is gone for the agent; the transcript stays on the server, the apps show the chat from the clear on) and empties the chat's todo list, and can't be undone; compacting starts a stopped chat's container and spends a model request. | Like stop and model switches; the owner wanted confirm-click UX, not dialogs or undo. |
| 2026-11-30 | **Android reads the phone's network state (`ACCESS_NETWORK_STATE`)** to send plain http only through a mesh VPN: before every plain-http request it checks that a `TRANSPORT_VPN` network's routes cover the server's address and binds the request to that network. Nothing about the networks leaves the phone. | Needed for the mesh-only plain http rule (no external actor reaches the server through a LAN that happens to use the mesh's range). |
| 2026-12-01 | **Images are built only on the control plane; machines pull them from its own registry.** The control plane builds every image (as for a chat on the server), pushes it and the base image to a registry `switchboardd` serves itself, and a start names both by digest. Build secrets stay on the control plane, and no machine can change the image another machine runs. Machines read the registry with their machine token (the base image, and a project's image only while a chat of that project lives there); only the control plane pushes, from loopback with a password made at each start. A chat whose container runs an older image is restarted on the current one when it's next given work while idle, never mid-turn. **Exception:** a machine with another kind of CPU than the server still builds its own images and receives the build secrets for that. | The owner chose server-only builds (build secrets stay on the control plane; no machine can poison images), an in-house registry (no new dependency), and digest pinning with the idle restart. The other-CPU fallback keeps such machines working. |
| 2026-12-01 | **Anyone who reaches the server can drop a pending spawn** (`DELETE /pending-spawns/{id}`, the sidebar's Drop on desktop and Android): an agent the coordinator asked for that the agent limit refused is deleted at once, with no undo, and the coordinator's state note stops listing it (the `pending_spawn` event says `by: user`, with the optional reason). Listing them (`GET /pending-spawns`, `GET /projects/{id}/pending-spawns`) is open like the rest of a project's data. The cross-site guard refuses a drop a web page sends. | Consistent with the no-tokens model and immediate deletes; the app asks with a click-again confirm only. It removes work the coordinator would have started, never running work. Proposed: Member. |
| 2026-12-06 | **A design canvas can tell the app what is picked, never send.** An agent's HTML page in the sandbox writes `sb-canvas` console lines the app reads (that it is a canvas, its artboards, the picked regions' ids and labels), and the app calls a fixed set of the page's functions with ids only. The app checks what the page says and only shows it; the message it sends holds region ids and what the user typed in the app's own panel, goes to the chat that made the canvas (else the open chat) with no push or pull request grant, and only when the user presses Send. A page can make the panel list regions it chose, not what is sent. | The owner asked to write and send feedback from the app instead of copying text out of the page; the page is agent-written, so the words and the click must be the user's. |
| 2026-12-02 | **A project's chats share package caches.** Each project has one cache directory, mounted read-write at `/sb/cache` in every chat of the project (not coordinators), with Go's module and build caches, npm, pip, uv, Composer and Bundler pointed into it. So **what one agent puts in the cache, the project's other agents use, including chats with more rights**: a prompt-injected agent without push or pull-request permission could leave a tampered Go module or build-cache entry, wheel or archive that a chat with those permissions then builds and pushes (Go's build cache is trusted as written; npm's cache is content-addressed, but its index is in the same writable cache, so only a lockfile's integrity pins a package). Never across projects. Any caller may empty a project's caches (`DELETE /projects/{id}/cache`, `swbctl project cache-clear`); a cache past 20 GB is emptied by the hourly sweep. Gradle, Maven, Cargo, Yarn classic and pnpm aren't shared. | The owner asked for it ("real pain points"): every agent downloaded its project's dependencies again, 11 times past the shell's timeout. Within a project agents already share the repositories and memory. Proposed: Maintainer to clear. |
| 2026-12-06 | **Any agent may set timers that wake its own chat, with no approval** (`set_timer`; [Timers](timers.md)). A timer can only start its own chat's turn, with the agent's note; it carries no permission. The limits bound what a forgotten one costs: at most 3 per chat, 12 fires and 24 hours each, at least 5 minutes apart. Anyone who reaches the server can list a chat's timers and cancel one (`GET /threads/{id}/timers`, `DELETE /threads/{id}/timers/{tid}`, the header's timers chip); the cross-site guard refuses a cancel a web page sends. | An agent could already wake itself by asking the user or another agent; a timer replaces stalling or waiting in a turn. Cost is the risk, not access: bounded by the limits, and a stopped, finished or archived chat's timers are removed. Proposed: Member (cancel), the agent's own chat only (set). |
| 2026-12-07 | **Skills are folders that can carry scripts, and can be imported from GitHub.** A skill's references, scripts and data are mounted read-only in every chat of the project at `/sb/skills`, and an agent runs a skill's script in its own container (with that chat's network) when the skill says to, so "a skill is text, it runs nothing" no longer holds. **Any caller** can import (`POST /projects/{id}/skill-imports`, then install), add, change or remove a skill's files (`/skills/{name}/files/…`) and delete a skill. **Agents** may import (`skill_import`), save files (`skill_save` `files`, `executable`) and delete (`skill_delete`) only with the user's approval of exactly what the card shows (every file, scripts marked, the source at a commit). An agent's `skill_import` makes the **control plane fetch from GitHub before anyone approves** (public repositories only, `api.github.com` and `raw.githubusercontent.com` only, the skill's folder only, 16 MB at most; staged imports go after 7 days), so a prompt-injected agent can make the server download a public folder and spend its anonymous GitHub rate limit, but nothing it fetched is used until the user installs it. | The owner asked to install skills such as Impeccable "only the relevant skills files, not whole repos". Scripts run where any agent command already runs, and the approval card is the gate for agents. Proposed: Maintainer to import, install or approve. |
| 2026-12-07 | **An agent brings a skill in by reading it, checking it and adapting it, not by copying it.** `skill_import` fetches only the skill's folder and runs automatic checks (patterns for prompt injection, hidden HTML comments, download-and-run, encoded payloads, credentials, `sudo`/startup files, listeners and outbound posts, binaries); the agent must read `SKILL.md`, every script and every flagged file (handed over framed as untrusted material) before it can propose; it may rewrite `SKILL.md` and files, leave files out and mark scripts; the proposal freezes the copy (built on a copy and swapped in whole; install checks a fingerprint of it, and refuses an agent's import except from its own card), the checks run again on it, and only the chat that fetched it can read or propose it. An agent's `skill_save` gets the same automatic checks on its card, but nothing makes it read a source first. **Open by design:** the checks are patterns (a clean result isn't "safe"), and the reviewing agent reads text written to manipulate it: a fooled agent can still propose something harmful with a reassuring review. The card keeps the agent's review apart from the checks and marks every change, and nothing installs without the user. | The owner asked that an agent asked to "create a skill from an external repository" not just clone it but inspect it for vulnerabilities and prompt injection and create the files to fit Switchboard. Proposed: Maintainer to approve (as above). |
| 2026-12-07 | **The app can sign a new computer into a tailnet with Tailnet Lock, from this computer, on a click.** While setting up a server or machine over SSH, the new computer's keys (from `tailscale lock status` there) are shown as the `tailscale lock sign` command; well-formed keys only, since they go on a command line. **Sign from this computer** shows only when this computer's own Tailnet Lock key is trusted, and is enabled only while this computer's Tailscale lists that node key among the peers held back for want of a signature; the card names that device as this computer knows it (its name and address, never what the other computer said), and the click checks again that it is still held back and still the same device. **What it still trusts:** the node key comes from the computer being set up. If that computer is compromised and the tailnet already holds back another device of the attacker's, the card would name that device, and signing it lets it in: the user must check the name before the click. Nothing signs without the click. It runs with this user's own Tailscale rights (no sudo; a refusal says to run it in a terminal). | "make sure adding device works properly with tailscale lock enabled … waits properly until device is signed and proceeds clean". |
| 2026-12-07 | **Image uploads to GitHub use the project's own GitHub token.** When a project has a chat-scope secret `GH_TOKEN` (or `GITHUB_TOKEN`), `upload_image` uploads with it from the control plane, for a GitHub repository of the project, instead of the GitHub connection's token: GitHub's user attachments refuse a GitHub App's token. The token is the user's, saved for the project's agents (whose `gh` already reads it), and is used for nothing else. | "Fix screenshot instructions to use gh, or auto detect and prefer gh when it's a GitHub repo." |
| 2026-12-07 | **`design_kit` fetches fonts from Google Fonts, from the agent's container.** Building a canvas, a font family the repository uses but doesn't ship (`next/font/google`'s, or the first family of a font stack) is fetched from `fonts.googleapis.com` and `fonts.gstatic.com` with the container's network (as `next/font` itself does at build time): the family name leaves, nothing of the project. It loads the repository's Tailwind config and plugins in a child process in the container, where any agent command already runs (its own process group, killed at two minutes or when it exits, 2 GB of memory). It reads only files in the workspace, with symlinks resolved, and leaves out of the CSS anything that would load from the network. **Open by design:** a chat whose network is off gets "fonts NOT found" and the page falls back to the next font. | "The designs canvas to not feel like mockups but more close to the real designs." Proposed: none (the container's network setting already decides). |
| 2026-12-07 | **A page's `artifact:` links open that artifact in the app, on a click.** An HTML artifact or a plan page may link to another artifact of the project; the sandbox opens it when the user clicks the link (desktop: `LinkClickedNavigation`; Android: `hasGesture()`), never on a script's own navigation, and only within the project (as links in agent text). Links within the page (`#risks`) only scroll it. **Open by design:** a click a page's script makes inside the user's own click may count as one, so an HTML artifact's script can open another of the project's artifacts in the panel when the user clicks anywhere on it; it can't read it or send anything. | Plans link their spec and design canvas. Proposed: none. |
| 2026-12-07 | **An agent passes the user's files on to the agents it works with.** A file the user sent one chat can be fetched by another chat of the same project when an agent there names it in a task or message to that chat (or, for a task naming none, it came with the user's latest message to the sender): Switchboard records the grant (`uploads`, sent) and the mail carries it. Only files the sender holds, never another project's; an agent's mail can't carry a file its recipient wasn't granted. **Open by design:** any agent in the project the user's file reaches can hand it to any other agent of the project (as it could paste its text into a message). | "Make sure attachments handoff works properly for any type of attachments": a coordinator gave a planner the path of a .docx the user sent it, which the planner's workspace never had. |
| 2026-12-07 | **Agents push and open draft pull requests without the user's go-ahead.** The project rule "push only on the user's word" (2026-12-05) was removed at the user's request; the user reviews on the pull request, and merging stays theirs. Switchboard's own gate was already this (2026-11-29); only the rule had added an approval card per fix. | "Fix my rules to remove the push on my word." |

## What any caller can do today, and the permission it should need

Proposed roles for when accounts arrive (adjust as needed):

- **Viewer**: read a project's chats, artifacts, memory and changes.
- **Member**: work in a project's chats (send messages, attach files, review code, stop and
  mark done their chats), without granting pushes or approving anything.
- **Maintainer**: everything a member can do in a project, plus its settings, secrets, skills,
  automations, memory edits, deletions, and **granting or approving pushes, PRs, skills and
  automations**.
- **Admin**: server-wide configuration: providers and keys, machines, git connections, web
  search, repository rules, retention, memory search, running and verifying backups.
- **Owner**: the things that hand over the whole server: backup destination and restore,
  server update and restart, user management.

"Needs re-auth" marks operations that should ask for the password or a second factor again even
for a signed-in owner, because they expose every secret or replace the server.

### Reading

Every `GET` route is open to any caller today: chat transcripts, memory, artifacts, changes and
diffs, usage and costs, settings, the inbox, machine usage. **Secret values and provider keys are
never returned** (they're write-only), but their *names* are.

| Data | Proposed permission |
|---|---|
| A project's chats, events, artifacts, memory, skills, changes, reviews, automations, and a push or PR approval's staged diff (`GET /inbox/{id}/diff`) | Viewer of that project |
| Usage and costs | Viewer (own projects); Admin (all) |
| Server settings, providers (no keys), machines, connections and connected tool servers (no tokens or keys), backup status | Admin |
| The server's network (`GET /whoami` → `network`: kind, addresses, listeners and the networks they accept) | Admin (it maps the mesh); the version and URL stay open for connecting |
| The event stream (`GET /api/v1/stream`) | Filtered per user to the projects they can view |

### Acting as "the user"

These are the most important to attribute to a person later, because Switchboard treats them as
**the user's own words** and lets them carry permissions.

| Capability | Routes | Today | Proposed |
|---|---|---|---|
| Send a message to a chat (trusted as the user's words; may carry **push/PR grant** chips) | `POST /threads/{id}/messages`, `POST /projects/{id}/threads` | Any caller | Member to send; **Maintainer** to attach a push/PR grant |
| Answer a question or **approve** a push, PR, skill save, automation or **connected tool call** (and "always allow this tool") | `POST /inbox/{id}/answer` | Any caller | Member for questions; **Maintainer** for approvals |
| Send a code review or reply (delivered as the user's words, with grants) | `POST /threads/{id}/review`, `…/review/comments…`, `…/replies` | Any caller | Member; grants as above |
| Messages relayed from an agent's chat to the coordinator | (server-side relay) | Carry no grant | Attribute to the sender |

When accounts exist, every event and memory commit authored "user" should record *which* user.

### Project-level

| Capability | Routes | Proposed |
|---|---|---|
| Create a project | `POST /projects` | Admin (or any signed-in user, who becomes its Maintainer) |
| Change project settings, repositories, network policy, bootstrap | `PATCH /projects/{id}`, `POST /projects/{id}/build` | Maintainer |
| Set or delete secrets (write-only, but usable by that project's agents) | `PUT`/`DELETE /projects/{id}/secrets/{name}` | Maintainer |
| Delete a project and everything it owns | `DELETE /projects/{id}` | Maintainer, **needs re-auth** |
| Read the bootstrap script, its build state and last build log (`project_bootstrap`, agents only; no route) | tool, any chat of the project | Viewer of that project (the script is also in `GET /projects/{id}`; the log has secrets masked, as a safety net) |
| **Agents propose a bootstrap script** (`project_bootstrap_save`); saving it and rebuilding the image waits for the user's approval of the exact script (a diff on the card); the script runs as root at build time and can read the build secrets | tool, any chat of the project except one an automation started; `POST /inbox/{id}/answer` | Today: the approval card (diff, build secrets named, bound to the script the agent saw). Proposed: **Maintainer** to approve (the image builds from it first; a script that doesn't build is never saved) |
| Project skills (their text is **trusted like the user's own words** by every agent in the project; their scripts run in agents' containers) | `PUT`/`DELETE /projects/{id}/skills/{name}`, `PUT`/`DELETE /projects/{id}/skills/{name}/files/{path}` | Maintainer |
| Import a skill from GitHub (the server fetches the folder; install makes it a project skill) | `POST /projects/{id}/skill-imports`, `POST …/{import}/install`, `DELETE …/{import}` | Maintainer |
| **Agents save, import or delete a skill** (`skill_save` with files, `skill_import`, `skill_delete`); nothing changes until the user approves the card; an import is fetched before the approval, read and adapted by the agent, then frozen when proposed | tool, any chat; `POST /inbox/{id}/answer` | Today: the approval card (every file, scripts marked, the agent's changes marked, the automatic checks re-run on the result, bound to the version the agent saw); an import is readable and proposable only by the chat that fetched it. Proposed: **Maintainer** to approve |
| Memory edits, reverts, tidy settings and runs | `PUT`/`DELETE /projects/{id}/memory/…`, `POST …/memory/revert`, `PUT`/`POST …/memory-tidy` | Maintainer (Member may read) |
| Automations: create, change, run, delete, restore; **Allow push / Allow PR** toggles | `/automations…`, legacy `/projects/{id}/schedules`, `/schedules/{id}…` | Maintainer; toggling push/PR **Maintainer only** |
| Artifacts: edit, delete (permanent), bulk delete | `PUT`/`DELETE /artifacts/{id}`, `POST /projects/{id}/artifacts/delete` | Member to edit; Maintainer to delete |
| Chats: stop, mark done, delete, bulk-delete archived, rename or change model, compact or clear the agent's context | `POST /threads/{id}/stop`, `…/done`, `DELETE /threads/{id}`, `POST /projects/{id}/archive/delete`, `PATCH /threads/{id}`, `POST /threads/{id}/compact`, `…/clear` | Member for their own chats; Maintainer for any |
| Drop a coordinator's pending spawn (an agent it asked for that the agent limit refused; it won't be started) | `DELETE /pending-spawns/{id}` | Member |
| Attachments upload and delete | `POST`/`DELETE /threads/{id}/attachments…` | Member |
| Warm up the coordinator | `POST /projects/{id}/main` | Member |
| Empty a project's package caches (its chats download again) | `DELETE /projects/{id}/cache` | Maintainer |
| A project's advisor (or none) | `advisor` on `PATCH /projects/{id}` | Maintainer |
| A chat's reasoning effort, a project's default effort (raise spend per request) | `effort` on `PATCH /threads/{id}`, `default_effort` on `PATCH /projects/{id}`; agents: `spawn_agent` `effort` (prompt-gated) | Member for their own chats' effort; Maintainer for the project default |
| Switch a connected server on or off for a project, or forget its choice (binds that account's identity to every chat, agent and automation of the project) | `PUT`/`DELETE /projects/{id}/mcp/{server}` | Maintainer, and only servers shared with the project |
| Add a project's own connected server (signed in as one account, used only by that project) | `POST /mcp/servers` with `scope: "project:<id>"` | Maintainer of that project; the account's owner signs it in |
| Connected tools policy: Allow / Ask / Off per tool; "always allow" from an approval card | `PUT /projects/{id}/mcp/{server}`, `POST /inbox/{id}/answer` (`always`) | Maintainer |
| Automations: **May use 'Ask' tools without asking** | `allow_mcp_ask` on `POST`/`PATCH /automations…` | **Maintainer only** (as with the push/PR toggles) |
| Read the connected-tools call log | `GET /projects/{id}/mcp/calls` | Viewer of that project |

### Server-level

| Capability | Routes | Today's safeguard | Proposed |
|---|---|---|---|
| Providers and models: add, remove, **replace a key**, enable models, test | `/providers…`, `PATCH /models/{id}`, `POST /models/test` | Keys only ever sent to their vendor's address (`AtVendor`); keys never returned | Admin; replacing a key **needs re-auth** |
| Rename a provider; set an OpenRouter provider's **service tier** (Priority costs more on every request of that account) | `PATCH /providers/{id}` `{name}`, `{service_tier}` | Names unique; the tier only from this route (agents' own `service_tier` is refused by the gateway) | Admin |
| Connect OpenRouter (binds an account and its spending) | `POST /openrouter/auth`, `/openrouter/connect` | PKCE, single-use state | Admin |
| Git connections (GitHub App, GitLab token) | `POST /connections/github`, `/connections/gitlab`, `DELETE /connections/{id}` | Tokens pinned to their host | Admin |
| Machines: add (issues a machine token), change, remove. Removing one also makes that computer uninstall Switchboard (its chat containers, images, project copies and chat workspaces go) | `POST /machines`, `PATCH`/`DELETE /machines/{id}` | Machines authenticate with their token; only a token this server removed is told to uninstall (an unknown one only stops) | Admin |
| **The image registry**: machines pull the base image and project images (`/machine/v1/registry/`, read-only) and ask for the base image (`GET /machine/v1/base`); the control plane pushes through a listener on `127.0.0.1`; each machine agent runs a loopback proxy its Docker pulls through | `/machine/v1/registry/v2/…`, `GET /machine/v1/base`; the push listener and the machines' proxies are on loopback only | The machine token; a project's image only to a machine where a chat of that project lives (`403` otherwise); pushes only from loopback with a password made at each start, used only by the control plane's own Docker; the machines' proxies read-only and password-protected; agents reach neither (no network in containers, local and private addresses refused by their proxy) | Machines only, on their own tokens (no user role), as for the other `/machine/v1/` routes; the push listener stays loopback-only |
| Repository rules (allowed local folders, private git hosts) | `PUT /settings/repositories` | Open by decision (see log) | Admin, **needs re-auth** (they decide what files a chat can read) |
| The server's default advisor (where chats' records go for a second opinion, and what it costs) | `PUT /settings/advisor` | Open by decision (see log); secrets masked in the brief | Admin |
| Retention (auto-delete archived chats) | `PUT /settings/retention` | Never deletes unsaved or unaccepted work | Admin |
| Web search (mode, own instance, proxy) | `PUT /websearch`, `POST /websearch/test`, `/websearch/restart` | Instance never exposed beyond the server | Admin |
| Memory search model | `PUT /memory-search` | — | Admin |
| Add, change or remove an MCP server (decides where the control plane sends sign-ins and agents' data) | `POST`/`PATCH`/`DELETE /mcp/servers…` | https and public addresses only, no redirects; a URL change drops the credential | Admin; a URL change **needs re-auth** |
| Switch a global MCP server on or off for every project (`global_on`: its account reaches every project that hasn't switched it off) | `PATCH /mcp/servers/{id}` `{global_on}`, `POST /mcp/servers` `{global_on}` | None beyond the no-network rule; projects can switch it off for themselves | Admin, **needs re-auth** to switch on |
| Connect or disconnect an account (browser sign-in, or a pasted key) | `POST /mcp/servers/{id}/auth`, `/mcp/auth/complete`, `DELETE /mcp/auth/{state}`, `…/disconnect` | PKCE, single-use state, issuer check; tokens encrypted, never returned, sent only to their server | Admin today; with accounts, **the account's owner** (a connection belongs to a user and is shared to projects explicitly) |
| List MCP servers and their status; read a tool list again | `GET /mcp/servers`, `GET /mcp/catalog`, `POST …/refresh-tools` | No secrets returned | Admin |
| Backups: test, run now, verify, schedule, keep N | `POST /backup/test`, `/run`, `/verify`, `PUT /backup/schedule` | Encrypted; lowering keep needs no key (see log) | Admin; lowering keep **Owner** |
| Backups: **destination, first-time setup, enable, forget** | `PUT /backup/destination`, `POST /backup/enable`, `/forget` | Needs the recovery key after the first setup; first setup open (see log) | **Owner, needs re-auth** (a backup holds every secret) |
| Restore (empty server only) | `POST /restore`, `/restore/list` | Only on an empty server | **Owner** (bootstrap: allow only from the server's own machine) |
| **Server update and restart** (upload and run a new binary) | `POST /server/update`, `PUT /server/update/{file}`, `POST /server/restart` | None beyond reachability | **Owner, needs re-auth**. This is full control of the server; the backup key gate is not a real boundary while this is open. |

## Left open on the agent side

Not about callers of the API, but recorded here for the same reason: each is a known gap a
prompt-injected agent could use, accepted for now, with what would close it.

- **Containers on Docker's bridge can reach other mesh devices** (2026-11-30). SearXNG and
  image builds (the bootstrap script runs as root in one, after your approval) are masqueraded
  by Docker and can connect to devices on the tailnet or mesh as the server, though not to
  the server's own mesh listener (bound to the device) and not through agents' tools. Same as
  on a tailnet before the network modes. Closes with a `DOCKER-USER` drop for the mesh's
  networks, which the setup could add (it needs root and must survive Docker restarts).
- **A shared network passes the mesh checks** (2026-11-30). A split-tunnel company or
  commercial VPN with a private subnet, a public ZeroTier network or a VM's tap all look like a
  mesh; whoever is on it reaches the server. Mitigated: taps need `-allow-tap`, ZeroTier must
  be `PRIVATE`, the setup names the accepted networks as "must all be your own devices".
  Closes only with accounts.
- **A skill's scripts are trusted once installed** (2026-12-07): any agent of the project may run them, in a chat with push or pull-request permission too. A script you didn't read (or one from a repository that changed its tag to point elsewhere before you imported it) runs with that chat's rights. Mitigated: imports are pinned to the commit shown, the cards mark scripts and every file opens, and agents' changes to a skill need your approval. Closes with per-skill "may run scripts" consent, or running skill scripts only in chats without publish rights.
- **A project's agents can tamper with its shared package caches** (2026-12-02): a module, wheel, archive or build-cache entry one agent writes is used by the project's later agents, including ones with push or pull-request permission. Limited to the project. Closes with per-ecosystem verification (Go's `go mod verify` and a fresh `GOCACHE` for chats that may publish) or per-agent caches seeded read-only from a server-run download.

Closed gaps move to the decision log.

## When adding accounts: checklist

1. Bootstrap the first Owner from the server's own machine (a one-time code printed in the
   server log, or a request from 127.0.0.1), never over the network.
2. Give the desktop and Android apps per-device sessions; keep machines on their own tokens.
3. Enforce the tables above in one middleware keyed by route, plus a per-project membership
   check. Filter the event stream per user.
4. Record the acting user on every event, memory commit, approval and grant, and keep an audit
   log for the "needs re-auth" operations.
5. Revisit every row of the decision log with the owner.
6. Update the Android client contract (`reference/client-contract.md`) with sign-in and the
   per-user event filtering, and the feature inventory with the new items.
7. Make connected tool sign-ins (MCP servers) per-user: a connection belongs to the user who
   signed in and is shared with projects explicitly.
8. Record in the connected-tools call log who approved each call (today it records only that
   it was approved).
