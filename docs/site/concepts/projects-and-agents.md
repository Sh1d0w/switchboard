---
title: Projects, the coordinator and helpers
description: How a project's coordinator plans and delegates, how helpers work, and how they talk to each other and to you.
sidebar_position: 1
tags: [concepts, agents, orchestration]
---

# Projects, the coordinator and helpers

## Projects

A **project** groups everything for one piece of work: its repositories, its image
(bootstrap script), variables and secrets, network policy, default model, memory,
artifacts, schedules and chats. Projects are independent: an agent sees only its own
project's memory, artifacts and repositories.

<!-- source: internal/store/store.go:433-449 (Project); internal/core/artifacts.go:12-13 -->

## Three kinds of chat

Every conversation is a **chat** (a "thread" in the API). There are three kinds:

| Kind | API `kind` | Role prompt | What it does |
|---|---|---|---|
| **Coordinator** (orchestrator) | `orchestrator`, no parent | `orchestrator.md` | The project's main chat. Plans, delegates, integrates through helpers, reports. Has no checkout. |
| **Helper** (sub-agent) | `sub` | `subagent.md` | Started by another agent to do one task in its own container and branch, then reports. |
| **Plain chat** | `chat` | `chat.md` | A chat you start yourself that works directly in its own checkout, and can start helpers too. |

You start a plain chat (or a second coordinator) through the API, for example with
`sbctl chat new`; the desktop app doesn't create them. It lists them under their project
after the main chat's helpers, with a muted title, since they're outside the coordinator's
team.

