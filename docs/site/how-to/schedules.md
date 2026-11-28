---
title: Schedule runs
description: Have a helper run a task on a timetable, such as nightly dependency updates or a weekly audit.
sidebar_position: 9
tags: [how-to, schedules, automation]
---

# Schedule runs

A **schedule** starts a helper with a task at set times. Each run is an ordinary helper
under the project's coordinator: its own container and branch (starting from the project
base `sb/main`), a title made of the schedule's name and the time, a report back to the
coordinator, and the archive when it's done.

<!-- source: internal/core/schedules.go:13-15,49-76 -->

> **Changing soon:** schedules are being replaced by **Automations**, a top-level window
> (a sidebar row, Ctrl+Shift+T). See Automations (`how-to/automations.md`) and
> its concept page (`concepts/automations.md`) once they land. <!-- link both when they land --> This page describes
> project schedules as they work today.

## Add one in the app

**Project settings (Ctrl+,) → Scheduled runs**:

1. A **name**, for example "Dependency updates".
2. **When**: Every day, Weekdays or Every Monday at a time (like `03:00`), Every hour, or
   **Custom (cron)**.
3. The **task**, written like a message to a helper: *"Update dependencies, run the tests
   and open a PR if they pass."*
4. **Add schedule.**

Each schedule shows its next run, and the last error if a run failed to start. **Run now**
starts it at once. Times are the **server's** local time.

<!-- source: clients/desktop/src/ProjectDialog.qml ("Scheduled runs") -->
<!-- screenshot needed: Project settings → Scheduled runs with one schedule, its next run and Run now -->

## From the terminal

```sh
sbctl schedule add <project-id> --name "Nightly deps" --cron "0 3 * * *" \
  "Update dependencies, run the tests, and report what changed"
sbctl schedule list <project-id>
sbctl schedule run <schedule-id>      # run it now
sbctl schedule rm <schedule-id>
```

To pause a schedule without deleting it, set `"enabled": false` with
`PUT /api/v1/schedules/{id}` (there's no `sbctl` command for that).

<!-- source: cmd/sbctl/main.go:35-36,382-425; internal/api/api.go:285-329 -->

## Cron syntax

Five fields: **minute hour day-of-month month day-of-week**, in the server's local time.

| Example | Means |
|---|---|
| `0 3 * * *` | 03:00 every day |
| `30 9 * * 1-5` | 09:30 on weekdays |
| `0 * * * *` | every hour, on the hour |
| `*/15 8-18 * * 1-5` | every 15 minutes from 08:00 to 18:45 on weekdays |
| `0 6 1 * *` | 06:00 on the 1st of each month |

Fields take `*`, numbers, `a-b` ranges, `/n` steps and comma lists. Sunday is `0` or `7`. As
in cron, when both day fields are restricted, a day matching **either** runs. A timetable that
never comes round within five years is refused.

<!-- source: internal/core/cron.go:10-40; internal/core/schedules.go:17-33 -->

## How runs behave

- The server checks schedules every 20 seconds.
- **Missed runs run once.** A schedule that came due while the server was off runs once when
  it starts, not once per missed time.
- **Failed starts retry** every 5 minutes; the error is shown once on the schedule.
- **No push permission.** A scheduled run carries no grant: if its task pushes or opens a PR,
  you get an approval card for the exact commit. Approve it from **Needs you**.
- In a project set to **Ask me first**, a scheduled helper waits for your approval at each
  command and edit.
- The helper counts towards the project's limit of 4 working helpers.

<!-- source: internal/core/schedules.go:49-108; internal/core/tools.go:488-490 (Spawn passes no grant); clients/desktop/src/ProjectDialog.qml -->
