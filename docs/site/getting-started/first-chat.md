---
title: Your first chat
description: Talk to the project's coordinator, watch helpers work, give push permission, and finish the job.
sidebar_position: 4
tags: [getting-started, chats]
---

# Your first chat

Opening a project starts its **coordinator**, the project's main chat. It has no checkout,
so its container is up in under a second and it answers quickly. It plans, starts helpers
and reports; the helpers do the code work.

![A new project's chat with suggestions](../assets/new-project-chat.png)

<!-- source: internal/core/prompts/orchestrator.md; internal/core/prompts/workspace-lean.md; internal/api/api.go:643-651 (POST /projects/{id}/main warms the coordinator) -->

## 1. Ask for something

Type a task and press **Enter** (Shift+Enter for a new line), or click a suggestion. Try:

> Add a `Div` function to the calc module, with table-driven tests.

What you'll see:

- The **status pill** under the title says what the chat is doing (Working, Ready…).
- The coordinator writes a **plan** as a todo list. It appears in the plan panel at the top
  right and ticks off live.
- It starts **helpers**. Each shows as a card in the chat with its role, model, task and
  progress, and under the project in the sidebar.
- When a helper finishes it **reports back**; the report appears in the coordinator's chat.

![Two helpers working, shown as cards in the coordinator's chat](../assets/helpers-working.png)

While the agent works you can keep typing: your message is "delivered after the current
step", not when the whole turn ends.

<!-- source: internal/core/prompts/orchestrator.md:16-40; runner/opencode-plugin.ts; clients/desktop/src/MessageDelegate.qml -->

## 2. Look inside a helper

Click a helper in the sidebar to open its chat. It has its own container and its own
branch, `sb/<helper id>`. You can talk to it directly; the coordinator hears what you tell it
and keeps the rest of the team in step.

The side panel (Ctrl+B) shows:

- **Changes** (Ctrl+Shift+D): what this chat committed on its branch, per repository and file.
- **Artifacts** (Ctrl+Shift+A): documents agents wrote, such as plans and reports.
- **Memory** (Ctrl+Shift+M): the project's memory files.

<!-- source: clients/desktop/src/Main.qml:62-66; internal/core/prompts/orchestrator.md:46-58 -->

## 3. Teach it a rule

Say *"From now on we always use table-driven tests."* The agent saves it to the project's
memory and tells you in one line ("Saved to memory: …"). Every new chat, on any model,
starts with it.

## 4. Keep the work

When a helper's work is verified and you want to build on it, tell the coordinator. It
**accepts** the helper's branch: the project's base `sb/main` moves forward to it, and new
helpers start from there. See [Branches and the project base](../concepts/branches-and-base.md).

## 5. Push and open a pull request

Ask: *"Push it and open a PR."* As soon as your text mentions push, PR or MR, the composer
shows **Allow: push · open PR/MR** chips. Click them to give that permission **with this
message**. Words alone never grant anything.

![The composer with the Allow: push and open PR/MR chips](../assets/attachments-composer-full.png)

Without the chips, you get an **approval card** showing the exact commit, in the chat and
under **Needs you** (Ctrl+I). **Approve** publishes exactly that commit. See
[Grants and approvals](../concepts/grants-and-approvals.md).

<!-- source: clients/desktop/src/ChatPane.qml:21-27,459-476; internal/core/tools.go:347-388 -->

## 6. Finish

When you're happy, tell the coordinator the job is delivered. It marks its helpers **done**:
they're archived and their containers and files are freed at once. Their transcripts and
branches stay. You can also mark a chat done yourself, or archive it. See
[Done, archive, retention and deletion](../concepts/done-archive-retention.md).

## Stop anything

- **Ctrl+.** stops this chat.
- **Ctrl+Shift+.** stops the chat and all its helpers.

## From the terminal

```sh
sbctl chat new <project-id> --orchestrator "Add Div with tests"
sbctl send <chat-id> --allow push,pr "Push it and open a PR"
sbctl chats <project-id>        # the tree of chats and helpers
sbctl watch <project-id>        # live activity
sbctl stop <chat-id> --tree
```

<!-- source: cmd/sbctl/main.go:49-58 -->

Next, learn how it all fits: [Projects, the coordinator and helpers](../concepts/projects-and-agents.md).
