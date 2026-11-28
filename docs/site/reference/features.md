---
title: Feature inventory
description: Every user-facing capability of Switchboard, with a stable ID, acceptance criteria, the API, events and tools it relies on, and parity across clients.
sidebar_position: 9
tags: [reference, features, parity, android]
---

# Feature inventory

This is the list of everything a user can see or do in Switchboard, desktop app and
server-backed behaviour together. It's the checklist a new client (the Android app first)
must reach **100% parity** against, and it's updated with every feature change (see
[Keeping the docs current](../contributing/docs.md)).

How to read an item:

- **ID** (`AREA-NNN`) is stable and never reused.
- **Behaviour** says what the feature does; the sentences after **Accept when** are the
  acceptance criteria a client must meet.
- **API / Events / Tools** are what it relies on: REST routes (relative to `/api/v1`; see the [REST API](rest-api.md)), event types on the stream (see [Events](events.md)) and agent
  tools (see [Agent tools](agent-tools.md)).
- **Desktop** is the entry point in the desktop app.
- **Parity**: ✅ done · ◐ partly · ☐ not yet · n/a doesn't apply. `n/a (server)` marks
  behaviour that lives entirely on the server: every client gets it without work, beyond
  rendering the events it produces.
- **Status** is `shipped` unless marked otherwise (`in review`, `in progress`, `planned`).

Client-side rules to copy exactly (folding, card states, local preferences) are in the
[client contract](client-contract.md).

<!-- Verified against master 789d29a (with skills merged). Draft items link to their draft pages. -->

## Areas

| Prefix | Area | | Prefix | Area |
|---|---|---|---|---|
| `SRV` | Connecting and the server | | `MEM` | Memory |
| `CHAT` | Chats and the sidebar | | `PROJ` | Projects and project settings |
| `TRANS` | Transcript | | `MODEL` | Providers and models |
| `HELP` | Coordinator and helpers | | `GIT` | Git hosts, pushes and PRs |
| `PLAN` | Todos and the plan panel | | `MACH` | Machines |
| `COMP` | Composer and attachments | | `NOTIF` | Needs you: approvals and questions |
| `SKILL` | Skills | | `LIFE` | Done, archive, retention, deletion |
| `ART` | Artifacts | | `SET` | App settings and usage |
| `CHG` | Changes and review | | `BACK` | Backups |
| `AUTO` | Automations (reserved; written by the automations branch) | | `SEC` | Client-side safety |

---

## SRV: connecting and the server

### SRV-001 · Choose where the server runs

**Behaviour.** On first launch the client asks where the control plane runs: on a server
(connect to an address on the tailnet) or on this computer. The address is stored locally and
can be changed later. **Accept when** a first run without a stored address shows the choice;
entering a reachable address connects and shows that server's projects; the choice survives
restarts; "Change server" returns to the choice.
**API:** `GET /whoami`, `GET /health`. **Desktop:** first-run screen; Settings → Server →
Change server.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`SB_ADDR`) |

### SRV-002 · Set up a server or machine over SSH

**Behaviour.** From an SSH address, install what's missing, install the control plane (or a
machine agent) as a user service, publish it on the tailnet, and connect, asking only for a
sudo password or a Tailscale approval in the browser. Refuses while Tailscale Funnel is on.
**Accept when** progress shows step by step with clear failures and **Try again**; a sudo
prompt and a browser approval are handled; at the end the client is connected.
**API:** none (SSH + `scripts/setup-host.sh`). **Desktop:** first run → On a server → Set it
up; Settings → Machines → Set it up.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | n/a (needs SSH and the server bundle; a phone connects to an existing server) | n/a |

### SRV-003 · Run the server on this computer

**Behaviour.** Start `switchboardd` as a user service on the same computer and connect to `127.0.0.1:7777`. **Accept when** "Start it here" starts the service and connects.
**Desktop:** first run → On this computer.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | n/a | n/a |

### SRV-004 · Connection status

**Behaviour.** Show whether the client is connected; reconnect the event stream on its own
and catch up from the last event id. **Accept when** a server restart shows disconnected, then
connected, with no events lost or duplicated.
**API:** `GET /stream` (SSE, `Last-Event-ID`/`since`), `GET /last_event`. **Desktop:** the dot
in the sidebar header.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`watch` follows; no reconnect) |

### SRV-005 · Update or restart the server

**Behaviour.** Compare the client's version with the server's and offer: update the server
(upload the bundled server), restart (a newer one is installed), update the package, or
update the app. Chats keep running. **Accept when** each of the four states shows its own
message and action, and after an update the versions match.
**API:** `GET /whoami`, `PUT /server/update/{file}`, `POST /server/update`, `POST /server/restart`. **Desktop:** sidebar banner; Settings → Server.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ◐ (show the state and offer restart; a phone carries no server binary) | n/a |

### SRV-006 · First-run gates

**Behaviour.** After connecting, a client with no provider asks you to add a model first, and
with no project asks you to create one, before showing chats. **Accept when** each gate
appears only while its condition holds and disappears as soon as it's met. **API:**
`GET /providers`, `GET /projects`. **Desktop:** main window (Main.qml:58-59,152-200).

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

