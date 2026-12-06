---
title: Clean up chats and artifacts
description: Free disk space, delete old chats, set a retention period, and tidy a project's artifacts.
sidebar_position: 10
tags: [how-to, lifecycle, disk, artifacts]
---

# Clean up chats and artifacts

Most cleanup happens on its own: agents are archived when they finish, and an archived
chat's disk is freed ten minutes later. This page is for when you want more. For how it all
works, see [Done, archive, retention and deletion](../concepts/done-archive-retention.md).

## Free a finished agent's disk now

Open the agent and press **Mark done** in its header (or hover its card in the coordinator's
chat). Its container, workspace and home go at once; its transcript, artifacts and branch
stay.

Or tell the coordinator the job is delivered: it marks its agents done itself.

If Switchboard finds unsaved work, it lists it. Choose **Keep it** and ask the agent to
commit, or **Discard and mark done** and confirm.

```sh
curl -s -X POST http://127.0.0.1:7777/api/v1/threads/$CHAT/done
curl -s -X POST "http://127.0.0.1:7777/api/v1/threads/$CHAT/done?discard=1"   # lose unsaved work
```

<!-- source: internal/api/api.go:527-539; clients/desktop/src/ChatPane.qml:131-141,206-221 -->

## Delete chats

- **One chat**: hover it in the sidebar, press the trash icon, and click again to confirm.
  Its agents go with it. (`swbctl rm <chat-id>`)
- **A project's archive**: hover **Archived · N** → **Delete archived chats…**, then pick
  "archived more than 90 days ago" (the default), 30 or 7 days, or everything.

Deleting removes branches, transcripts, the artifacts those chats made and attachments
nothing else uses. It can't be undone. Anything already pushed to GitHub or GitLab stays
there.

<!-- source: clients/desktop/src/Sidebar.qml:340-460; cmd/swbctl/main.go ("rm") -->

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
swbctl artifacts <project-id> plan       # find
swbctl artifact rm <id> <id>             # delete for good
```

<!-- source: clients/desktop/src/ArtifactsBrowser.qml; internal/core/prompts/orchestrator.md item 9 -->

## Reclaim Docker space

- Old project and base images are removed after a newer build.
- The server's **image registry** (`<data>/registry`, which machines pull from) keeps each
  project's current image, and the previous one for an hour after it's replaced. The hourly
  sweep removes the rest: older builds and deleted projects' images.
- **Machines** keep only each project's current pulled image, and remove the images they
  built themselves before, once they pull. They check every 10 minutes.
- Docker's **build cache** from Switchboard's own build steps: a project build's (the bootstrap
  script) is removed right after the build, built or failed, since builds don't use it; the base
  image's steps' once unused for a day, every hour, on the server and on machines. (On the
  containerd image store a build's cache is a full copy of the layer it built, so a project's
  image would otherwise take twice its size on the server.)
  Other build cache on the same Docker is left alone (`docker builder prune` clears all of
  it).
- On Docker 29 fresh installs (the containerd image store), Docker keeps an image's
  compressed layers as well as its unpacked ones, so an image takes about its compressed
  size more on disk (the base image: about 680 MB plus 1.8 GB).
- See what's running: `make status`, or `docker ps --filter label=switchboard=1`.

<!-- source: internal/core/env.go:104-123; internal/core/env.go (PruneBuildCache, sweepImagesNow); internal/core/imageshare.go (sweepRegistry); internal/machine/images.go (tidyPulled, pruneBuildCache); Makefile status -->

## Delete a whole project

**Project settings → Danger zone → Delete project** (or `swbctl project rm <id>`): all its chats,
repositories, memory, secrets, schedules, its image and build files, here and on every
machine (its images in the server's image registry go with the next hourly sweep). Memory goes too, so copy anything you want to keep from the Memory tab first.
