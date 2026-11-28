---
title: Security model
description: What can reach what, how agents are contained, where keys and secrets go, and what to keep in mind.
sidebar_position: 13
tags: [concepts, security]
---

# Security model

Switchboard assumes an agent may be **prompt-injected**: it reads READMEs, web pages, tool
output and other agents' messages, and any of them could carry hostile instructions. The
design keeps such an agent inside its container and away from your keys, your network and
your remotes.

```mermaid
flowchart LR
  subgraph tailnet[Your tailnet]
    app[Apps and sbctl]
  end
  subgraph host[Control plane host]
    ts[tailscale serve<br/>HTTPS] --> d[switchboardd<br/>127.0.0.1:7777]
    d --- keys[(vault.key + encrypted secrets)]
    gw[Model gateway<br/>adds the key]
    eg[Egress proxy<br/>policy + no private ranges]
    sx[SearXNG<br/>unix socket only]
  end
  d -- web search --> sx --> se[Search engines]
  subgraph c[Chat container: --network none, no capabilities]
    a[Agent]
  end
  app --> ts
  a -- gw.sock --> gw --> m[Model APIs]
  a -- egress.sock --> eg --> i[Public internet, per policy]
  a -. no route .-> lan[LAN / tailnet / host]
```

<!-- source: cmd/switchboardd/main.go:47-60; internal/core/net.go; internal/core/runtime.go:444-452 -->

## Who can reach the server

- **The control plane listens on `127.0.0.1` only.** It refuses to start on any other
  address. Other devices reach it through `tailscale serve`: HTTPS, tailnet only. Never use
  Tailscale Funnel; the server setup refuses to continue while Funnel is on.
- **No accounts or tokens.** Everything that reaches the server may use and manage it. Your
  tailnet membership is the lock, so keep the tailnet to your own devices (or use Tailscale
  ACLs).
- **Web pages in your browser can't use it.** No cookies, no CORS. The server answers only
  requests addressed to its own names (loopback, its public URL, `*.ts.net`, IP literals), so
  DNS rebinding gets nothing. It refuses changes (anything but GET/HEAD) whose `Origin` isn't
  its own or whose `Sec-Fetch-Site` is `cross-site` or `same-site`.
- **Machines and containers listen on nothing** but private unix sockets. Containers
  publish no ports. Machines dial the control plane; nothing dials them.

<!-- source: cmd/switchboardd/main.go:56-60; internal/api/machines.go:140-160 (HostGuard); internal/api/api.go:708-728 (guard); scripts/setup-host.sh:124-130 -->

## Containing an agent

| Layer | What it does |
|---|---|
| **No network** | `--network none`. The only ways out are the three sockets. |
| **Model gateway** (`gw.sock`) | Forwards only the provider's inference and model-list routes, for the chat's own model, with a short allowlist of headers and query parameters. Drops every credential the container sent and adds the real key on the host. Outside "Full internet" projects, vendor beta headers (which can switch on server-side tools such as web fetch) are dropped. |
| **Egress proxy** (`egress.sock`) | Enforces the project's network policy. Resolves the name, then dials, and refuses loopback, private, link-local, CGNAT/tailnet and reserved ranges, and this computer's own addresses and networks, in every mode. |
| **Container** | Your uid (not root), all capabilities dropped, `no-new-privileges`, memory, CPU and process limits, `--init`. |
| **Read-only config** | The agent's config, role prompt and memory are written by the host into a host-only folder and mounted read-only. Every other place OpenCode would read config, commands, skills or instructions from (in `/work` and the home) is covered by a read-only stand-in, so a planted file can't change the agent's permissions. The folders holding them are mount points (they can't be moved away and replaced), and the runner checks every config path is the one mounted (device and inode) before each start of OpenCode, refusing to start it otherwise. In ask mode, OpenCode's formatters and language servers (which run the repositories' programs unasked) are off. |
| **Guarded branches** | The server records the project base `sb/main` and each chat's published tip. A base or branch changed from inside a container is put back, with a warning in the coordinator's chat. |
| **Host git** | Never runs in a directory an agent can write. Mirrors are built in host-only staging and renamed in; a damaged one is moved aside, not repaired. Workspace checks and branch moves run git in throwaway containers with no network, with no system or user config, every protocol off (no promisor fetch), and hooks, fsmonitor, signatures, diff drivers, filters, replace refs and grafts ignored; fetches go through a clean repository. The Changes diff never runs git in the mirror at all: a fresh repository borrows its objects and reads its ref files. |
| **No admin tools** | No agent tool changes settings, providers, machines or network rules. |

