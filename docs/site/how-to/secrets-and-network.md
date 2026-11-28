---
title: Secrets, variables and network policy
description: Give chats the credentials they need with the right scope, and decide which internet hosts they may reach.
sidebar_position: 5
tags: [how-to, security, network, secrets]
---

# Secrets, variables and network policy

## Variables

**Project settings → Environment variables** takes `KEY=VALUE` lines. Every chat of the
project gets them in its environment. They're not secret: use them for settings such as
`GOFLAGS=-mod=mod` or `NODE_ENV=test`. Values can't contain newlines.

```sh
sbctl project set <project-id> --env GOFLAGS=-mod=mod --env NODE_ENV=test
```

`--env` replaces the whole list, so pass every variable each time.

<!-- source: internal/core/runtime.go:364-368,396-401; cmd/sbctl/main.go (set flags) -->

## Secrets

**Project settings → Secrets.** Values are write-only (the app never shows them again) and
masked in every transcript, build log and event before anything is stored or sent. Each
secret has a **scope** that decides who can read it:

| Scope | Who sees it | Use it for |
|---|---|---|
| **Chat** | The agent, as an environment variable | API keys the code under test needs, a test database URL |
| **Start** | Only the [start hook](bootstrap-script.md#the-start-hook); deleted before the agent runs | Licence keys, credentials the agent shouldn't hold |
| **Build** | Only the [bootstrap script](bootstrap-script.md#secrets-in-the-build), as a BuildKit secret at `/run/secrets/NAME` | Private registry tokens |

```sh
sbctl project secret <project-id> STRIPE_TEST_KEY 'sk_test_…' --scope chat
sbctl project secret <project-id> UNITY_LICENSE "$(cat Unity_lic.ulf)" --scope start
sbctl project secret <project-id> NPM_TOKEN 'npm_…' --scope build
```

Delete one in the app (trash icon) or with `DELETE /api/v1/projects/{id}/secrets/{name}`
(there's no `sbctl` command for it).

<!-- source: clients/desktop/src/ProjectDialog.qml ("Secrets"); internal/api/api.go:198-202,938-963; internal/core/engine.go:135-163; internal/core/runtime.go:369-386 -->

Things to know:

- Secrets are stored encrypted with the key in `vault.key`.
- **Chat** secrets reach the machine that runs the chat and are visible to `docker inspect`
  there, like any container environment. A **Chat** secret is readable by the agent, and so
  by anything that prompt-injects it: give agents test credentials, not production ones.
- Masking replaces exact values. A secret the agent transforms (base64, split) isn't
  recognised.
- Agents are told never to store secrets in memory.

<!-- source: docs/STATUS.md "Worth knowing"; internal/store/vault.go -->

## Network policy

**Project settings → Network** decides what a chat's container can reach on the internet:

| Policy | API value | What chats can reach |
|---|---|---|
| **Full internet** (default) | `open` | Any public host |
| **Allowlist** | `restricted` | Only the hosts you list, and presets |
| **No network** | `none` | Nothing. The model still works: it uses a separate channel. |

In **every** mode, these are refused: loopback, private and link-local addresses, CGNAT
(your tailnet), reserved ranges, and the server's own addresses and networks. The proxy
resolves the name first and checks the answers before it dials, so a DNS name pointing at
your LAN doesn't get through. A refused connection shows in the chat as a blocked-host line.

<!-- source: internal/core/net.go:21-128,230-245; internal/store/store.go:442,490-492; clients/desktop/src/ProjectDialog.qml ("Network") -->

### Allowlist entries

- An exact host: `api.stripe.com`.
- A wildcard: `*.example.com` matches any subdomain (`a.example.com`, `a.b.example.com`) but
  **not** `example.com` itself. List both if you need both.
- A preset:

| Preset | Hosts |
|---|---|
| `@npm` | `registry.npmjs.org`, `*.npmjs.org`, `registry.yarnpkg.com` |
| `@pypi` | `pypi.org`, `files.pythonhosted.org` |
| `@docker` | `registry-1.docker.io`, `auth.docker.io`, `production.cloudflare.docker.com`, `*.docker.io` |
| `@github` | `github.com`, `*.github.com`, `*.githubusercontent.com`, `codeload.github.com` |
| `@gitlab` | `gitlab.com`, `*.gitlab.com` |
| `@go` | `proxy.golang.org`, `sum.golang.org`, `storage.googleapis.com` |
| `@crates` | `crates.io`, `static.crates.io`, `index.crates.io` |
| `@pub` | `pub.dev`, `pub.dartlang.org`, `storage.googleapis.com` |
| `@debian` | `deb.debian.org`, `security.debian.org` |
| `@unity` | `*.unity.com`, `*.unity3d.com` |

<!-- source: internal/core/net.go:27-39,105-126 -->

```sh
sbctl project set <project-id> --network restricted --allow @go,@github,api.stripe.com
sbctl project set <project-id> --network none
```

Changes apply to running chats: the policy is pushed to machines when it changes.

<!-- source: docs/STATUS.md "Machines" (Egress is enforced on the machine with the project's policy, which is pushed to it when it changes) -->

### What a policy doesn't cover

- **It limits destinations, not what's sent.** Preset hosts such as GitHub and npm accept
  uploads.
- **Vendor-side tools.** What Anthropic or OpenAI do on their side (web fetch, remote MCP,
  URL inputs) doesn't go through the proxy. For projects without full internet, Switchboard
  drops the vendor beta headers that switch such features on, but it doesn't inspect request
  bodies.
- **The bootstrap build** uses Docker's network, not the policy.
- **Web search queries.** [Web search](web-search.md) runs on the control plane, so an
  **Allowlist** project's search words reach the search engines; only its results are
  marked when they're outside the list. **No network** projects don't get web search.

<!-- source: internal/core/kinds.go:64-91; docs/STATUS.md "Providers" -->
