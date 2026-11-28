---
title: Troubleshooting
description: Fixes for common problems with the server, the app, models, chats, Git and machines.
sidebar_position: 6
tags: [troubleshooting]
---

# Troubleshooting

Start with the server's log. It says what went wrong in plain words.

```sh
journalctl --user -u switchboardd -f       # a server set up from the app, or the package's service
make logs                                  # a development server started with make start
make status                                # running? which chat containers are up?
```

<!-- source: scripts/setup-host.sh:162-166; Makefile logs/status -->

## The server

- **`switchboardd listens on loopback only`**: You passed `-addr` with a non-loopback address. That's refused on purpose. Keep
  `127.0.0.1:7777` and put `tailscale serve --bg 7777` in front for other devices.

- **`runtime dir "…" is too long for unix sockets`**: The socket path must stay under about 100 characters. Pass a shorter `-run` directory.

- **`-public-url must be a base URL like https://box.tailnet.ts.net`**: Give only the scheme and host, no path.

- **Setup stops at "Tailscale Funnel is on here"**: Funnel would put Switchboard on the internet. Run `tailscale funnel reset` on the server,
  then **Try again**.

- **Setup stops at "tailscale serve didn't work"**: HTTPS certificates must be on for your tailnet (Tailscale admin console → DNS → HTTPS
  Certificates), and MagicDNS must be on so the machine has a tailnet name.

- **`Docker doesn't answer`**: `sudo systemctl status docker`. After the setup adds you to the `docker` group, a new
  login may be needed; the setup works around it for the service.

<!-- source: cmd/switchboardd/main.go:56-83; scripts/setup-host.sh:84-100,120-176 -->

## The app

- **The app can't connect**: Check the address in **Settings → Server**. From another computer, the server must be on
  your tailnet (`https://<server>.<tailnet>.ts.net`). On the server itself:
  `curl -s http://127.0.0.1:7777/api/v1/health`.

- **The sidebar says "Update the server to this version"**: The server is older than the app. Press it; chats keep running. See
  [Update the server and app](how-to/update.md).

- **"This app is older than the server"**: `git pull && make install` on this computer.

- **An image in an agent's answer shows as a link**: On purpose: the app only loads images from the Switchboard server, so agent text can't
  make it fetch anything else.

- **A file from an agent was saved instead of opened**: On purpose: only inert files (images, PDF, text) open directly.

<!-- source: clients/desktop/src/Settings.qml:440-460; docs/STATUS.md "The desktop app" -->

## Models

- **`an API key is required for anthropic`** (or openai, google): Vendor providers need a key. Self-hosted ones don't.

- **`a … base URL ends in /v1`**: A custom vendor URL must keep the vendor's path (`/v1`, or `/v1beta` for Google).

- **A model shows "no tools" or "chat only"**: The test found it doesn't call tools reliably. Agents need tool calling: pick another
  model, or check your server's tool-calling options (for vLLM, the tool parser flags).

- **The agent says it can't see an image**: The model has no vision (the test shows "no vision"). The file is still in
  `/work/.attachments/` for the agent to read with tools.

- **"Rate limited" lines in the chat**: Your provider is limiting requests; OpenCode retries by itself. Set a fallback model in
  **Project settings → When its provider keeps limiting requests**.

- **`pick a model (add a provider first)`**: The project has no default model, or it was removed. Set **Default model** in project
  settings.

<!-- source: internal/core/kinds.go:102-126; internal/api/api.go:986-991; internal/core/usage.go -->

## Chats and helpers

- **A chat says its machine is offline**: The chat stays on the machine that holds its work. Bring the machine back, or drain it
  in **Settings → Machines** to move the chat (its uncommitted work stays behind).

- **`no online machine has the labels this project needs`**: Add a machine with those labels, or change the project's **Runs on**.

- **`N helpers are already active in this project (limit 4)`**: A project runs at most 4 working helpers. The agent waits for one to report.

- **`helpers cannot start more helpers at this depth`**: Only the coordinator (or a plain chat) starts helpers. A helper that needs another agent asks its coordinator, which starts it and relays between them.

- **The bootstrap build failed**: Open **Project settings** for the build log. The script runs with `set -euo pipefail` as
  root; a typo or a failed download stops it. Fix it and **Rebuild**.