---

## CHAT: chats and the sidebar

### CHAT-001 · Project and chat tree

**Behaviour.** The sidebar lists projects; under each, its main chat and its helpers (nested),
each with its title and state glyph (working, needs you, queued, idle, done, stopped,
error). The project row counts working agents and items needing you; projects collapse.
**Accept when** states update live from events; counts match; collapsing is remembered.
**API:** `GET /projects`, `GET /threads`, `GET /projects/{id}/threads`. **Events:** `thread`, `status`, `thread_deleted`, `project`, `project_deleted`. **Desktop:** sidebar.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`chats`) |

### CHAT-002 · Open a project (warm the coordinator)

**Behaviour.** Opening a project fetches (or creates) its main chat and starts its container
ahead of the first message. **Accept when** opening a project calls the endpoint once and
shows the coordinator's chat.
**API:** `POST /projects/{id}/main`. **Desktop:** click a project.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### CHAT-003 · Start a plain chat or a coordinator chat

**Behaviour.** Create a chat in a project, optionally with a model, title and first message
(with a grant). **Accept when** the new chat appears and opens.
**API:** `POST /projects/{id}/threads` (`kind` chat or orchestrator). **Desktop:** the
project's chat opens on creation.

| Desktop | Android | sbctl |
|---|---|---|
| ◐ (the app opens the main chat; a top-level chat made through the API doesn't show in its sidebar) | ☐ | ✅ (`chat new`) |

### CHAT-004 · Read a chat's history

**Behaviour.** Load a chat's stored events and render them; then follow live events.
**Accept when** a reopened chat shows the same transcript as before, including attachments,
artifacts and cards, after an app restart.
**API:** `GET /threads/{id}`, `GET /threads/{id}/events`. **Desktop:** select a chat.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`log`) |

### CHAT-005 · Switch between chats by keyboard

**Behaviour.** Previous / next chat. **Desktop:** Ctrl+↑ / Ctrl+↓. **Accept when** the shortcut moves through the sidebar's visible chats (project chats, agents, opened archives) in order, wrapping around at both ends. (Main.qml:61-67)

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | n/a (touch navigation) | n/a |

### CHAT-006 · Stop a chat, or a chat and its helpers

**Behaviour.** Halt the agent's turn; "tree" also halts all helpers. Pending ask-mode requests
are denied and the turn's grant ends. **Accept when** the status turns stopped for every chat
in scope.
**API:** `POST /threads/{id}/stop` (with tree). **Events:** `status`. **Desktop:** ■ in the
header, Ctrl+. / Ctrl+Shift+.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`stop [--tree]`) |

### CHAT-007 · Rename a chat

**Behaviour.** Helpers get a title from their task automatically; a chat can be renamed.
**API:** `PATCH /threads/{id}` (`title`). **Events:** `thread`. **Accept when** a rename shows everywhere the chat's title appears, on every connected client. **Desktop:** not offered (automatic titles only).

| Desktop | Android | sbctl |
|---|---|---|
| ◐ (automatic titles; no rename control) | ☐ | n/a |

### CHAT-008 · Status pill, branch and context gauge

**Behaviour.** The chat header shows the state (Working, Ready, Stopped…), the branch, the
machine when it isn't this one, context used / context size and tokens per second (time to
first token and compactions on hover). **Accept when** values update during a turn.
**API:** `GET /threads/{id}` (`stats`). **Events:** `status`, `chat_stats`.
**Desktop:** chat header.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### CHAT-009 · Unread marks

**Behaviour.** A final answer, a question or a helper's report in a chat that isn't open marks
it unread (bold in the sidebar); opening it clears the mark. Unread is kept in memory only.
**Events:** `assistant_text`, `question`, `subagent_finished`. See the
[client contract](client-contract.md). **Accept when** an event in a closed chat bolds it and opening the chat clears it; nothing is stored on the server. **Desktop:** sidebar rows.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### CHAT-010 · Search the archive

**Behaviour.** The archive under each project is collapsed; opening it shows a search box over
archived chats (newest first). **API:** `GET /projects/{id}/threads`. **Accept when** the archive opens collapsed, and typing filters archived chats by title or role (case-insensitive), newest first, at most 50 shown. (backend.cpp:784-796) **Desktop:** sidebar → Archived · N.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`chats` lists all) |

---

## TRANS: transcript

### TRANS-001 · Streaming answers

**Behaviour.** The agent's answer streams as it's written, then settles into the final text,
rendered as markdown (plain text only; no remote content). **Accept when** deltas appear live
and the final text replaces them without flicker or duplication.
**Events:** `assistant_delta`, `assistant_text`. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`watch`, final text) |

### TRANS-002 · Tidy folding of steps

