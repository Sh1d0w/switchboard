---
title: Features
description: Every feature with a stable ID, its behaviour, acceptance criteria, API and client parity.
order: 90
---

# Features

Each feature has a stable ID, so tests, issues and clients can refer to it. Parity says
which clients have it; the Android app is to reach 100% parity with Desktop.

## Placement (where chats run)

See [Where a chat runs](../concepts/placement.md).

### PLACE-001 · A chat stays on its home machine

- **Behaviour:** a chat that has started on a machine starts there again. It moves only when
  that machine is draining, removed, or lacks one of the project's labels. It waits for an
  offline home machine (a minute, then says so). Running chats are never moved to rebalance.
- **Acceptance:**
  - a chat whose home machine is busier than another still starts on its home machine;
  - no `placed` event is recorded for it;
  - draining the home machine makes the next start a placement on another machine.
- **API / events:** `thread.machine_id`; the `thread` event when it changes.
- **Desktop:** chat header, **on <machine>**.
- **Parity:** Desktop ✅ · Android ☐

### PLACE-002 · A new chat starts on the machine with the most room

- **Behaviour:** the candidates are the active, online machines with all of the project's
  labels. A single candidate is used as it is, with no usage read. Otherwise the highest
  score wins:
  - `0.35·cpu + 0.25·memory + 0.10·disk + 0.30·chats`, each headroom from 0 to 1;
  - `+ 0.10` where the project's current image is built;
  - `+ 0.03` where its repositories are;
  - `+ up to 0.03` for the cheaper machine.
  - Ties go to the server, then to the oldest machine.
- **Acceptance:**
  - an idle machine wins over a loaded one;
  - load per core counts, as well as instant CPU;
  - more running chats against capacity lowers the score;
  - with one candidate, no usage is read.
- **API / events:** `placed` event on the chat; `GET /api/v1/threads/{id}` → `placement`.
- **Desktop:** automatic. Settings → Machines describes it.
- **Parity:** Desktop ✅ · Android ☐

### PLACE-003 · Floors and full machines

- **Behaviour:** a machine with less than 5 GiB free on Docker's disk, or less than 1 GiB of
  memory available (as last sampled), is skipped. Machines at capacity come after those
  with room; capacity is a preference, not a limit. If every candidate is below a floor,
  the least short one is used (most disk, then most memory) and a warning is recorded.
  Machines without a recent sample are never skipped.
- **Acceptance:**
  - a low-disk or low-memory machine loses to a busier healthy one;
  - when all are low, the one with the most of what's short wins, and `placed.warning` is
    set;
  - when all are full, the least full wins with no warning;
  - an unsampled machine is neither skipped nor favoured (it counts as half free).
- **API / events:** `placed.warning`; `placement.warning`.
- **Desktop:** a warning icon beside **on <machine>**, and a warning line in the chat.
- **Parity:** Desktop ✅ · Android ☐

### PLACE-004 · Locality: where the image and repositories are

- **Behaviour:** a machine gets a bonus once a chat of the project has started there (image
  built, repositories fetched), and the server once it has built the image. The bonus is
  keyed by the base image, the bootstrap script and the build secrets' names, so changing
  any of them drops it. Marks are removed with the machine, with the project, and for the
  projects a machine's clean-up drops.
- **Acceptance:**
  - between near-equal machines, the one with the current image wins;
  - a much busier machine with the image loses to an idle one without it;
  - after the bootstrap changes, no machine counts as having the image;
  - removing a machine or deleting a project leaves no marks behind.
- **API / events:** `placed.scores[].image`.
- **Desktop:** in the placement tooltip ("its image is built there").
- **Parity:** Desktop ✅ · Android ☐

### PLACE-005 · A price per machine

- **Behaviour:** a machine may have a cost per hour, from 0 to 100000 in any currency (0 or
  unset: costs nothing extra). It adds up to 0.03 to the score, for the cheaper of the
  candidates: a tie-breaker, never worth more than real headroom.
- **Acceptance:**
  - of two equal machines, the cheaper one wins;
  - a cheap machine at 50% CPU loses to an idle expensive one;
  - an unpriced machine beats a priced one when they are otherwise equal;
  - negative, NaN and too-large prices are refused.
- **API / events:** `GET /api/v1/machines` → `price` per machine;
  `PATCH /api/v1/machines/{id}` with `{"price": 0.12}`.
- **Desktop:**
  - Settings → Machines → a machine's **Edit** row: the price field (coins icon,
    "an hour", empty means free);
  - the machine's row shows "N an hour" when it is set.
- **Parity:** Desktop ✅ · Android ☐

### PLACE-006 · Many chats at once spread out

- **Behaviour:** placements are made one at a time. Each counts against its machine as a
  chat:
  - for 90 s;
  - for as long as the chat is still starting (up to 15 minutes);
  - until it runs there (then it counts as running) or its start fails.

  Until a usage sample includes it, it also counts as one busy core and 1 GiB of memory
  (this lowers the score, not the floors).
- **Acceptance:**
  - six chats placed concurrently on two equal machines split 3/3;
  - a chat still building its image after 5 minutes still counts;
  - a failed start stops counting.
- **API / events:** `placed.scores[].slots`.
- **Desktop:** automatic.
- **Parity:** Desktop ✅ · Android ☐

### PLACE-007 · Usage sampling for placement

- **Behaviour:** while two or more machines could take chats, the server takes a light
  reading of each every 30 s: CPU, load, memory and disks, with no Docker counts or sizes,
  and Docker's data root asked at most every 10 minutes. Machines answer the `load`
  command; one that doesn't know it gives its full `usage`. Samples older than 2 minutes
  aren't used. CPU busy is averaged with the previous sample.
- **Acceptance:**
  - with one machine, nothing is read;
  - a repeated, cached reading isn't counted twice;
  - after a gap, a sample isn't smoothed with the old one.
- **API / events:** none (internal). The full reading stays at `GET /api/v1/machines/{id}/usage`.
- **Desktop:** none (the usage sheet in Settings → Machines uses the full reading).
- **Parity:** n/a (server)

### PLACE-008 · Why a chat runs where it does

- **Behaviour:** every placement records a reason: the winner's strongest leads over the
  runner-up, up to three, naming machines it tied with. A single candidate's reason is
  "the only machine available".
- **API / events:**
  - `placed` event (on the chat, stored):
    `{machine, name, reason, warning?, scores: [{machine, name, score, cpu, memory, disk, slots, image, sampled}]}`;
  - `GET /api/v1/threads/{id}` → `placement: {machine, reason, warning}` (the latest);
  - live via `GET /api/v1/stream`.
- **Acceptance:**
  - the reason names the deciding factors (e.g. "CPU 12% busy", "its image is built there",
    "cheaper (0.20 an hour)");
  - reopening the chat, or reloading the chat list, keeps the tooltip.
- **Desktop:** hover over **on <machine>** in the chat header ("on the server" when it runs
  on the server and there was a choice).
- **Parity:** Desktop ✅ · Android ☐
