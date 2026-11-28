---
title: Feature inventory
description: Every user-facing capability of Switchboard, with a stable ID, acceptance criteria, the API, events and tools it relies on, and parity across clients.
order: 9
---

# Feature inventory

<!-- This file holds the AUTO entries only; the full inventory is written on the docs branch
and merges with it. Parity: ✅ done · ◐ partly · ☐ not yet · n/a doesn't apply. -->

## AUTO: automations

See [Automations](../concepts/automations.md). REST routes are relative to `/api/v1`.

### AUTO-001 · Automations screen across projects

**Behaviour.** One screen lists automations across projects, filtered to the open project by
default (or all projects, grouped by project, or one project), searchable by name and
instructions. Each row shows an on/paused switch, the name, the timetable in words, the next
run ("next in 5 h" within a day, else "next Mon 09:00"; "Paused"; "Running now"), and the last
run's outcome (ok, failed, couldn't start, skipped, nothing if never ran). Agent-made rows
carry a bot mark ("Created by the coordinator, approved by you on <date>"). Rows sort running
first, then by next run, paused last. Empty states: none yet (with an explainer and a
"New automation" button), no matches (Clear), nothing selected. **Accept when** the list
updates live from events without reloading; the filter and search work; the switch on a row
changes only `enabled`, immediately, without touching unsaved edits; the bot mark shows for
`created_by != "user"`.
**API:** `GET /automations?project=<id>` (`{automations, server_tz}`), `PATCH /automations/{id}`
`{enabled}`. **Events:** `automation`. **Desktop:** sidebar row *Automations* (between the brand
row and Projects), `Ctrl+Shift+T`, Project settings → Automations → Open Automations.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`automation list [project]`) |

### AUTO-002 · Create and edit an automation

**Behaviour.** An editor with name, instructions, project (only while new), model (project
default or a tool-capable model), repositories (all, or a subset; hidden for a single-repo
project; at least one, with an All button), Allow push / Allow PR toggles (off by default;
Allow PR switches Allow push on, Allow push off switches Allow PR off), the timetable and
time zone, run as (helper under the coordinator / own chat), notify (never / only when it
needs me / every time) and after the run (archive / keep open). Unsaved changes show a footer
with Discard and Save; switching away while dirty never discards silently. Save sends
`if_rev`: a change made elsewhere meanwhile is reported, not overwritten. Duplicate makes an
unsaved, paused copy "<Name> copy". In a project whose permission mode is *ask*, a note says
runs will wait for approvals. **Accept when** a new automation saved with every field round-trips
through `GET`; an edit with a stale `if_rev` gets 409 and the user is told; invalid input
shows the server's message; the project can't be changed after creation.
**API:** `POST /automations` (201), `PATCH /automations/{id}` (partial, `if_rev`), `GET
/automations/{id}`. **Events:** `automation` (`created`, `updated`). **Desktop:** Automations
screen → New (`Ctrl+N`), select a row, Save (`Ctrl+S`), ⋯ → Duplicate (`Ctrl+D`).

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`automation add`, `automation set`) |

### AUTO-003 · Timetables: presets, once, cron, time zones

**Behaviour.** When: Once (date and time), Hourly (every 1, 2, 3, 4, 6, 8 or 12 hours at a
minute), Daily, Weekdays, Weekly (one or more days), Monthly (a day 1–31; a note for days
over 28), or Cron. A cron that fits a preset opens as that preset; anything else as Cron.
Switching presets carries time and days over. A time zone picker (IANA ids, type to filter)
defaults to the client's zone; rows from before show "Server time (<zone>)". A preview always
shows the timetable in words and the next three runs from the server, with the local time
added when the zone differs from the client's. The server refuses anything more often than
every 15 minutes, a cron that never comes round, an unknown zone, and a one-off in the past.
**Accept when** each preset produces the cron in the [concept table](../concepts/automations.md#timetables)
and reads back as the same preset; the preview updates within a moment of a change; an
invalid timetable shows the server's message and disables Save; a one-off switches itself
off after running.
**API:** `POST /automations/preview` `{cron | once_at, tz}` → `{next: [ms…], describe}` or
`{error}` (always 200). **Desktop:** editor → Setup → When.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`automation preview`) |

### AUTO-004 · Runs: start, overlap, repositories, modes

**Behaviour.** A due automation starts a run: a helper under the project's main chat
(`automation_ran` in the coordinator's chat: "<Name> started" + Open chat) or a chat of its
own. A run's chat carries `automation` (its automation's id) and, with a repository subset,
`repos`; only those repositories are mounted and checked out. A run due while the previous
one is starting or running is recorded as skipped. A run that can't start is retried every
5 minutes and put in the inbox once (`kind: "automation"`). Run now starts one at once.
**Accept when** a Once automation set two minutes ahead runs at its time and its run shows in
the history; a subset run's `/work` holds only the chosen repositories; a run chat shows a
calendar-clock icon in the sidebar and a chip with the automation's name in its header that
opens the automation; Run now is disabled while there are unsaved changes.
**API:** `POST /automations/{id}/run` → `{thread, run}`. **Events:** `automation_ran`,
`automation` (`run`), `automation_notice`, `thread`. **Desktop:** editor header → Run now
(`Ctrl+Enter`); a row's play button on hover.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`automation run`) |

### AUTO-005 · Run history

