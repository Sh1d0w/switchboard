---
title: Connect GitHub and GitLab
description: Let Switchboard list, clone and push your repositories with a private GitHub App or a GitLab token.
sidebar_position: 3
tags: [how-to, git]
---

# Connect GitHub and GitLab

Connecting a Git host lets you pick repositories from a list when you create a project, and
lets Switchboard push agents' branches and open pull requests or merge requests for you.

Credentials stay on the control plane. Agents never see them: their containers get only the
repository files, and their branches are pushed by Switchboard.

![Settings → Connections](../assets/settings-connections.png)

<!-- source: clients/desktop/src/GitConnections.qml; internal/core/connections.go -->

## GitHub: a private GitHub App

Switchboard creates a **GitHub App that belongs to your account**, private, with no webhooks,
asking only for:

| Permission | Why |
|---|---|
| **Contents** · read & write | Clone the repositories you allow, and push agents' branches when you say so |
| **Pull requests** · read & write | Open pull requests for finished work, and follow them |
| **Checks** · read | See whether a pull request's checks pass ([Helpers' pull requests](../concepts/pull-requests.md)) |
| **Commit statuses** · read | The same, for CI that reports statuses |
| **Metadata** · read | List those repositories |

An app created before Checks and Commit statuses were added lacks them. In that case add both
(read-only) under your app's **Permissions & events** on GitHub and accept the change. Until
then, checks show as unknown.

<!-- source: internal/core/connections.go:150-160 -->

1. **Settings → Connections → GitHub → Create app on GitHub.** Your browser opens GitHub
   with a ready-made app; confirm its name.
2. GitHub asks **where to install it**: all repositories or only some.
3. Come back to Switchboard: the steps tick over to **Ready** by themselves.

The browser flow goes through the server's own address
(`/connect/github/start` → GitHub → `/connect/github/callback`), so the browser on your
computer must reach the server at its public URL (your tailnet address). Each step is
authorised by a single-use random `state` that expires.

Switchboard reads the app's installations live with the app's key, so repositories you add
to the installation on GitHub show up without reconnecting.

<!-- source: internal/api/api.go:632-635,668-708 (connectRoutes) -->

## GitLab: a personal access token

1. **Settings → Connections → GitLab**, then **gitlab.com** or **Self-hosted** with its
   URL (must be `https://`) → **Continue**.
2. **Open GitLab token page.** The token's name (`Switchboard`) and scopes are pre-filled:
   `api`, `read_repository`, `write_repository`. Create it and copy it.
3. **I have a token** → paste → **Connect**. You'll see "Connected · @you" and a repository
   count.

Over the API:

```sh
curl -s -H 'Content-Type: application/json' \
  -d '{"base_url":"https://gitlab.com","token":"glpat-…"}' \
  http://127.0.0.1:7777/api/v1/connections/gitlab
```

<!-- source: clients/desktop/src/GitConnections.qml:330-341; internal/core/connections.go:350-365; internal/api/api.go:617-630 -->

## Use it in a project

In **Project settings → General → Repositories → Add repository**, choose **From GitHub** or **From
GitLab** and search. Switchboard clones the repository on the control plane (a read-only
**upstream** copy, refreshed before every turn at most once a minute) and hands each chat its
own copy.

You can also add any repository **by URL**. Don't put credentials in the URL (Switchboard
refuses `https://user:token@…`); connect the host instead. For an SSH URL without a
connection, the server clones with its own user's SSH setup.

<!-- source: internal/core/env.go:36-77,250-272; internal/core/upstream.go -->

## How tokens are used

- Tokens are encrypted in the database (see [Back up and restore](backup-restore.md) for why
  `vault.key` matters).
- A token reaches git only through the environment of one command (`GIT_CONFIG_*`), never in
  its arguments, and only for its own host.
- Pushing never runs host git in an agent-writable repository: the branch is exported in a
  throwaway container with no network, checked as it's imported into a host-only staging
  repository, and pushed from there. Only the chat's own branch is force-updated on the
  remote.

<!-- source: internal/core/env.go:36-45; internal/core/upstream.go; docs/STATUS.md "Git hosts, pushing and pull requests" -->

## Remove a connection

Remove it in **Settings → Connections**, or `DELETE /api/v1/connections/{id}`. For
GitHub, also uninstall or delete the app on GitHub if you no longer want it there.

Next: [push and open pull requests](push-and-prs.md).