**Behaviour.** Each run of tool calls and thinking folds into one line: live ("what it's
doing now" with elapsed time) while working, then a summary such as "Read 1 file · ran 2
commands · 7s" or "Thought for 4s". **Accept when** the summary counts match the steps and
categories of the [client contract](client-contract.md).
**Events:** `tool_call`, `tool_progress`, `reasoning`, `reasoning_delta`, `run_started`, `run_finished`. **Desktop:** default transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### TRANS-003 · Debug view

**Behaviour.** A local preference shows every tool call (kind icon, ✓/✕, expandable input and
output) and every thought. **Accept when** toggling it re-renders the open chat both ways.
**Desktop:** Settings → Chat → Show every tool call and thought.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`log` shows all) |

### TRANS-004 · System lines

**Behaviour.** One-line notices: saved to memory, context compacted (expandable summary),
switched model, rate limited, start hook result, blocked network host, warnings and errors.
**Events:** `memory_write`, `context_compacted`, `handoff`, `rate_limited`, `start_hook`, `egress_blocked`, `warning`, `error`. **Accept when** each event type renders as its own one-line notice with the right icon, and the compaction line expands to the summary. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

### TRANS-005 · Media from agents

**Behaviour.** Files an agent attaches: images inline (tap for full size), videos play in
place (loaded on demand), other files as cards that open only when inert (image, PDF, text),
else are saved. **Events:** `media`. **API:** `GET /blobs/{sha}`. **Tools:** `attach`. **Accept when** images show inline, videos load only on tap, and a non-inert file is saved rather than opened. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (prints the name) |

### TRANS-006 · Copy messages