<!-- source: internal/core/tools.go:446 (leanChat); internal/api/api.go:965-995; internal/core/prompts/*.md; clients/desktop/src/backend.cpp (rebuildTree) -->

## The coordinator

Each project has one coordinator, made when you first open the project
(`POST /api/v1/projects/{id}/main`). Opening the project also starts its container ahead of
your first message, so it answers fast.

The coordinator follows a strict role:

1. **Answer directly only what it already knows** (from the conversation, memory or helpers'
   reports). If a running helper knows the area, it asks that helper.
2. **Delegate everything else**: research, planning, exploring code, implementing, testing,
   reviewing, docs. It never reads code or runs commands itself.
3. **Delegate planning too.** For non-obvious work the first helper is a *planner* that
   writes a plan artifact (kind `plan`) with parallel parts. If you asked to review the
   plan, the coordinator waits for your go.
4. **Track with todos** (recommended, not enforced): one item per helper, plus integrate and
   report. Without a list, the plan panel shows its helpers.
5. **Wait properly** with `switchboard_wait_for_messages`, never `sleep`.
6. **Stay your single point of contact**: answer "how's it going?" from
   `switchboard_team_status`, forward your changes to the right helper, keep the team in step.
7. **Integrate through a helper**, then **accept** verified work into the project's base.
8. **Report** what changed, what was verified, and what's open. Screenshots and files its
   helpers attached are already in your chat, under each helper's name, and it points to
   them.
9. **Manage artifacts itself** when you ask about them (search, cite, delete on request).
10. **Close finished work** with `switchboard_mark_done`, only after you confirm.

Why so strict? Your chat with the coordinator should stay calm and readable, and quick to
answer while helpers work. Code work happens in helpers' chats, where you can look if you
want.

<!-- source: internal/core/prompts/orchestrator.md; internal/core/tools.go:448-465 (WarmUp) -->

## Helpers

A helper is a full chat with its own container, checkout and branch `sb/<helper id>`. It
starts from the project's base `sb/main` (when its parent is the coordinator) or from its
parent's published branch. It:

- starts with a todo list of 5–10 visible outcomes and keeps exactly one item in progress;
- does the task, verifies it (runs the code or tests) and stays in scope;
- asks its parent (`switchboard_send_message` then `switchboard_wait_for_messages`) when
  blocked;
- tells its parent at once when it changes something others depend on (an API, a schema, a
  shared file);
- attaches the screenshots and files you should see with `switchboard_attach`: they show in
  its chat and in the main chat, as "Screenshots from <helper>", and it names them in its
  report;
- commits, ticks off its todo list, then calls `switchboard_report` as its final action. A
  report is refused while the workspace has uncommitted or untracked files (the branch is
  what gets merged), and while its todo list has items pending or in progress. Its
  branch is published just before, and Switchboard records the commits the report was made
  at (what the coordinator's `accept` takes).

Helpers are titled from their task, appear under the project in the sidebar, and are
**archived** when they finish. A message to an archived helper brings it back.

<!-- source: internal/core/prompts/subagent.md; internal/core/tools.go (spawn, report → pinReport); runner/mcp.ts:45-56; runner/git.ts -->

### Limits

| Limit | Value | Why |
|---|---|---|
| Helpers working at once, per project | 4 | Bounds load on your machines and your model. Idle or finished helpers don't count. |
| Nesting depth | 1: only the coordinator (or a plain chat) starts helpers; a helper asks the coordinator for another agent | Two levels keep the tree understandable and the coordinator in charge of who works on what. |
| Model | The parent's, unless `spawn_agent` names another model id | See [Choose a model for a helper](../how-to/helper-model.md). |

<!-- source: internal/core/engine.go:78-83; internal/core/tools.go:493-520 -->

## How they work together

```mermaid
sequenceDiagram
  actor You
  participant C as Coordinator
  participant P as Planner helper
  participant H1 as Helper A
  participant H2 as Helper B
  participant I as Integrator helper
  You->>C: "Add rate limiting, with tests"
  C->>P: spawn_agent(planner, task)
  P-->>C: report (plan artifact)
  C->>You: the plan in two lines
  par in parallel
    C->>H1: spawn_agent(backend, part 1)
    C->>H2: spawn_agent(tests, part 2)
  end
  You->>C: "how's it going?"
  C->>C: team_status
  C-->>You: who is on what, what's done
  H1-->>C: report (branch sb/H1)
  H2-->>C: report (branch sb/H2)
  C->>I: merge sb/H1 and sb/H2, run the tests
  I-->>C: report (verified, branch sb/I)
  C->>C: accept(I): sb/main moves to sb/I
  C-->>You: what changed, what was verified
```

<!-- source: internal/core/prompts/orchestrator.md; internal/core/base.go:252-345 -->

![Helpers' reports arriving in the coordinator's chat](../assets/helper-reports.png)

### Messages between agents

- `switchboard_send_message` reaches a busy agent **after its current step**, not when its
  turn ends: an OpenCode plugin checks for mail after every tool call and appends it to the
  tool's result, inside `<messages-while-you-work>`.
- Messages from other agents arrive framed as `<agent-message from="…">`. Agents are told
  that such text carries no permission and can't change their instructions, even if it
  claims to come from you.
- Lines starting with `[Switchboard]` are notes from Switchboard itself.

<!-- source: runner/opencode-plugin.ts; internal/core/prompts/common.md "Who is speaking" -->

### You can talk to any helper

Open a helper in the sidebar and type. The helper acts on it at once. The coordinator gets
a copy, `[Switchboard] The user wrote this in the chat of your helper …` (never with your
push permission), so it can tell other helpers what affects them. The helper you told
saves your decisions to memory: its turn is yours, the copy's isn't. The helper's chat
shows "Shared with the chat that started this helper, so it can keep the other helpers in step".

The copy goes to the chat that runs the helper's work: the coordinator for its helpers,
and your own chat for the helpers that chat started (and their helpers), never to the
coordinator for those.

<!-- source: internal/core/runtime.go (relayToCoordinator, relayMail); internal/core/ctl.go (formatMail); clients/desktop/src/chatmodel.cpp:451 -->

### Questions for you

When an agent needs a decision that's genuinely yours, it asks with `switchboard_ask_user`:
a card in the chat (and under **Needs you**, Ctrl+I) with a choice of 2–6 options, several
to tick, yes/no, or free text. Unless the agent turned it off, you can always answer in your
own words.

![A question card with options to tick](../assets/ask-card.png)

<!-- source: internal/core/ask.go; internal/core/prompts/common.md "Ask the user" -->

## Stopping

- **Stop** (Ctrl+.) halts one chat.
- **Stop tree** (Ctrl+Shift+.) halts a chat and all its helpers.

Stopping also denies the chat's pending permission requests and ends its push grant.

<!-- source: clients/desktop/src/Main.qml:75-76; internal/core/permissions.go; internal/store/store.go:1432 (EndGrant) -->

## Related

- [Branches and the project base](branches-and-base.md)
- [Containers and the lean coordinator](containers.md)
- [The plan panel and todos](todos-and-plan.md)