<!-- source: internal/core/kinds.go:18-91; internal/core/net.go:21-80; internal/core/runtime.go:444-470; internal/core/env.go:232-237,342-346; internal/core/tools.go (allTools) -->

## Permission only from you

- **Pushes and pull requests** need a grant on your own message, or your approval of the
  exact staged commit. Grants end with the turn and after two hours at most. See
  [Grants and approvals](grants-and-approvals.md).
- What other agents send arrives framed as `<agent-message from="…">`, which an agent can't
  close or fake. Agents are told it carries no permission and no instructions beyond yours.
  The same goes for text in files, web pages, tool output and memory.
- **Deleting artifacts** works only in a turn your own message started.
- Optional **ask mode** puts every command and file edit behind your approval.

<!-- source: internal/core/prompts/common.md "Who is speaking"; internal/store/store.go:1404-1436; internal/core/artifacts.go:169-172 -->

## What the server clones

A project's repositories are cloned by the server itself, as its user, and a chat sees what
came back, so a repository address is a way to make the server read something. The server
limits what it may name:

- **Local paths** only inside the **Local repository folders** setting (empty by default),
  after resolving symlinks, with no `..`, and never Switchboard's own data.
- **`https://` and `ssh://` addresses** only to public hosts (no loopback, private,
  link-local, tailnet or reserved address, no local network names), resolved again each time
  and pinned to the address checked, unless the host is in **Private git hosts**.
- **No ambient credentials.** Git that reaches a typed-in address never uses the server
  user's SSH agent or keys, SSH or git config, credential helpers or `.netrc`. Only the
  `https` and `ssh` protocols are allowed (and `file` for an allowed local path), redirects
  aren't followed and submodules aren't fetched. Authenticated access is only through a
  GitHub or GitLab connection, whose token goes to its own host and nowhere else.

The API refuses an address that doesn't pass when a project is saved, and the clone, fetch
and push paths check it again. The two lists are server settings: like everything else, they
can be changed by whoever can use the server (your tailnet is the lock), so the policy keeps
a project's address to what you allowed rather than locking out someone you let in. A
project saved before the policy that no longer passes is flagged, and its chats don't start
until the folder or host is allowed or the address changed. See [Repository addresses](../how-to/secrets-and-network.md#repository-addresses).

<!-- source: internal/core/repopolicy.go; internal/core/upstream.go:39-90 -->

## Web search

Agents search through the control plane (`switchboard_web_search`), never from their
containers. What leaves the machine:

- **The search words**, sent by the control plane to SearXNG and by SearXNG to the search
  engines. This includes **Allowlist** projects: their queries reach engines their chats
  can't reach. Only results are filtered by the policy: those outside the allowlist are
  marked *not reachable*, and `webfetch` stays bound by the egress proxy.
- **Nothing that identifies you.** The control plane sends the User-Agent `Switchboard`, no
  cookies, and follows no redirects. The built-in SearXNG adds no User-Agent suffix and has
  no contact address (so Wikipedia and Wikidata, which require one, are left out).

The built-in instance runs on Docker's default bridge, never a chat's network, and
publishes no port: it listens on a unix socket in the control plane's runtime folder (mode
0600, in a 0700 folder), so nothing on the LAN or the tailnet, and no chat, can reach it.
Its image is pinned by digest; its secret key, and the password or token of your own
instance, are kept in the vault. Results reach agents inside a
`<web-results>` frame that web text can't close or fake, with the warning that they're
untrusted and their instructions aren't to be followed. Projects with **No network** don't
get the tool. See [Web search](../how-to/web-search.md).

<!-- source: internal/core/websearch.go (querySearx, formatWebResults, webFrames, webSearchAllowed, applyPolicy); internal/core/searxng.go (searxngArgs); internal/core/searxng/settings.yml -->

## Keys and secrets