**Status:** `in review` (branch `worktree-agent-aae02617777400e07`).
**Behaviour.** A copy button on every message (yours and the agent's). **Accept when** the copy button puts the message's text on the clipboard and confirms it. **Desktop:** hover a message.

| Desktop | Android | sbctl |
|---|---|---|
| ◐ (in review) | ☐ | n/a |

### TRANS-007 · Code blocks

**Status:** `in review` (branch `worktree-agent-aae02617777400e07`).
**Behaviour.** Answers split into prose and code; code blocks highlighted in-house, with a
copy button, recoloured with the theme, and long minified lines handled without stalling.
See the [client contract](client-contract.md). **Accept when** code renders in its own block with highlighting and a working copy button, and very long minified lines don't freeze the view (limits in the [client contract](client-contract.md)). **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ◐ (in review) | ☐ | n/a |

### TRANS-008 · Working indicator and activity

**Behaviour.** While a chat works, a footer shows bouncing dots and what the agent is doing now
(the latest step's stage, "Thinking", or "Working"). The view sticks to the bottom while you
are near it, and offers a **Latest** pill when you've scrolled up.
**Events:** `tool_progress`, `reasoning_delta`, `assistant_delta`, `run_finished`, `status`. **Accept when** the footer follows the latest step and disappears when the turn ends; scrolling up stops auto-scroll and shows Latest. **Desktop:** under the transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### TRANS-009 · Suggestions in an empty chat

**Behaviour.** An empty chat (not a helper's) shows four suggested first tasks; tapping one
puts it in the composer to edit or send. (ChatPane.qml:323-347) **Accept when** tapping a suggestion fills the composer without sending. **Desktop:** empty project chat.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

---

## HELP: coordinator and helpers

### HELP-001 · The lean coordinator

**Behaviour.** Each project has one coordinator (main chat) with no checkout that plans,
delegates, integrates through helpers and reports. **Accept when** the client marks the main
chat as such and never offers actions that don't apply to it (Mark done, delete).
**Tools:** `spawn_agent`, `wait_for_messages`, `team_status`, `send_message`, `accept`, `mark_done`. See [Projects, the coordinator and helpers](../concepts/projects-and-agents.md). **Desktop:** the project's row in the sidebar opens it.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

### HELP-002 · Helper cards

**Behaviour.** In the parent's chat, each helper is a card: title, role, model, task, state,
progress bar and current step from its todo list, "Reported back", a **push allowed** chip
when the coordinator passed on your grant, and **Mark done** on hover. Tapping opens the
helper. **Accept when** cards update live from the helper's events.
**Events:** `subagent_started`, `subagent_finished`, `todo_update` (helper's), `status`, `thread`. **API:** `GET /threads/{id}` (each helper's todos). **Desktop:** cards in the parent's transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`chats` tree) |

### HELP-003 · Messages between agents

**Behaviour.** Agent messages and reports appear in both chats as framed cards ("A → B ·
report"). **Events:** `agent_message`. **Tools:** `send_message`, `report`. **Accept when** a report and a forwarded message appear in both chats, with sender and recipient. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

### HELP-004 · Talk to a helper; relay to the coordinator

**Behaviour.** You can message any helper; it acts on it after its current step. The
coordinator gets a copy (no grant), and the helper's chat shows "Shared with the
coordinator…". **Events:** `user_message`, `relayed`, `interjected`. **API:** `POST /threads/{id}/messages`. **Accept when** a message to a helper is delivered mid-task and the helper's chat shows the shared note. **Desktop:** open the helper in the sidebar and type.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`send`) |

### HELP-005 · Accept into the project base

**Behaviour.** The coordinator fast-forwards `sb/main` to a helper's reported work, all or none; tampered bases and rewound branches are put back with a warning. **Tools:** `accept`. **Events:** `warning`, `error`. See [Branches](../concepts/branches-and-base.md). **Accept when** a client shows the coordinator's accept results and tamper warnings as ordinary messages and error lines. **Desktop:** nothing to do (server and agent).

| Desktop | Android | sbctl |
|---|---|---|
| n/a (server) | n/a (server) | n/a (server) |

### HELP-006 · Choose a helper's model

**Behaviour (shipped).** `spawn_agent` takes an exact model id; without one the helper inherits. **Status of "by name":** `in progress`: fuzzy names, ambiguity refused with a list. See
[Choose a model for a helper](../how-to/helper-model.md). **Accept when** a helper card shows the model the helper actually runs on. **Desktop:** helper cards show the model.

| Desktop | Android | sbctl |
|---|---|---|
| n/a (server) | n/a (server) | n/a (server) |

---

## PLAN: todos and the plan panel

### PLAN-001 · Live plan panel

**Behaviour.** The open chat's todo list floats beside the transcript: "N of M done", a bar,
items with states, the current one highlighted; collapses to a pill; open/collapsed state
kept locally. **Accept when** edits animate in place, and a narrow screen shows the pill
first. **Events:** `todo_update`. **API:** `GET /threads/{id}` (`todos`). **Desktop:** floating card at the top right of the transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`watch` prints todo changes) |

### PLAN-002 · Team plan fallback

**Behaviour.** A chat with no todo list of its own but with helpers shows **Helpers** as its
plan: one item per helper; reported/done → completed, error/stopped → cancelled, idle →
pending, else in progress. See [Todos and the plan panel](../concepts/todos-and-plan.md). **Accept when** a chat without todos but with helpers shows a Helpers list whose states follow the mapping. **Desktop:** plan panel.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

---

## COMP: composer and attachments

### COMP-001 · Send a message

**Behaviour.** Enter sends, Shift+Enter makes a new line; a message to a busy agent is
delivered after its current step (the placeholder says so). **Accept when** a failed send
shows "Not sent" with the reason and keeps the text.
**API:** `POST /threads/{id}/messages`. **Events:** `user_message`. **Desktop:** the composer at the bottom of a chat.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`send`) |

### COMP-002 · Push and PR grant chips

**Behaviour.** When the text mentions push, publish, PR, MR, pull or merge request, show
**Allow: push · open PR/MR**, both off; PR turns push on; chips reset when switching chats.
The grant is sent with the message. **Accept when** words alone never set a grant.
**API:** `POST /threads/{id}/messages` (`grant`). See
[Grants and approvals](../concepts/grants-and-approvals.md). **Desktop:** chips in the composer's toolbar.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`--allow push,pr`) |

### COMP-003 · Attach files

**Behaviour.** Add files by picker, drag and drop, or paste; each uploads at once with
progress; remove deletes it on the server; >20 MB, folders and empty files show an error and
block sending; Enter while uploading sends when done; at most 10 files and 50 MB a message.
**API:** `POST /threads/{id}/attachments?name=`, `DELETE /threads/{id}/attachments/{sha}`, `POST /threads/{id}/messages` (`attachments`). See [Attachments](../concepts/attachments.md). **Accept when** each limit and error state above behaves as described, and a removed file is gone from the server. **Desktop:** paperclip, drag and drop, Ctrl+V.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ (API only) |

### COMP-004 · Sent attachments in the transcript

**Behaviour.** A sent message shows its images as a grid (tap for full size) and other files
as cards (open or save), also after a restart. **Events:** `user_message` (`attachments`). **API:** `GET /blobs/{sha}`. **Accept when** sent attachments render the same after an app restart. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### COMP-005 · Switch model

**Behaviour.** Pick another model for the chat; models without tool calling are marked "chat
only"; chips show tools, vision, reasoning and context size. **API:** `GET /models`, `PATCH /threads/{id}` (`model_id`). **Events:** `handoff`. **Desktop:** model chip; Ctrl+K. **Accept when** the picker lists models by provider with their chips, and switching shows a Switched model line.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`model`) |

---

## SKILL: skills

### SKILL-001 · Run a skill with /name

**Behaviour.** Typing `/` at the start of a message opens the project's skills (filter, ↑/↓, Tab/Enter completes, Esc closes); a sent `/name …` is expanded by the server and the message shows a **skill /name** chip. An unknown `/word` is plain text. **API:** `GET /projects/{id}/skills`, `POST /threads/{id}/messages`. **Events:** `user_message` (`skill`). **Tools:** `skill`. **Accept when** the picker lists the project's skills with filtering and keys as described, and a sent skill message shows the chip. **Desktop:** type / in the composer.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`send "/name"`) |

### SKILL-002 · Manage skills

**Behaviour.** List, view, create, edit and delete project skills; built-in skills are
read-only and can be copied to the project (the copy replaces them). **API:**
`GET /projects/{id}/skills`, `GET`/`PUT`/`DELETE /projects/{id}/skills/{name}`. **Events:** `skill_saved`, `skill_deleted`. **Desktop:** side panel → Skills (Ctrl+Shift+K). **Accept when** built-in skills can't be edited, a copy replaces them, and an edit made from a stale version is refused.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`skills`, `skill save`, `skill rm`) |

### SKILL-003 · Approve a skill an agent wants to save

**Behaviour.** The card shows the whole skill; **Save skill** is enabled only after a long one
was read in full; nothing is saved if it changed after the agent asked.
**Events:** `approval` (`action: skill_save`), `approval_resolved`. **API:** `POST /inbox/{id}/answer`. **Tools:** `skill_save`. **Accept when** Save stays disabled until the whole skill has been seen, and Decline saves nothing. **Desktop:** the card in the chat and in Needs you.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`watch` + `approve`) |