**Behaviour.** The Runs tab lists the newest 50 runs: when, trigger (scheduled / run now),
status (finished with its duration, needed you · answered, failed with the error, skipped,
couldn't start with the tries), and Open chat (works for archived chats; "chat deleted" when
it's gone). A running row shows a live lamp and Stop. Older runs are dropped as new ones come;
deleting the automation or its project deletes the history.
**Accept when** a new run appears without reloading; Open chat selects the run's chat and
closes the screen; Stop stops the run's chat.
**API:** `GET /automations/{id}/runs?limit=50`, `POST /threads/{id}/stop`. **Events:**
`automation` (`run`, with `run`). **Desktop:** editor → Runs tab.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`automation runs`) |

### AUTO-006 · Notifications and what happens after a run

**Behaviour.** A run follows its chat: running, done, needs you (it asked a question or waits
for an approval), error, stopped. Notify *attention* tells the user about needs you, error,
stopped and couldn't start; *always* also about finished runs; *never* about none. The
server marks such events `notify: true`. After the run: *archive* archives a finished run's
chat, *keep* leaves it open; a run that needs the user is never archived. The sidebar's
Automations row shows the number of automations whose last run failed or couldn't start as a
red badge, a lamp while any run is going, and the number switched on.
**Accept when** an `automation` event with `notify: true` shows a toast with the name and
outcome (plain text); the badge counts `failing` automations; archive/keep behave as set.
**API:** — **Events:** `automation` (`run`, `notify`), `automation_notice`. **Desktop:** toast;
sidebar Automations row; inbox.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | n/a |

### AUTO-007 · Pause, resume, delete, restore

**Behaviour.** The switch pauses or resumes. Delete is two-step (arm, then confirm within 4
seconds) and removes the automation with its run history. A deleted automation can be
restored from the chat where an agent deleted it, paused, without history.
**Accept when** a paused automation never starts on its own; resuming a timetable counts from
that moment (no catch-up); a restored automation is paused and keeps its definition.
**API:** `PATCH /automations/{id}` `{enabled}`, `DELETE /automations/{id}`, `POST
/automations/restore` `{definition}`. **Events:** `automation` (`paused`, `enabled`,
`deleted`, `restored`). **Desktop:** row switch / Space; editor ⋯ → Pause, Delete (Delete key
arms it).

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`automation pause|resume|rm`) |

### AUTO-008 · Agents create, change, pause and delete automations

**Behaviour.** The coordinator and the user's standalone chats have `automation_list`,
`automation_save`, `automation_pause` and `automation_delete`; helpers and chats an
automation started don't. Everything except listing needs a turn the user's own message
started. `automation_save` never saves: it raises an approval bound to the exact proposal and
the automation's revision, at most 3 waiting per chat; Allow push / PR are never set by it.
The card (`approval` with `action: "automation_save"`) shows create or change (changed fields
old → new, old instructions struck through), name and project, timetable in words with zone
and next runs, repositories, model, mode, notify, the instructions (plain text, 8 lines then
Show all) and "It will run on its own, without you present."; buttons Decline, Review in
editor, Approve. Resolved cards show "Approved · Open automation" or "Declined". Pause and
delete show in the chat as system rows with Resume and Restore. The inbox lists "Approve
automation: <Name>" with Open in chat and Decline (approving happens on the full card).
**Accept when** approving saves exactly what the card showed; a change made to the automation
after the proposal makes approving save nothing (`outcome: "stale"`) and the agent is told;
Review in editor opens the proposal as an unsaved draft and saving it answers the approval
(`outcome: "replaced"`); a helper's or a run's attempt is refused.
**API:** `POST /inbox/{id}/answer` (`approve`/`deny`); `POST`/`PATCH /automations` with
`resolves: <inbox id>`. **Events:** `approval`, `approval_resolved` (`outcome`:
saved/stale/failed/declined/replaced), `automation` (in the agent's chat for pause/delete,
with `by` and `reason`). **Tools:** `automation_list`, `automation_save`, `automation_pause`,
`automation_delete`. **Desktop:** the chat's approval card; inbox.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ◐ (`inbox`, `approve`, `deny`) |

### AUTO-009 · Allow push and pull requests

**Behaviour.** Per automation, user-only toggles: *This automation may push its own branch*
and *…and open a pull request*. A run with them on can push its own branch (and open a PR)
without asking, read live; without them it asks like any chat.
**Accept when** toggling them is possible only from the client (never through an agent's
proposal: the card says they're off); a run's push asks for approval when they're off.
**API:** `allow_push`, `allow_pr` on `POST`/`PATCH /automations`. **Tools:** `push_branch`,
`open_pull_request`. **Desktop:** editor → Setup → What runs.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | ☐ | ✅ (`--allow-push`, `--allow-pr`) |

### AUTO-010 · Scheduled runs from before

**Behaviour.** Schedules became automations unchanged (helper, server time, every repository,
notify attention, archive, no push or PR), marked `legacy`. The project settings show one
Automations row ("3 active · next today 03:00" or "None yet") with Open Automations. A
one-time, dismissible hint in the Automations screen says "Scheduled runs now live here."
`/projects/{id}/schedules` and `/schedules/{id}` keep working.
**Accept when** an old schedule runs at its old times after the upgrade; the hint shows once
per computer.
**API:** `GET`/`POST /projects/{id}/schedules`, `PUT`/`DELETE /schedules/{id}`, `POST
/schedules/{id}/run`. **Desktop:** Project settings → Automations.

| Desktop | Android | sbctl |
|---|---|---|
| ✅ | n/a (old schedules show as automations) | ✅ (`schedule …`) |
