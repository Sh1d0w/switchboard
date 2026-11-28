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

- `switchboardd` listens on **loopback only**. It is reached from other devices through
  `tailscale serve`, so in practice "anyone who can reach the server" means **any device on your
  tailnet** (and anything running on the server's own machine).
  <!-- source: cmd/switchboardd/main.go, docs/site/getting-started/install.md -->
- Requests from web pages are refused (an `Origin` / `Sec-Fetch-Site` check on every
  state-changing request), so a website you visit can't drive the API.
- `HostGuard` accepts IP literals and the server's own names, which blocks DNS-rebinding tricks.
  <!-- source: internal/api/api.go, internal/api/machines.go -->
- **Agents cannot reach the API at all.** Their containers run with `--network none` and the
  egress proxy refuses loopback, private and tailnet addresses. So everything below is about
  *people and devices* on your tailnet, not about prompt-injected agents.
- **Machines** (remote runners) are the one exception: they authenticate with a per-machine
  token.

So the open surface is "devices on your tailnet". That's acceptable for one person's tailnet
and is exactly what accounts must close before Switchboard is shared.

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
| A project's chats, events, artifacts, memory, skills, changes, reviews, automations | Viewer of that project |
| Usage and costs | Viewer (own projects); Admin (all) |
| Server settings, providers (no keys), machines, connections (no tokens), backup status | Admin |
| The event stream (`GET /api/v1/stream`) | Filtered per user to the projects they can view |

### Acting as "the user"

These are the most important to attribute to a person later, because Switchboard treats them as
**the user's own words** and lets them carry permissions.

| Capability | Routes | Today | Proposed |
|---|---|---|---|
| Send a message to a chat (trusted as the user's words; may carry **push/PR grant** chips) | `POST /threads/{id}/messages`, `POST /projects/{id}/threads` | Any caller | Member to send; **Maintainer** to attach a push/PR grant |
| Answer a question or **approve** a push, PR, skill save or automation | `POST /inbox/{id}/answer` | Any caller | Member for questions; **Maintainer** for approvals |
| Send a code review or reply (delivered as the user's words, with grants) | `POST /threads/{id}/review`, `…/review/comments…`, `…/replies` | Any caller | Member; grants as above |
| Messages relayed from a helper's chat to the coordinator | (server-side relay) | Carry no grant | Attribute to the sender |

When accounts exist, every event and memory commit authored "user" should record *which* user.

### Project-level

| Capability | Routes | Proposed |
|---|---|---|
| Create a project | `POST /projects` | Admin (or any signed-in user, who becomes its Maintainer) |
| Change project settings, repositories, network policy, bootstrap | `PATCH /projects/{id}`, `POST /projects/{id}/build` | Maintainer |
| Set or delete secrets (write-only, but usable by that project's agents) | `PUT`/`DELETE /projects/{id}/secrets/{name}` | Maintainer |
| Delete a project and everything it owns | `DELETE /projects/{id}` | Maintainer, **needs re-auth** |
| Project skills (their text is **trusted like the user's own words** by every agent in the project) | `PUT`/`DELETE /projects/{id}/skills/{name}` | Maintainer |
| Memory edits, reverts, tidy settings and runs | `PUT`/`DELETE /projects/{id}/memory/…`, `POST …/memory/revert`, `PUT`/`POST …/memory-tidy` | Maintainer (Member may read) |
| Automations: create, change, run, delete, restore; **Allow push / Allow PR** toggles | `/automations…`, legacy `/projects/{id}/schedules`, `/schedules/{id}…` | Maintainer; toggling push/PR **Maintainer only** |
| Artifacts: edit, delete (permanent), bulk delete | `PUT`/`DELETE /artifacts/{id}`, `POST /projects/{id}/artifacts/delete` | Member to edit; Maintainer to delete |
| Chats: stop, mark done, delete, bulk-delete archived, rename or change model | `POST /threads/{id}/stop`, `…/done`, `DELETE /threads/{id}`, `POST /projects/{id}/archive/delete`, `PATCH /threads/{id}` | Member for their own chats; Maintainer for any |
| Attachments upload and delete | `POST`/`DELETE /threads/{id}/attachments…` | Member |
| Warm up the coordinator | `POST /projects/{id}/main` | Member |

### Server-level

| Capability | Routes | Today's safeguard | Proposed |
|---|---|---|---|
| Providers and models: add, remove, **replace a key**, enable models, test | `/providers…`, `PATCH /models/{id}`, `POST /models/test` | Keys only ever sent to their vendor's address (`AtVendor`); keys never returned | Admin; replacing a key **needs re-auth** |
| Connect OpenRouter (binds an account and its spending) | `POST /openrouter/auth`, `/openrouter/connect` | PKCE, single-use state | Admin |
| Git connections (GitHub App, GitLab token) | `POST /connections/github`, `/connections/gitlab`, `DELETE /connections/{id}` | Tokens pinned to their host | Admin |
| Machines: add (issues a machine token), change, remove | `POST /machines`, `PATCH`/`DELETE /machines/{id}` | Machines authenticate with their token | Admin |
| Repository rules (allowed local folders, private git hosts) | `PUT /settings/repositories` | Open by decision (see log) | Admin, **needs re-auth** (they decide what files a chat can read) |
| Retention (auto-delete archived chats) | `PUT /settings/retention` | Never deletes unsaved or unaccepted work | Admin |
| Web search (mode, own instance, proxy) | `PUT /websearch`, `POST /websearch/test`, `/websearch/restart` | Instance never exposed beyond the server | Admin |
| Memory search model | `PUT /memory-search` | — | Admin |
| Backups: test, run now, verify, schedule, keep N | `POST /backup/test`, `/run`, `/verify`, `PUT /backup/schedule` | Encrypted; lowering keep needs no key (see log) | Admin; lowering keep **Owner** |
| Backups: **destination, first-time setup, enable, forget** | `PUT /backup/destination`, `POST /backup/enable`, `/forget` | Needs the recovery key after the first setup; first setup open (see log) | **Owner, needs re-auth** (a backup holds every secret) |
| Restore (empty server only) | `POST /restore`, `/restore/list` | Only on an empty server | **Owner** (bootstrap: allow only from the server's own machine) |
| **Server update and restart** (upload and run a new binary) | `POST /server/update`, `PUT /server/update/{file}`, `POST /server/restart` | None beyond reachability | **Owner, needs re-auth**. This is full control of the server; the backup key gate is not a real boundary while this is open. |

## Left open on the agent side

Not about callers of the API, but recorded here for the same reason: each is a known gap a
prompt-injected agent could use, accepted for now, with what would close it.

| Gap | Why it's open | What limits it today | What would close it |
|---|---|---|---|
| **The approval card shows no diff of the staged commit.** You approve "commit X" by its id; the Changes panel shows the branch in the mirror as it is now. An agent can move its branch, or rewrite objects in the mirror (git doesn't re-check a stored object's hash when it reads it), after asking. | The card would need the staged commit's own diff, read on the host from the stage copy. | The card names the exact commit that's published, and only that commit is; the panel lists its commits with their ids. The staged copy is fetched with object checks, so a rewritten object makes the push fail rather than publish something else. | Show the staged commit's diff (from the host-only stage repository) on the approval card. |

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
