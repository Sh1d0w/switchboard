---
title: Project memory
description: How a project remembers your rules and its facts across chats and models, where memory lives, and how agents search it.
sidebar_position: 4
tags: [concepts, memory]
---

# Project memory

Each project has a **memory**: a folder of markdown files on the control plane, shared by
every chat and every model in the project. It's how a new chat, on any model, already knows
that "we always use table-driven tests".

## Where it lives

Memory is in the data directory, `projects/<project id>/memory/`, never in your code
repositories. Git runs in that folder only for history and undo; it's never pushed
anywhere. Plain files mean you can read and edit memory in the app or in any editor.

Chat containers see it read-only at `/sb/memory`. Agents change it only through
Switchboard's memory tools, and each change is a git commit with the agent's chat as its
author and a one-line reason.

<!-- source: internal/core/engine.go:246 (memoryDir); internal/core/env.go:460-581; internal/core/runtime.go:461 -->

```text
projects/<id>/memory/
├── MEMORY.md          the index: rules and facts, one line each; in every agent's instructions
└── notes/
    ├── testing.md     detail on one topic, with a pointer line in MEMORY.md
    └── …
```

## Rules and facts

A new project's `MEMORY.md` starts with two sections and nothing else:

```markdown
# Project memory

## Rules

## Facts
```

- **Rules** are your decisions, which every agent follows: preferences, conventions,
  choices, things never to do again. One line each, with the date. A correction is a rule
  too: "don't do X" puts X off limits from now on.
- **Facts** are what future chats will need: how to build and test, gotchas, architectural
  decisions and their reasons.
- When the reason matters for applying a rule later, the agent adds `notes/<topic>.md` with
  **Why** (your words) and **How to apply**, and points to it from the line. Outside a turn
  of yours, agents only add to the end of a note a rule points to (see
  [Memory hygiene](memory-hygiene.md#your-rules-stay-yours)).

<!-- source: internal/core/env.go:511-514 (memoryTemplate); internal/core/prompts/common.md "Memory" -->

### Agents capture decisions without being asked

Whenever you decide something about the project or how to work on it, the agent saves it at
once and says so in one line ("Saved to memory: …"), and the chat shows a "Saved to memory"
line. "Remember…", "from now on…", "always…" and "never…" are the obvious cases, but agents
don't wait for those words.

Agents keep memory current: they search it first, edit an existing entry when a new
decision changes it rather than adding a second one, and remove entries that became wrong.
When your request conflicts with a rule, the agent says so and asks which wins. Whoever you
tell saves it: the coordinator saves what you tell it, and passes on to agents the rules
that apply to their tasks.

Rules change only when you ask: an agent's write that adds, rewords or removes a rule is
refused unless your own message started the turn (see
[Memory hygiene](memory-hygiene.md#your-rules-stay-yours)).

<!-- source: internal/core/prompts/common.md:24-44; internal/core/prompts/orchestrator.md:54-58 -->

## How agents get it

- **`MEMORY.md` is in every agent's instructions** (up to 12,000 bytes; beyond that it's cut
  with a note to read the rest). The other files are listed by name with their first line,
  up to 60 of them.
- The rest they read on demand with `switchboard_memory_read`, or find with
  `switchboard_memory_search`.

The instructions are written when the chat's container starts, so a running chat sees later
memory changes through the tools.

<!-- source: internal/core/agentcfg.go:25,172-202 -->

## The memory tools

| Tool | What it does |
|---|---|
| `switchboard_memory_edit` | Replace exact text that occurs once, or append a line. Safe while other agents save at the same time (preferred for `MEMORY.md`). |
| `switchboard_memory_write` | Create or replace a whole file (for new notes files). |
| `switchboard_memory_read` | Read one file. |
| `switchboard_memory_search` | Search by words and meaning. |
| `switchboard_memory_list` | List the files. |

Agents are told never to store secrets in memory.

<!-- source: internal/core/tools.go:47-55; internal/core/env.go:517-547 -->

## Search

Memory search is hybrid:

- **Keywords, always on:** BM25 over heading-sized chunks of every memory file (SQLite FTS5
  with Porter stemming), using up to 32 distinct words of the query.
- **Meaning, optional:** when you pick an embedding model in **Settings → Models → Memory
  search**, chunks are embedded in the background and searched by cosine similarity
  (matches below 0.3 are dropped). Any provider that serves an OpenAI-compatible
  `/embeddings` endpoint works, for example a small local model such as Qwen3-Embedding-0.6B.
- The two rankings are merged with Reciprocal Rank Fusion. Without an embedding model, or
  when it's down, search is keywords alone.

Vectors are keyed by chunk content and model, so nothing is embedded twice; changing the
model starts over. The settings page shows "N of M memory passages embedded".

<!-- source: internal/core/memsearch.go:20-35,168-250; internal/store/memory.go:12-15 -->

To serve an embedding model yourself:

```sh
vllm serve Qwen/Qwen3-Embedding-0.6B --runner pooling --port 8001
swbctl provider add embed http://localhost:8001/v1
# then Settings → Models → Memory search → pick it → Use
```

<!-- source: docs/TESTING.md 4b -->

## Editing memory yourself

Open the side panel's **Memory** tab (Ctrl+Shift+M) to list and search the files. A file opens
large over the window, as an artifact does: read it, edit it (Ctrl+S to save) or delete it;
**New note** writes one there. Esc or a click outside closes it, never while an edit is open.
`MEMORY.md` is the index and can't be deleted. Your edits are commits too, authored by "user".

![The Memory tab in the side panel](../assets/memory-panel.png)

From the terminal: `swbctl memory <project-id> [path]`. Over the API:
`GET/PUT/DELETE /api/v1/projects/{id}/memory/{path}`.

<!-- source: clients/desktop/src/MemoryView.qml; internal/core/env.go:583-611 (MemoryDelete); cmd/swbctl/main.go:240-257 -->

## Keeping memory tidy

When an agent saves a line very like one already there, it's refused and pointed at that
entry. A memory tidy agent (weekly by default, when memory grows, or when you press **Tidy
memory now** in the memory view) merges duplicate facts, checks them against the
repositories and moves detail into notes. It never changes your rules: about one that looks
outdated it asks you, and Switchboard applies your answer. Each tidy can be reverted from
its line in the chat. See [Memory hygiene](memory-hygiene.md).
