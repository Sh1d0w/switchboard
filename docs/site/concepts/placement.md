---
title: Where chats run (placement)
description: How Switchboard picks a machine for a new chat today, and the load-aware placement that's coming.
sidebar_position: 14
tags: [concepts, machines]
status: draft
---

# Where chats run (placement)

> **Coming soon.** Load-aware placement is being built on a separate branch. The first
> section describes what the code does **today** (verified); the rest describes the design
> that will replace it. Re-check this page when the branch merges.

## Today: the least busy machine

<!-- source: internal/core/machines.go:303-378 (placeChat, pickMachine, awaitMachine) -->

When a chat's container starts:

1. **A chat stays on its home machine.** Its workspace, uncommitted work and agent session
   live there. If that machine is offline, the chat waits a minute for it, then says so; it
   moves only when the machine is drained or removed, or loses the project's labels. Then it
   starts from its branch on another machine with a hand-off brief, and uncommitted work stays
   behind.
2. **A new chat** goes to the machine with the lowest **running chats ÷ capacity** among
   machines that are active (Runs chats on), online, and have **all** of the project's
   labels. On a tie, this machine (the control plane's) wins.
3. If machines that fit exist but are offline, a new chat waits up to a minute for one to
   reconnect. If none fits, it fails with "no online machine has the labels this project
   needs" or "no machine is available to run this chat".

Capacity is a weight, not a hard cap: a machine at capacity can still get a chat if every
other fitting machine is busier.

## Coming: load-aware placement

<!-- source: design brief (not yet in code); verify against the merged branch -->

The new placement looks at how much room each machine really has, not just how many chats it
runs.

- **Headroom score.** Each fitting machine is scored by its free CPU, free memory, free disk
  and its running chats, from the usage machines already report (the same numbers as
  **Settings → Machines → ⓘ**).
- **Locality bonus.** A machine that already has the project's image and repositories gets a
  bonus: the chat starts faster there and nothing has to be copied.
- **Price tie-break.** When scores are close, the cheaper machine wins.
- **Burst spreading.** When several chats start at once (a coordinator starting four helpers),
  they're spread across machines instead of all landing on the one that looked best a moment
  ago.
- **One machine, no choice.** With a single machine that fits, every chat goes there, with no
  scoring.

The rules that don't change: labels still decide which machines may run a project, a chat
still stays on its home machine, and drained or removed machines still take no new chats.

```mermaid
flowchart TD
  new[New chat] --> home{Has a home machine<br/>that still fits?}
  home -- yes --> stay[Stay there]
  home -- no --> fit[Machines: active, online,<br/>with the project's labels]
  fit --> one{Only one?}
  one -- yes --> it[Use it]
  one -- no --> score[Score headroom:<br/>CPU, memory, disk, running chats]
  score --> loc[+ locality bonus]
  loc --> tie[Price breaks ties]
  tie --> spread[Spread a burst of starts]
  spread --> pick[Start the chat]
```

## Related

- [Add machines](../how-to/add-machines.md)