### SKILL-004 · Ask the agent to write the bootstrap script

**Behaviour.** A button next to the bootstrap script starts `/bootstrap` in the project's
chat. **Desktop:** Project settings → Bootstrap script → Ask the agent. **Accept when** the button sends /bootstrap to the project's chat.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`send "/bootstrap"`) |

---

## ART: artifacts

### ART-001 · Artifact cards and links

**Behaviour.** Creating or updating an artifact shows a card (title, kind, version); deleted
ones show as deleted; `[Title](artifact:<id>)` links open the artifact, only within the current project. **Events:** `artifact`, `artifacts_deleted`. **Accept when** a card appears for each create or update, and an artifact link opens the panel. **Desktop:** transcript; side panel.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

### ART-002 · View an artifact

**Behaviour.** Markdown and plans render as text; mermaid and HTML render in a sandbox with
no network (source view available; links show their address with "Open in browser"); step
through versions. **API:** `GET /artifacts/{id}?version=`. **Accept when** an HTML artifact can't load anything from the network, and version arrows step through history. **Desktop:** side panel → Artifacts (Ctrl+Shift+A).

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`artifact <id>`, text) |

### ART-003 · Edit an artifact

**Behaviour.** Edit and save with the version you started from; a stale save is refused with a
conflict notice. **API:** `PUT /artifacts/{id}` (`base_version`). **Events:** `artifact`.
**Desktop:** pencil, Ctrl+S. **Accept when** a save made from an old version shows the conflict and keeps your text.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### ART-004 · Artifacts browser

**Behaviour.** Search title and content, filter by kind, sort (updated, created, title, size;
asc/desc), multi-select and delete permanently (up to 1,000 at once, with a second
confirming click). **API:** `GET /projects/{id}/artifacts`, `POST /projects/{id}/artifacts/delete`, `DELETE /artifacts/{id}`. **Desktop:** Ctrl+Shift+F. **Accept when** search, filters and sort combine, and deletion needs a second click.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`artifacts`, `artifact rm`) |

### ART-005 · Agent cleanup on request

**Behaviour.** A top-level agent deletes artifacts only in a turn your message started, and
says what it deleted and why. **Tools:** `artifact_list`, `artifact_search`, `artifact_delete`. **Events:** `artifacts_deleted`. **Accept when** the client renders the agent's deletion line (what and why). **Desktop:** nothing to do (agent tools).

| Desktop | Android | sbctl |
|---|---|---|
| n/a (server) | n/a (server) | n/a (server) |

---

## CHG: changes and review

### CHG-001 · Changes on a chat's branch

**Behaviour.** What the chat committed on its branch, per repository and file, compared with
the default branch; refreshed after each turn. **API:** `GET /threads/{id}/changes`.
**Desktop:** side panel → Changes (Ctrl+Shift+D). **Accept when** the list matches the chat's commits per repository and refreshes after a turn.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### CHG-002 · Inline review comments on diffs

**Status:** `planned` (design only). **Behaviour.** Comment on diff lines in a helper's Changes tab, one at a time or as a batched
review; the agent amends and replies per comment with `switchboard_review_reply`; threads stay
anchored with open / replied / resolved / outdated states. **Accept when** a comment stays attached to its line across new commits, and each thread shows its state. **Desktop:** helper's Changes tab (planned).

| Desktop | Android | sbctl |
|---|---|---|
| ☐ | ☐ | ☐ |

---

## MEM: memory

### MEM-001 · Browse, search and edit memory

**Behaviour.** List memory files, search them (words, and meaning with an embedding model),
read, edit and save, add a note, delete a note (not `MEMORY.md`). **API:** `GET /projects/{id}/memory`, `GET`/`PUT`/`DELETE /projects/{id}/memory/{path}`, `GET /projects/{id}/memory-search`. **Desktop:** side panel → Memory (Ctrl+Shift+M). **Accept when** MEMORY.md is listed first and can't be deleted, and a save from another device shows up.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`memory`: read only) |

### MEM-002 · Agents save decisions

**Behaviour.** Agents save your decisions as rules without being asked and say "Saved to
memory"; the chat shows a line. **Events:** `memory_write`. **Tools:** `memory_edit`, `memory_write`, `memory_search`, `memory_read`, `memory_list`. **Accept when** a memory_write event shows a Saved to memory line with the file and reason. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

### MEM-003 · Memory search by meaning