- **A connection from a chat was blocked**: The project's network policy refused it (the chat shows the host and why). Add the host
  or a preset to the allowlist, or switch to **Full internet**. Private, LAN and tailnet
  addresses are always refused.

- **The agent is stuck asking to run a command**: The project is in **Ask me first** mode: answer the card in the chat or under **Needs you**
  (Ctrl+I). Unanswered requests are denied after 30 minutes.

<!-- source: internal/core/machines.go:340-365; internal/core/tools.go:493-510; internal/core/images.go:121-155; internal/core/net.go:230-245; internal/core/permissions.go:16 -->

## Done, archive and deletion

- **Mark done refuses with a list of files**: The workspace holds unsaved work. Choose **Keep it** and ask the helper to commit and
  publish, or **Discard and mark done**.

- **`… is still working: wait for it to finish (or stop it) first`**: A helper in the tree is busy. Stop it (Ctrl+.) or wait.

- **`the project's main chat can't be marked done`** / **can't be deleted on its own**: The coordinator runs the project. Mark its helpers done instead; it goes only with the
  project.

- **An archived chat wasn't deleted by retention**: Retention never deletes a chat with unsaved work or with commits that aren't yet in
  `sb/main`, its parent's branch or upstream. The chat says which. Bring it back to save the
  work, or delete it yourself.

- **The disk is still filling up**: Freed chats keep their branch and transcript, but Docker's build cache isn't touched:
  `docker builder prune`. Check `du -sh ~/.local/share/switchboard/threads`.

<!-- source: internal/core/done.go:37-38,190-200; internal/core/cleanup.go (ErrDeleteMain); internal/core/retention.go -->

## Git

- **`you have no checkout or branch to push`**: The coordinator can't push. Ask it to have a helper do the push or PR.

- **`remove the credentials from the URL and connect GitHub/GitLab in Settings → Git instead`**: Don't put tokens in repository URLs. Connect the host.

- **`the GitLab address must start with https://`**: GitLab connections need HTTPS.

- **`This repository is outside the allowed folders / hosts: add it in Settings or change it`**: The repository is a local path outside every local repository folder, or an address on a host that isn't public (a private, loopback or tailnet address, or a name such as `git.local`). If it's yours, add its folder or host in **Settings → Git connections → Repositories**; otherwise change the address in project settings. A project saved before the policy shows this on the repository's row, and its chats don't start until it passes. See [Repository addresses](how-to/secrets-and-network.md#repository-addresses).

- **`http:// isn't allowed`, `git:// isn't allowed` or `a relative path`**: Use the `https://` address, or the full path starting with `/` (not `~`).

- **`could not clone …: SSH addresses are reached without this computer's SSH keys or agent`**: The server never lends your SSH keys to a typed-in address. Use the repository's `https://` address if it's public, or connect GitHub or GitLab and pick the repository from the connection.

- **A repository that clones in a terminal fails in Switchboard**: Switchboard's git has no credential helpers, `.netrc`, `url.insteadOf` rewrites or SSH config of yours, and doesn't follow redirects: give the address the host serves the repository at now, or use a connection.

- **`couldn't look up <host>`**: The server couldn't resolve the repository's host when it tried to clone or fetch. Check the address and the server's network.

- **Accept was refused: "doesn't contain the current base"**: The helper started before other work was accepted. Have an integrator helper merge its
  branch on top of `sb/main`, verify, and accept the integrator.

- **A warning says a branch "was changed outside Switchboard"**: An agent rewound `sb/main` or a published branch inside its container. Switchboard put it
  back; the warning names the chat that ran last.

<!-- source: internal/core/repopolicy.go; internal/core/upstream.go:39-70; internal/core/tools.go:353-356; internal/core/env.go:250-259; internal/core/connections.go:356-358; internal/core/base.go:194-214,320-322 -->

## Machines

- **A machine stays offline**: On the machine: `systemctl --user status` for the agent's service and its log. It needs to
  reach the control plane's public URL over HTTPS.

- **`Machines in the pool are x86-64 for now`**: Pool machines must be x86-64 Linux.

<!-- source: scripts/setup-host.sh:72; internal/core/machines.go:29-32 -->

Still stuck? Check the [FAQ](faq.md), or the server log with `journalctl --user -u switchboardd`.
