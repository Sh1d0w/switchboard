---
title: Memory hygiene
description: How Switchboard will keep project memory free of near-duplicates and tidy it up without losing your rules.
sidebar_position: 5
tags: [concepts, memory]
status: draft
---

# Memory hygiene

> **Coming soon.** This feature is being built on a separate branch and isn't in a release
> yet. This page describes the design; details may change when it merges.

<!-- source: design brief (not yet in code); verify against the merged branch and replace this comment with file:line sources -->

Memory grows as agents save decisions and facts. Over months it collects near-duplicates
("use table-driven tests" and "tests should be table-driven") and entries that drifted out
of date. Memory hygiene keeps it short and trustworthy, because `MEMORY.md` goes into every
agent's instructions and every extra line costs context on every turn.

## A near-duplicate check on every write

When an agent saves to memory, Switchboard compares the new entry with what's already there.
If it's a near-duplicate of an existing entry, the write is pointed at that entry instead:
the agent is asked to edit the existing line rather than add a second one.

## A tidy-up helper

Now and then a **tidy helper** goes through the project's memory: it merges duplicates,
moves detail from `MEMORY.md` into `notes/` files with pointer lines, and drops facts that
are no longer true. It runs:

- **weekly**, and
- **when memory grows past a size threshold**.

It works like any helper, in the open: its changes are commits in the memory's git history,
and you see them in the project's chat.

## Rules are never dropped without asking

Rules are your decisions. The tidy helper may merge two rules that say the same thing, but
it never removes a rule on its own: if a rule looks obsolete or conflicts with another, it
**asks you** first.

## Undo

Every tidy-up is a set of git commits in the memory folder, so you can **revert** it. Your
memory never loses history.

```mermaid
flowchart LR
  w[Agent saves to memory] --> dup{Near-duplicate<br/>of an entry?}
  dup -- yes --> edit[Edit that entry instead]
  dup -- no --> add[Add the line]
  t[Weekly, or memory too big] --> tidy[Tidy helper]
  tidy --> merge[Merge duplicates,<br/>move detail to notes/]
  tidy --> rule{Drop a rule?}
  rule -- never on its own --> ask[Ask you first]
  merge --> commit[Git commits: revertable]
```

## Related

- [Project memory](memory.md)