**Behaviour.** Pick an embedding model; progress "N of M passages embedded". **API:**
`GET`/`PUT /memory-search`. **Desktop:** Settings → Models → Memory search. **Accept when** the progress count updates while embedding runs.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### MEM-004 · Memory hygiene

**Status:** `in progress`. Near-duplicate check on writes, a weekly or size-triggered tidy
helper, rules never dropped without asking, revertable. See
[Memory hygiene](../concepts/memory-hygiene.md). **Accept when** a tidy run's changes can be reverted and no rule disappears without a question. **Desktop:** to be defined with the branch.

| Desktop | Android | sbctl |
|---|---|---|
| ☐ | ☐ | ☐ |

---

## PROJ: projects and project settings

### PROJ-001 · Create and edit a project

**Behaviour.** Name, repositories (URL, or picked from GitHub/GitLab with search), bootstrap
script, start hook, variables, commands and edits (run freely / ask first), runs on (labels),
network (open / allowlist with presets / none), default model, fallback model. **API:**
`POST /projects`, `GET`/`PATCH /projects/{id}`, `GET /presets`, `GET /connections/{id}/repos`. **Desktop:** Ctrl+N; Ctrl+, (project settings). **Accept when** every field round-trips (create, reopen, same values) and invalid input shows the server's error.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`project create/set/show/list`) |

### PROJ-002 · Secrets

**Behaviour.** Add write-only secrets with a scope (chat, start, build); delete them; values
never shown again and masked everywhere. **API:** `PUT`/`DELETE /projects/{id}/secrets/{name}`. **Accept when** a value is never displayed after saving and deleting removes it. **Desktop:** Project settings → Secrets.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`project secret`; no delete) |

### PROJ-003 · Build the project image

**Behaviour.** Show build status (ready · hash, building, failed, not built) and the log;
Rebuild. **API:** `POST /projects/{id}/build`. **Events:** `build`, `build_log`. **Accept when** the status follows build events live and Rebuild forces a new build. **Desktop:** Project settings → Bootstrap script → Rebuild.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`project build`) |

### PROJ-004 · Scheduled runs

**Behaviour.** Add a schedule (preset times or cron), run now, delete; next run and last
error shown. **API:** `GET`/`POST /projects/{id}/schedules`, `PUT`/`DELETE /schedules/{id}`, `POST /schedules/{id}/run`. **Events:** `schedule_ran`. **Note:** being replaced by Automations (`AUTO-*`, see Automations (`how-to/automations.md`) <!-- link when it lands -->). **Accept when** a schedule shows its next run, Run now starts a helper, and a failure shows once. **Desktop:** Project settings → Scheduled runs.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`schedule`) |

### PROJ-005 · Delete a project

**Behaviour.** Confirm, then everything goes here and on every machine. **API:**
`DELETE /projects/{id}`. **Events:** `project_deleted`. **Accept when** deletion needs confirmation and the project disappears from every client. **Desktop:** Project settings → Delete project.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`project rm`) |

---

## MODEL: providers and models

### MODEL-001 · Add and remove providers

**Behaviour.** Self-hosted (URL, optional key), Anthropic, OpenAI, Google (key; link to the
vendor's key page); refresh the model list; remove. **API:** `GET`/`POST /providers`, `DELETE /providers/{id}`, `POST /providers/{id}/refresh`. **Desktop:** Settings → Models. **Accept when** a vendor provider without a key is refused with the server's message.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`provider`) |

### MODEL-002 · Test a model

**Behaviour.** Run the capability test and show tools / vision / reasoning chips. **API:**
`POST /models/test`. **Accept when** the chips reflect the test result after it finishes. **Desktop:** Settings → Models → Test.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`models --test`) |

### MODEL-003 · Context size and prices

**Behaviour.** Set a model's context size and its input, cached and output prices. **API:**
`PATCH /models/{id}`. **Accept when** values outside the server's ranges are refused and saved values show on the model's row. **Desktop:** Settings → Models → price tag and ctx field.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### MODEL-004 · Rate-limit fallback

**Behaviour.** A chat switches once to the project's fallback model when its provider keeps
limiting it. **Events:** `rate_limited`, `handoff`. **Accept when** the rate-limited and switched-model lines appear in the chat. **Desktop:** Project settings → When its provider keeps limiting requests.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`project set --fallback-model`) |

### MODEL-005 · OpenRouter

**Status:** `in progress`. OAuth PKCE or pasted key; searchable model list with prices. See
[Connect OpenRouter](../how-to/openrouter.md). **Accept when** both connection paths end with the provider's models listed and searchable. **Desktop:** Settings → Models (planned).

| Desktop | Android | sbctl |
|---|---|---|
| ☐ | ☐ | ☐ |

---

## GIT: Git hosts, pushes and PRs

### GIT-001 · Connect GitHub

**Behaviour.** Create a private GitHub App in the browser, install it, and see the connection
turn ready. **API:** `POST /connections/github` (returns the browser URL), `GET /connections`, `/connect/github/*`. **Events:** `connection`. **Accept when** the steps advance on their own once the app is installed, and repositories become pickable. **Desktop:** Settings → Git connections → GitHub.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### GIT-002 · Connect GitLab

