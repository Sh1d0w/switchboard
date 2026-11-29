---
title: Clean up chats and artifacts
description: Free disk space, delete old chats, set a retention period, and tidy a project's artifacts.
sidebar_position: 10
tags: [how-to, lifecycle, disk, artifacts]
---

# Clean up chats and artifacts

Most cleanup happens on its own: helpers are archived when they finish, and an archived
chat's disk is freed ten minutes later. This page is for when you want more. For how it all
works, see [Done, archive, retention and deletion](../concepts/done-archive-retention.md).

## Free a finished helper's disk now

Open the helper and press **Mark done** in its header (or hover its card in the coordinator's
chat). Its container, workspace and home go at once; its transcript, artifacts and branch
stay.

Or tell the coordinator the job is delivered: it marks its helpers done itself.

If Switchboard finds unsaved work, it lists it. Choose **Keep it** and ask the helper to
commit, or **Discard and mark done** and confirm.

```sh
curl -s -X POST http://127.0.0.1:7777/api/v1/threads/$CHAT/done
curl -s -X POST "http://127.0.0.1:7777/api/v1/threads/$CHAT/done?discard=1"   # lose unsaved work
```

<!-- source: internal/api/api.go:527-539; clients/desktop/src/ChatPane.qml:131-141,206-221 -->

## Delete chats

- **One chat**: hover it in the sidebar, press the trash icon, and click again to confirm.
  Its helpers go with it. (`sbctl rm <chat-id>`)
- **A project's archive**: hover **Archived · N** → **Delete archived chats…**, then pick
  "archived more than 90 days ago" (the default), 30 or 7 days, or everything.

Deleting removes branches, transcripts, the artifacts those chats made and attachments
nothing else uses. It can't be undone. Anything already pushed to GitHub or GitLab stays
there.

<!-- source: clients/desktop/src/Sidebar.qml:340-460; cmd/sbctl/main.go ("rm") -->

## Delete old chats automatically

**Settings → Chat → Delete archived chats after**: Never (default), 7, 14, 30 or 90 days, or
**Custom…** (1–365 days).

```sh
curl -s -X PUT -H 'Content-Type: application/json' -d '{"days":30}' \
  http://127.0.0.1:7777/api/v1/settings/retention
```

Retention never deletes the main chat, a working chat, a chat with unsaved work, or a chat
whose commits aren't yet in `sb/main`, its parent's branch or upstream. Such a chat says so
once.

<!-- source: internal/core/retention.go; clients/desktop/src/ChatSettingsPane.qml:12-34,55-99 -->

## Tidy artifacts

- **By hand**: press **Ctrl+Shift+F**, filter by kind or search, sort by size or date, select
  (Ctrl/Shift-click, Ctrl+A) and press **Delete**, then click again to confirm.
- **Ask the coordinator**: *"Delete the plans we no longer need."* It lists candidates with
  `artifact_list` (for example `older_than_days`), deletes them when it's clear which you mean
  (otherwise it asks), and tells you what went.

```sh
sbctl artifacts <project-id> plan       # find
sbctl artifact rm <id> <id>             # delete for good
```

<!-- source: clients/desktop/src/ArtifactsBrowser.qml; internal/core/prompts/orchestrator.md item 9 -->

## Reclaim Docker space

- Old project and base images are removed after a newer build.
- Docker's **build cache** is shared with your other builds and isn't touched:
  `docker builder prune`.
- See what's running: `make status`, or `docker ps --filter label=switchboard=1`.

<!-- source: internal/core/env.go:104-123; Makefile status -->

## Delete a whole project

**Project settings → Danger zone → Delete project** (or `sbctl project rm <id>`): all its chats,
repositories, memory, secrets, schedules, its image and build files, here and on every
machine. Memory goes too, so copy anything you want to keep from the Memory tab first.