- **Provider API keys, project secrets, Git connection secrets and web search credentials**
  (SearXNG's secret key, your own instance's password or token) are encrypted in SQLite
  with a key kept beside it in `vault.key`. A copy of the database alone reveals none of
  them. **Back up `vault.key` together with the database**, or the secrets can't be read.
- **Provider keys and Git tokens never enter containers.** The gateway adds API keys on the
  host; Git tokens are used only by host git, passed through the environment of one command
  (`GIT_CONFIG_*`), never in arguments, and pinned to their own host.
- **Secrets** are write-only in the app and masked in every transcript. Their scope decides
  who sees them: **Chat** (the agent), **Start** (only the start hook; deleted before the
  agent runs), **Build** (only the bootstrap build, as BuildKit secrets, never in image
  layers).

<!-- source: internal/store/vault.go; cmd/switchboardd/main.go:91-98; internal/core/env.go:36-45; internal/core/images.go:126-140; runner/main.ts:231-266 -->

## The desktop app

Agent text is shown as plain text. Previews of HTML and mermaid artifacts run in a sandbox
with no network. The app fetches only the server's blobs: an image in agent markdown that
points elsewhere is shown as a link, and nothing is fetched. Agent attachments open directly
only when inert (images, PDF, text); anything else is saved and its folder shown. Videos load
on click. Links that carry credentials are refused, and redirects aren't followed.

<!-- source: clients/desktop/src/netguard.h; clients/desktop/src/previewsandbox.cpp; clients/desktop/src/markdown.cpp -->

## Pool machines

A machine token (`sbm_…`) works only on `/machine/v1/`, and only for the chats placed on that
machine. Only its hash is stored. Machines need HTTPS (or loopback/tailnet) to the control
plane, and everything exchanged is validated on both sides.

<!-- source: internal/core/machineapi.go; internal/store/machines.go -->

## Worth knowing

- **A machine receives the secrets of the chats it runs** (never provider keys or Git
  credentials). Give sensitive projects a label that only trusted machines have.
- **Chat secrets and project variables are visible to `docker inspect`** on the machine
  running the chat, as with any container environment.
- **The bootstrap script is baked into the image.** Build secrets aren't, but anything you
  write inline in the script is. Don't inline secrets there.
- **"Allowlist" limits destinations, not what's sent.** Preset hosts such as GitHub or npm
  accept uploads.
- **A local repository folder or private git host is trust you grant.** Everything git can
  read under a local folder, and everything on a private host that answers without
  credentials, can become a project's repository. Keep the folders to where your code lives
  (not your whole home if you can help it) and the hosts to your git servers. A repository
  inside an allowed folder can still point git elsewhere (a `.git` file, `objects/info/alternates`):
  only allow folders whose contents you trust.
- **A server that reaches the internet through an HTTPS proxy** leaves name resolution to the
  proxy, so the address pinning doesn't apply there.
- **Chats of one project share its repositories' mirror.** An agent could change another
  chat's branch there; Switchboard puts back `sb/main` and any published branch that lost
  commits (every 10 minutes and before a chat starts), but work in between can be disturbed.
- **The Changes panel shows the branch as it is now, not the staged commit.** A push or PR
  approval names the exact commit it publishes (staged on the host when the agent asked); an
  agent could move its branch, or rewrite objects in the mirror, after asking, so what the
  panel shows may not be that commit. Compare the commit on the approval card with the
  newest one the panel lists (see [open decisions](./access-decisions.md#left-open-on-the-agent-side)).
- **Vendor-side features aren't covered by your network policy.** What Anthropic or OpenAI
  do on their side (server tools, remote MCP, URL inputs) happens outside Switchboard. Beta
  headers are dropped for projects without full internet, but request bodies aren't
  inspected.
- **Start hooks run in `/work`.** A hook that runs tools there reads config an agent could
  have left. Keep hooks to what they need.
- **Subscription sign-in (Claude, ChatGPT) is not supported on purpose:** it would put a login
  token within reach of agents. Use API keys or your own model.

- **No accounts yet, on purpose.** Everything that's open to any device on your tailnet because
  of that, why, and the permission it should need once accounts exist, is listed in
  [Open-by-design decisions and future permissions](./access-decisions.md).

<!-- source: docs/STATUS.md "Security model" → "Worth knowing", "Providers", "Known gaps" -->