**Behaviour.** gitlab.com or self-hosted (https); open the token page with scopes pre-filled;
paste the token. **API:** `POST /connections/gitlab`. **Accept when** a bad token shows the server's error and a good one shows the account and repository count. **Desktop:** Settings → Git connections → GitLab.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### GIT-003 · Remove a connection

**Behaviour.** Delete a GitHub or GitLab connection; the server also drops what it cached
for it (repository lists, installations). **API:** `DELETE /connections/{id}`. **Accept when** the connection disappears from the list on every client. **Desktop:** Settings → Git connections.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### GIT-004 · Push and pull request results

**Behaviour.** Cards for "Pushed … to …" and "Opened pull request #N" (or merge request) with
a link. **Events:** `pushed`, `pull_request`. **Tools:** `push_branch`, `open_pull_request`. **Accept when** each card links to the remote branch or pull request. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

---

## MACH: machines

### MACH-001 · Machine list

**Behaviour.** Each machine with online state, labels, load (N of capacity chats), Runs chats
switch, Edit, Remove. **API:** `GET /machines`. **Events:** `machines`.
**Desktop:** Settings → Machines. **Accept when** online state and load update while the screen is open.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`machine list`) |

### MACH-002 · Add a machine

**Behaviour.** Name, labels, then set up over SSH (SRV-002) or show the one-time token and
install command. **API:** `POST /machines`. **Accept when** the token is shown exactly once and the new machine appears online after install. **Desktop:** Settings → Machines → Add a machine.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ◐ (by hand only: show token and command) | ✅ (`machine add`) |

### MACH-003 · Edit, drain, resume, remove

**Behaviour.** Rename a machine, change its labels or capacity (1–256), turn Runs chats
off (drain) or on (resume), and remove it when idle or at once. **API:** `PATCH /machines/{id}` (name, labels, capacity, state), `DELETE /machines/{id}[?force=1]`. **Accept when** draining stops new chats there, and removal shows removing when idle until it's gone. **Desktop:** Settings → Machines → Edit, Runs chats, Remove.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`drain`, `resume`, `rm`; no edit) |

### MACH-004 · Live machine usage

**Behaviour.** CPU, memory, swap, disks, Docker and host facts, refreshed while open.
**API:** `GET /machines/{id}/usage`. **Accept when** the values refresh every few seconds while open and stop when closed. **Desktop:** Settings → Machines → ⓘ.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### MACH-005 · Load-aware placement

**Status:** `in progress`. See [Where chats run](../concepts/placement.md). **Accept when** the chat shows why it started where it did (once merged). **Desktop:** nothing to do (server).

| Desktop | Android | sbctl |
|---|---|---|
| n/a (server) | n/a (server) | n/a (server) |

---

## NOTIF: Needs you

### NOTIF-001 · Needs you inbox

**Behaviour.** Everything waiting for you across projects: push/PR approvals (exact commit),
ask-mode command/edit requests, questions, skill saves. A count in the sidebar footer.
**API:** `GET /inbox`, `POST /inbox/{id}/answer`. **Events:** `approval`, `question`, `approval_resolved`, `answer`. **Desktop:** Ctrl+I; "N needs you" badge. **Accept when** the count matches pending items and answering removes the item on every client.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`inbox`, `approve`, `deny`, `answer`) |

### NOTIF-002 · Approval cards in the chat

**Behaviour.** The same approvals as cards in their chat, with Approve/Deny (Allow/Deny for
ask mode), showing the result afterwards. **Accept when** the card names the exact commit for pushes and shows the outcome after an answer. **Desktop:** transcript.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`watch`) |

### NOTIF-003 · Question cards

**Behaviour.** `choice` (2–6 options, one tap answers; recommendation marked), `multi` (tick and Send), `confirm` (Yes/No), `text`; "Something else…" for your own words unless turned off; the answered card keeps your choice. **Tools:** `ask_user`. **Events:** `question`, `answer`. **Accept when** the answer is checked by the server and the card keeps the chosen option. **Desktop:** transcript and Needs you.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`answer`) |

### NOTIF-004 · Push notifications

**Status:** `planned` (not built). Notify the phone when something needs you or a job
finishes. **Accept when** a phone is notified of a new approval or question. **Desktop:** n/a.

| Desktop | Android | sbctl |
|---|---|---|
| n/a | ☐ | n/a |

---

## LIFE: done, archive, retention, deletion

### LIFE-001 · Archive and restore

**Behaviour.** Archive a chat; helpers archive themselves when finished; "Archived · N"
collapsed with search; a message brings a chat back. **API:** `PATCH /threads/{id}` (`archived`). **Events:** `thread`. **Accept when** archiving moves the chat under Archived and a message brings it back. **Desktop:** hover a chat in the sidebar.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### LIFE-002 · Mark done

