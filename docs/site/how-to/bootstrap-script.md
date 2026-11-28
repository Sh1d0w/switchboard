---
title: Write a bootstrap script
description: Install your project's toolchain into its image once, add a start hook for per-chat setup, and let an agent write the script for you.
sidebar_position: 4
tags: [how-to, projects, images]
---

# Write a bootstrap script

Every chat of a project starts from the project's **image**. The **bootstrap script** is how
you put your toolchain in it: it runs once, as root, on top of the base image, and every chat
reuses the result until you change the script.

## What the base image already has

`switchboard/base` is `node:24-bookworm-slim` (Debian 12, amd64 or arm64) with:

- Node.js 24 with npm and corepack;
- Python 3.11 (`python3`), but **no pip and no venv** (`python3-pip` and `python3-venv`
  aren't installed);
- git, ca-certificates, curl, jq, ripgrep, unzip, xz-utils, procps, less, make, gcc/g++;
- OpenCode (the agent harness).

Don't reinstall what's there.

<!-- source: images/base/Dockerfile -->

## Write the script

**Project settings → Bootstrap script**:

```bash
# Go 1.24 from the official tarball, checked
apt-get update
apt-get install -y --no-install-recommends libsqlite3-dev
GO_VERSION=1.24.5
GO_SHA256=<sha256 from go.dev/dl>
curl -fsSL "https://go.dev/dl/go${GO_VERSION}.linux-amd64.tar.gz" -o /tmp/go.tgz
echo "${GO_SHA256}  /tmp/go.tgz" | sha256sum -c -
rm -rf /usr/local/go && tar -xzf /tmp/go.tgz -C /usr/local && rm /tmp/go.tgz
ln -sf /usr/local/go/bin/go /usr/local/go/bin/gofmt /usr/local/bin/
```

How it runs:

- Switchboard wraps it as `#!/usr/bin/env bash` with `set -euo pipefail`, so any failing
  command fails the build.
- It runs **as root** in a Docker build (`FROM` the base image), then chats run as your
  user, with `HOME=/home/sb`. Install tools system-wide (`/usr/local/bin`), not into root's
  home.
- The image is tagged by a hash of the base image, the script and the names of the build
  secrets. Same inputs, same image: it's reused across chats and restarts.
- Building happens on the machine that first needs the image, and the log shows in project
  settings ("Building…", "Image ready · `<hash>`", "Last build failed"). **Rebuild** forces a
  new build (`sbctl project build <id> --force`).
- After a newer build, older images of the project are removed (unless a container still
  uses them).

<!-- source: internal/core/images.go:69-159; clients/desktop/src/ProjectDialog.qml; cmd/sbctl/main.go:575-590 -->

From the terminal:

```sh
sbctl project set <project-id> --bootstrap-file bootstrap.sh
sbctl project build <project-id>          # follow the build; --force to rebuild
```

### Tips

- **Pin versions and check downloads** (a checksum, as above). A script that installs
  "latest" gives you a different image each time you rebuild.
- **Keep it idempotent**: it may run again on another machine.
- **Network:** the build itself uses Docker's network, not your project's egress policy.

### Secrets in the build

Need a private registry token to install something? Add a secret with scope **Build**. The
build gets it as a BuildKit secret, readable at `/run/secrets/<NAME>` during the `RUN` step,
and it never enters an image layer:

```bash
NPM_TOKEN="$(cat /run/secrets/NPM_TOKEN)"
npm config set //registry.npmjs.org/:_authToken "$NPM_TOKEN" --location=global
npm install -g @your-org/cli
npm config delete //registry.npmjs.org/:_authToken --location=global
```

**Never write a secret inline in the script**: the script itself is copied into the image.

<!-- source: internal/core/images.go:126-145 -->

## The start hook

**Project settings → Start hook** runs for **each chat**, in `/work`, before the agent starts:
quick steps such as fetching dependencies or activating a licence.

- It sees **Start** secrets as environment variables; they're deleted before the agent runs.
- Its `HOME` is a fresh, empty folder; `$SB_HOME` is the chat's home, for files the agent
  should have later.
- Its `PATH` leaves out directories the agent can write.
- Its output shows in the chat.

```bash
# example: put a licence where the editor will find it
LIC="$SB_HOME/.local/share/unity3d/Unity"
mkdir -p "$LIC"
printf '%s' "$UNITY_LICENSE" > "$LIC/Unity_lic.ulf"
```

The coordinator doesn't run the start hook (it runs lean, from the plain base image).

For a full worked example (the Unity editor in the image, the licence as Start secrets,
activation in the hook), see the Unity recipe in `docs/recipes/unity.md`.

<!-- source: runner/main.ts:231-266; internal/core/runtime.go:362-372; docs/recipes/unity.md -->

## Let an agent write it: `/bootstrap`

> **Coming soon.** The `bootstrap` skill is in review on branch
> `worktree-agent-a8eac066b0603f24e` (commit `ac4c01d`). See [Skills](../concepts/skills.md).

<!-- source: worktree-agent-a8eac066b0603f24e:internal/core/skills/bootstrap.md; docs/STATUS.md (branch) "Skills" -->

Send `/bootstrap` in the project's chat, optionally with notes (`/bootstrap only the api repo`
or `/bootstrap tests need Postgres 16`), or press **Ask the agent** next to the bootstrap
script in project settings.

- The coordinator hands the job to a helper, which loads the `bootstrap` skill.
- The helper reads your repositories broadly: docs, CI files, containers, version pins,
  build files, tests.
- It writes a **pinned, checksum-verified, idempotent** script for the base image.
- It checks what it can without root: the script's syntax, each download and its checksum
  in a scratch folder, each tool's version, and Debian package names.
- It delivers **one bash block** plus an artifact, with a list of what it installs, what it
  verified and what it couldn't.

You review it, paste it into **Bootstrap script** and press **Rebuild**. The agent never
applies it itself.

![The skill picker offering /bootstrap](../assets/skills-picker.png)