**Behaviour.** From the helper's header or card; refused with 409 and a list of unsaved work
("Keep it" / "Discard and mark done" with confirm); never offered for the main chat.
**API:** `POST /threads/{id}/done[?discard=1]`. **Events:** `chat_done`, `thread`. **Tools:** `mark_done`. **Accept when** a refusal lists the unsaved files per repository and discard needs a confirmation. **Desktop:** helper header → Mark done; hover a helper card.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ (API only) |

### LIFE-003 · Delete a chat

**Behaviour.** Hover trash, second click confirms (a second click within 500 ms is ignored);
not for the main chat. **API:** `DELETE /threads/{id}`. **Events:** `thread_deleted`. **Accept when** a double click can't delete and the main chat has no delete control. **Desktop:** hover a chat in the sidebar → trash.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`rm`) |

### LIFE-004 · Delete archived chats in bulk

**Behaviour.** Older than 90 (default), 30 or 7 days, or all; skips trees with members brought
back; reports what was deleted and skipped. **API:**
`POST /projects/{id}/archive/delete`. **Events:** `archive_deleted`. **Accept when** the result notice reports deleted and skipped chats. **Desktop:** hover Archived · N → Delete archived chats….

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### LIFE-005 · Retention

**Behaviour.** Delete archived chats after N days (off by default); never unsaved or
unaccepted work. **API:** `GET`/`PUT /settings/retention`. **Desktop:** Settings → Chat. **Accept when** the value round-trips and a custom value outside 1–365 is refused.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

---

## SET: app settings and usage

### SET-001 · Usage

**Behaviour.** Tokens per project and model for today / 7 / 30 days, with costs for priced
models. **API:** `GET /usage`. **Desktop:** Settings → Usage. **Accept when** the totals match the server's report for each period.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ☐ |

### SET-002 · Local preferences

**Behaviour.** Kept on the device, not the server: server address, debug view, plan panel
open/collapsed, and other UI state listed in the [client contract](client-contract.md). **Accept when** these preferences survive an app restart and never reach the server. **Desktop:** various (see the client contract).

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### SET-003 · Keyboard shortcuts and help

**Behaviour.** F1 shows the shortcuts. See [Keyboard shortcuts](keyboard-shortcuts.md). **Accept when** every shortcut on the help screen works. **Desktop:** F1 or Ctrl+/.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | n/a | n/a |

### SET-004 · Theme and language

**Behaviour.** The desktop app follows the system theme (Omarchy) live and its language
file; right-to-left languages mirror the layout. **Accept when** a theme change applies while the app runs (the desktop watches the theme files). (theme.cpp:14-28) **Desktop:** automatic.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ (follow the system theme and language) | n/a |

---

## BACK: backups

### BACK-001 · Encrypted backups to S3

**Status:** `in progress`. Opt-in (off by default); AES-256-GCM archive of the database,
memory, mirrors, blobs and machine identities; schedules; retention; verify. See
[Back up and restore](../how-to/backup-restore.md). **Accept when** a backup can be verified and restored on a fresh server. **Desktop:** to be defined with the branch (Settings).

| Desktop | Android | sbctl |
|---|---|---|
| ☐ | ☐ | ☐ |

### BACK-002 · Restore

**Status:** `in progress`. From the CLI, or from the app's first-run screen. **Accept when** a restored server shows the same projects, chats and secrets. **Desktop:** first-run screen (planned).

| Desktop | Android | sbctl |
|---|---|---|
| ☐ | n/a | ☐ |

---

## SEC: client-side safety

### SEC-001 · Fetch only the server

**Behaviour.** A client loads images and files only from the server's blobs; remote images in
agent markdown become links; links carrying credentials are refused; redirects aren't
followed; non-web links don't open. **Accept when** agent text pointing at any other host fetches nothing. **Desktop:** everywhere agent content is shown.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### SEC-002 · Sandbox previews

**Behaviour.** HTML and mermaid artifacts render with no network access. **Accept when** a page that tries to fetch a URL gets nothing and the user is offered the address instead. **Desktop:** side panel → Artifacts.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### SEC-003 · Open only inert files

**Behaviour.** Images, PDF and text open directly; anything else is saved, not executed. **Accept when** tapping an executable or archive saves it and shows where. **Desktop:** attachment and media cards.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### SEC-004 · Play well with the cross-site guard

**Behaviour.** Requests carry no cross-site `Origin`/`Sec-Fetch-Site`; a client never embeds the
server in a web view that could send such requests from other pages. **Accept when** every write request succeeds against a server with the guard on. **Desktop:** n/a (native client).

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ |

---

## AUTO: automations

Reserved for Automations (a top-level window replacing project schedules, Ctrl+Shift+T). The
items are written by the automations branch; see Automations (`how-to/automations.md`) <!-- link when it lands -->
once it lands.

<!-- source: clients/desktop/src (Main.qml, Sidebar.qml, ChatPane.qml, MessageDelegate.qml, TodoPanel.qml, Settings.qml, ProjectDialog.qml, ArtifactsBrowser.qml, SkillPicker.qml, SkillsEditor.qml, MemoryView.qml, MachinesPane.qml, Welcome.qml), cmd/sbctl/main.go, internal/api/*.go, internal/core/tools.go; see each linked page for line-level sources -->
