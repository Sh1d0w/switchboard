---
title: sbctl Command Line
description: Every sbctl command and flag, the REST endpoint each one calls, and what it prints.
sidebar_position: 2
tags: [reference, cli]
---

`sbctl` is Switchboard's command-line client. It does what the desktop app does, from a terminal:
it adds providers, sets up projects, starts chats, sends messages, follows agents live and answers
the inbox. It is a thin client. Each command makes one or a few calls to the server's REST API
under `/api/v1` and prints the answer as text. This page covers every command the program
accepts, built from `cmd/sbctl/main.go`.

## Connecting to the server

<!-- source: cmd/sbctl/main.go:1-29, cmd/sbctl/main.go:964-992 -->

`sbctl` reads one setting, the `SB_ADDR` environment variable. It is the server's base URL, and
the default is `http://127.0.0.1:7777`, which is a server on this computer. Every request goes to
`$SB_ADDR/api/v1/...`.

```sh
# a server on this computer (the default)
sbctl project list

# another server, for example one on your tailnet
SB_ADDR=https://box.example.ts.net sbctl project list
```

There is no flag for the address, no config file and no token. The server has no accounts. It
trusts anything that can reach it, so it is meant to be reached only from this computer or your
tailnet.
If the server can't be reached, you get `error: cannot reach switchboardd at ...`.

<!-- source: internal/api/api.go:712-726 -->

Each request has a 10-minute timeout. The live views (`watch`, `--wait`, `project build`) stream
from `GET /api/v1/stream` and have no timeout.

## How arguments are parsed

<!-- source: cmd/sbctl/main.go:80-105 -->

- **Flags can go anywhere** on commands that take flags. `sbctl send c1 --wait "hi"` and
  `sbctl send c1 "hi" --wait` do the same thing. Go's `flag` package does the parsing, so `-wait`
  and `--wait` both work, and so do `--model ID` and `--model=ID`.
- **Repeatable flags** (`--repo`, `--env`, `--label`, `--machine-label`) can be given more than
  once.
- **Words are joined.** A message, task or name given as several words is joined with single
  spaces. Quote it anyway, so the shell leaves it alone.
- **Text that starts with a dash** reads as a flag. Put `--` in front of it:
  `sbctl send c1 -- "--force is wrong here"`. `--` protects only the one argument that follows it.
- **Commands without flags** (`chats`, `log`, `watch`, `rm`, `model`, `memory`, `skills`,
  `skill save`, `skill rm`, `artifacts`, `artifact`, `inbox`, `approve`, `deny`, `answer`,
  `provider rm`, `project rm`, `project list`,
  `project show`, `schedule list|run|rm`, `machine list|drain|resume|rm`) read their arguments by
  position. A word like `-h` there is taken as an id.

## Output

<!-- source: cmd/sbctl/main.go:645-808, cmd/sbctl/main.go:994-997 -->

- Most commands print plain text: one line per item, columns separated by spaces. There is no
  `--json` flag.
- `project show` and `models --test` print the server's answer as indented JSON.
- Commands that only change something (`rm`, `stop`, `model`, `project set`... see each command)
  print nothing, or a short confirmation, on success.
- `log`, `watch`, `send --wait`, `chat new --wait` and `project build` color their lines with ANSI
  escape codes. They do this even when the output isn't a terminal. To strip the colors, pipe
  through `sed 's/\x1b\[[0-9;]*m//g'`, as `scripts/smoke.sh` does.

## Exit codes

<!-- source: cmd/sbctl/main.go:69-78 -->

| Code | When |
| --- | --- |
| `0` | The command succeeded. Also for `sbctl`, `sbctl help`, `-h` and `--help`, and for `-h` after a command with flags. That prints Go's flag list, which has no descriptions. |
| `1` | Anything went wrong: a missing argument, an unknown command, an error from the server, or the server couldn't be reached. The message goes to stderr as `error: ...`. |
| `2` | A flag the command doesn't know (Go's `flag` package exits with 2). |

Server errors come through as the server's own `error` text, or as `HTTP <code>: <body>` when the
answer isn't JSON.

:::note
`--wait` and `project build` exit `0` when they finish watching, even if the chat ended in an
error or the image build failed. Check the printed lines, or `project show` for `build_status`.
:::

<!-- source: cmd/sbctl/main.go:851-859, cmd/sbctl/main.go:921-927 -->

## Built-in help

<!-- source: cmd/sbctl/main.go:31-73 -->

`sbctl`, `sbctl help`, `sbctl -h` and `sbctl --help` print this text, exactly:

```text
sbctl — Switchboard from the terminal

  sbctl machine add <name> [--label L]... [--capacity N]   another computer to run chats on
  sbctl machine list | drain <id> | resume <id> | rm <id> [--now]  (rm drains first; --now doesn't wait)
  sbctl automation add <project> --name N (--cron "0 9 * * 1-5" | --once "2026-12-01 09:00") "instructions"
                     [--tz Z] [--repo R]... [--model ID] [--mode helper|chat] [--notify never|attention|always]
                     [--after archive|keep] [--allow-push] [--allow-pr] [--paused]   an agent on a timetable
  sbctl automation list [project] | set <id> [flags] | pause|resume|run|rm|runs <id>
  sbctl automation preview (--cron C | --once T) [--tz Z]       next runs of a timetable
  sbctl schedule add|list|run|rm …                   (older form of automation)
  sbctl provider add <name> <base-url> [--key KEY]   add an OpenAI-compatible endpoint
  sbctl provider add <name> --kind anthropic|openai|google|openrouter --key KEY   add a vendor's API
  sbctl provider enable <id> <model>...               the OpenRouter models to offer (others stay in its catalog)
  sbctl provider list | rm <id>
  sbctl models [--test <model-id>] [--resolve NAME]   list models / run the capability test / resolve a name
  sbctl project create <name> [project flags]
  sbctl project set <id> [project flags]             change only the settings you name
      project flags: [--repo name=url]... [--model ID] [--bootstrap-file F] [--start-hook-file F]
                     [--env K=V]... [--network open|restricted|none] [--allow host,*.host,@npm]
                     [--machine-label L]... [--fallback-model ID] [--advisor ID|off|default]
                     [--agent-model ID|""]
                     (--fallback-model: switch to it when the provider keeps rate limiting;
                      --agent-model: the model agents start on unless one is named; "" the
                      model of the chat that starts them;
                      --advisor: the model its agents and plain chats consult, none, or the server's)
  sbctl project list | show <id>
  sbctl project secret <id> <NAME> <value> [--scope chat|start|build]
  sbctl project build <id> [--force]
  sbctl chat new <project-id> [--orchestrator] [--model ID] [--title T] [--wait] [--allow push,pr] [message]
  sbctl send <chat-id> <message> [--wait] [--allow push,pr] [--mention MODEL-ID]...
                                                     --wait: follow until it and its agents finish
                                                       (chat new: only with a message)
                                                     --allow: your message permits pushing (push),
                                                       opening a PR (pr), or both (push,pr)
                                                     --mention: @mention that model (repeatable): the
                                                       coordinator runs the work on it, any other chat
                                                       switches to it; the server adds the @token
  sbctl chats <project-id>                           tree of chats and agents
  sbctl log <chat-id>                                transcript
  sbctl watch <project-id>                           live activity of the whole project
  sbctl stop <chat-id> [--tree]
  sbctl compact <chat-id>                            summarise the chat's context now (after its turn)
  sbctl clear <chat-id>                              clear the chat's context: its agent's next turn
                                                       starts afresh (the transcript stays)
  sbctl rm <chat-id>                                 delete a chat and its agents, with all they made
  sbctl project rm <id>                              delete a project with everything in it
  sbctl model <chat-id> <model-id>                   switch a chat to another model
  sbctl effort <chat-id> <level|default>             a chat's reasoning effort (low, medium, high,
                                                       xhigh, max… as its model takes; default: none)
  sbctl memory <project-id> [path]
  sbctl memory tidy <project-id> [--wait]            tidy memory now: merge duplicates, drop stale facts
  sbctl memory revert <project-id> <commit>...       undo memory commits (newest first) with a new one
  sbctl skills <project-id> [name]                   list a project's skills (as /name), or show one
  sbctl skill save <project-id> <name> <file.md>      add or replace a project skill (frontmatter + text)
  sbctl skill rm <project-id> <name>                 (a skill name may start with / or not)
  sbctl artifacts <project-id> [words]               list (or search) a project's artifacts
  sbctl artifact <id> | artifact rm <id>...          show one, or delete some for good
  sbctl inbox | answer <inbox-id> <text> | approve <inbox-id> [--always] | deny <inbox-id>
                                                     --always: a connected tool's call, and allow that tool from now on
  sbctl mcp list | catalog | add <name> <url> (--oauth | --key KEY | --none) | connect <id>
  sbctl mcp on <id> | off <id> | disconnect <id> | rm <id> | tools <id>   connected tools (remote MCP servers)
  sbctl project mcp list|on|off|attach|detach|policy|calls <project> …   a project's connected tools
```

### What the help text leaves out

- **`--repo` doesn't need `name=`.** Given a bare URL, the name is the URL's last path part
  without `.git`.
  <!-- source: cmd/sbctl/main.go:590-600 -->
- **`provider add --kind` also accepts `openai-compatible`** (the default). A vendor kind
  (`anthropic`, `openai` or `google`) can take a base URL too; `openrouter` can't.
  <!-- source: cmd/sbctl/main.go:473, internal/core/kinds.go:103-125 -->
- The help text doesn't mention `SB_ADDR` or `help` itself.
- **`automation add` and `automation set` also take `--allow-mcp-ask`** (its runs may use
  connected tools set to Ask without asking). See [Automations](#automations).
- **`mcp add` has more flags** than the help line shows: `--preset`, `--scope`, `--on`,
  `--client-id`, `--client-secret`, `--header`, `--scheme`, and `mcp connect` takes `--port`. See
  [Connected tools](#connected-tools).
- The "usage:" error of `project build` doesn't list `--force`.

## Providers and models

A provider is an LLM endpoint: your own OpenAI-compatible server, or a vendor's API. Its models
become the models your chats can use.

### sbctl provider add

<!-- source: cmd/sbctl/main.go:432-456, internal/api/api.go:739-766, internal/core/kinds.go:30-60, internal/core/kinds.go:103-125 -->

```text
sbctl provider add <name> [<base-url>] [--kind KIND] [--key KEY]
```

This adds a provider and lists its models right away. It calls `POST /api/v1/providers` with
`name`, `kind`, `base_url` and `api_key`.

- `--kind` is `openai-compatible` (the default), `anthropic`, `openai`, `google` or `openrouter`.
  OpenRouter's address is fixed, its key is checked first, and it starts with no models:
  choose them with `provider enable` (or in the app).
- An OpenAI-compatible endpoint needs a base URL. A vendor kind fills in the vendor's own URL when
  you leave it out, and needs `--key`.
- A vendor's base URL must end in `/v1` (`/v1beta` for Google).

It prints `provider ID added`, then one `  model ID` line per model. If the provider was saved
but its models couldn't be listed, it also prints `warning: ...`.

```sh
sbctl provider add rtx5090 http://localhost:8000/v1
sbctl provider add claude --kind anthropic --key "$ANTHROPIC_API_KEY"
```

The key is stored on the server. Chat containers never see it: the server's gateway adds it to
each request.

### sbctl provider enable

<!-- source: cmd/sbctl/main.go:481-492, internal/core/openrouter.go:277-333 -->

```text
sbctl provider enable <provider id> <model>...
```

For OpenRouter: makes exactly these catalog models the provider's models (`PUT
/api/v1/providers/{id}/models`) and prints them. Models without tool calling, batch-only ones,
and ones still in use (to turn off) are refused.

### sbctl models --resolve

<!-- source: cmd/sbctl/main.go:119-128, internal/core/modelres.go:128-345 -->

```text
sbctl models --resolve "opus 5.5"
```

Prints the model id a name resolves to, by the rules `spawn_agent` uses, or the error with
the candidates.

<!-- source: internal/core/net.go:21-25 -->

### sbctl provider list

<!-- source: cmd/sbctl/main.go:457-465 -->

```text
sbctl provider list
```

This calls `GET /api/v1/providers`. It prints one line per provider: the id, name, base URL and
`key=true` or `key=false`, which says whether a key is set. The key itself is never shown.

### sbctl provider rm

<!-- source: cmd/sbctl/main.go:466-470, internal/api/api.go:65-67 -->

```text
sbctl provider rm <id>
```

This deletes a provider with `DELETE /api/v1/providers/{id}`.

```sh
sbctl provider rm "$PROVIDER"
```

### sbctl models

<!-- source: cmd/sbctl/main.go:115-136, internal/api/api.go:76-83, internal/api/api.go:133-145 -->

```text
sbctl models [--test <model-id>]
```

With no flag, this calls `GET /api/v1/models`. It prints each model's id, then its capabilities
as JSON.

With `--test`, it calls `POST /api/v1/models/test` for that model. The test checks tool calling
three times and vision with a known-answer image, then prints the result as JSON. Run it before
you give a model real work, because agents depend on tool calling.

```sh
sbctl models
sbctl models --test "$MODEL"
```

## Projects

A project holds repositories, a bootstrap script that builds its container image, settings,
secrets and chats.

### sbctl project create

<!-- source: cmd/sbctl/main.go:475-592, internal/api/api.go:769-891, internal/core/agentcfg.go:139-143 -->

```text
sbctl project create <name> [--repo name=url]... [--model ID] [--bootstrap-file F]
                     [--start-hook-file F] [--env K=V]... [--network open|restricted|none]
                     [--allow LIST] [--machine-label L]... [--fallback-model ID] [--advisor ID|off|default]
                     [--agent-model ID]
```

This creates a project with `POST /api/v1/projects` and prints its id. If the name is several
words, they're joined.

| Flag | Sends | What it sets |
| --- | --- | --- |
| `--repo name=url` | `repos` | A repository to clone. Repeat it for more. A bare URL takes its name from the URL. |
| `--model ID` | `default_model` | The model new chats use. Without it, the server picks the first model that can call tools. |
| `--bootstrap-file F` | `bootstrap` | A script, read from local file `F`, that builds the project's image. |
| `--start-hook-file F` | `start_hook` | A script, read from local file `F`, that a chat's container runs at start. Lean coordinator chats don't get it. |
| `--env K=V` | `env` | A plain environment variable for chats. Repeat it for more. Names are letters, digits and `_`, and don't start with a digit. |
| `--network M` | `network` | `open` (the default), `restricted` or `none`. See [Network policy](#network-policy). |
| `--allow LIST` | `allow` | The comma-separated allowlist for `restricted`. |
| `--machine-label L` | `machine_labels` | Chats run only on machines that have all these labels. Repeat it for more. |
| `--fallback-model ID` | `fallback_model` | A model to switch to when the provider keeps rate limiting. |
| `--agent-model ID` | `default_agent_model` | The model agents start on unless the user names one. `""` (the default): the model of the chat that starts them. |

When the project has a default model, the server also creates its main chat (the orchestrator).

```sh
sbctl project create myproj --repo api=https://github.com/me/api.git --bootstrap-file bootstrap.sh
sbctl project create smoke-calc --bootstrap-file bootstrap.sh --env SMOKE_VAR=hello-from-env
```

### sbctl project list

<!-- source: cmd/sbctl/main.go:593-601 -->

```text
sbctl project list
```

This calls `GET /api/v1/projects`. It prints one line per project: the id, name,
`model=`, `network=` and `image=`. `image=` shows the image's build status.

### sbctl project show

<!-- source: cmd/sbctl/main.go:602-611, internal/api/api.go:894-902 -->

```text
sbctl project show <id>
```

This calls `GET /api/v1/projects/{id}` and prints the answer as JSON. The answer has two parts:
`project` (all its settings) and `secrets` (each secret's name and scope, never its value).

```sh
sbctl project show "$PROJ" | jq -r .project.image
```

### sbctl project set

<!-- source: cmd/sbctl/main.go:568-592, internal/api/api.go:784-860, internal/api/api.go:904-937 -->

```text
sbctl project set <id> [--bootstrap-file F] [--start-hook-file F] [--env K=V]... [--model ID]
                       [--network M] [--allow LIST] [--repo name=url]... [--machine-label L]...
                       [--fallback-model ID]
```

This changes a project with `PATCH /api/v1/projects/{id}` and prints `updated ID`. The flags are
the same as for `project create`. Only the flags you give are sent.

:::warning
Each list flag replaces the whole list. `--env` replaces all variables, `--repo` all
repositories, `--allow` the whole allowlist and `--machine-label` all labels. To add one
variable, pass all of them again. (`sbctl project show` lists the current ones.)
:::

<!-- source: internal/api/api.go:792, internal/api/api.go:806, internal/api/api.go:831, internal/api/api.go:834 -->

A new bootstrap script starts an image rebuild in the background. Running chats keep their
container.

```sh
sbctl project set "$PROJ" --start-hook-file hook.sh
sbctl project set "$PROJ" --machine-label gpu
sbctl project set "$PROJ" --fallback-model "$OTHER_MODEL"
```

sbctl can't empty a list. `--allow ""` sends `"allow": null`, which the server reads as "not
given", so the old allowlist stays. The same goes
for variables and repositories.

<!-- source: cmd/sbctl/main.go:523-553 -->

### sbctl project build

<!-- source: cmd/sbctl/main.go:620-640, cmd/sbctl/main.go:892-930, internal/api/api.go:180-197 -->

```text
sbctl project build <id> [--force]
```

This builds the project's image with `POST /api/v1/projects/{id}/build` (`?force=1` with
`--force`). If the image already matches the bootstrap script, it prints
`image ready (up to date, nothing to build)` and stops. Otherwise it streams the build log from
`GET /api/v1/stream` until the build is ready or fails. (It first notes the project's latest
event with `GET /api/v1/projects/{id}/last_event`. While the stream is quiet, it checks
`GET /api/v1/projects/{id}` in case the build already finished.) `--force` rebuilds even an
up-to-date image.

```sh
sbctl project build "$PROJ"
```

### sbctl project rm

<!-- source: cmd/sbctl/main.go:563-567, internal/api/api.go:159-168, internal/core/cleanup.go:317-373, internal/store/cleanup.go:89-154 -->

```text
sbctl project rm <id>
```

This deletes a project and everything in it with `DELETE /api/v1/projects/{id}`: its chats,
repositories, memory, secrets, schedules and image. There is no confirmation and no undo. The
command returns at once. The cleanup runs on in the background on the server.

## Secrets and variables

A project has two kinds of settings for its environment:

- **Variables** (`--env K=V` on `project create` or `project set`) are plain values, visible in
  `project show`.
- **Secrets** are stored values that `project show` never prints. Each one has a scope that
  decides where it is used.

### sbctl project secret

<!-- source: cmd/sbctl/main.go:612-619, internal/api/api.go:939-963, internal/core/runtime.go:365-382 -->

```text
sbctl project secret <id> <NAME> <value> [--scope chat|start|build]
```

This sets (adds or replaces) a secret with `PUT /api/v1/projects/{id}/secrets/{name}`. The name
follows the same rule as variable names.

| Scope | Where the value goes |
| --- | --- |
| `chat` (default) | An environment variable in every chat's container. |
| `start` | Only the start hook gets it. |
| `build` | Only the image build (the bootstrap script) gets it. |

Scope keeps a value out of places that don't need it. For example, a deploy key a build needs
doesn't have to be readable by the agent.

```sh
sbctl project secret "$PROJ" NPM_TOKEN "$NPM_TOKEN" --scope build
sbctl project secret "$PROJ" API_KEY s3cr3t --scope chat
```

The value is a command-line argument, so it can land in your shell history. Pass it from a
variable as shown. sbctl has no command to delete a secret. The API has
`DELETE /api/v1/projects/{id}/secrets/{name}`.

<!-- source: internal/api/api.go:199-202 -->

## Network policy

Chat containers have no network of their own. Their only way out is a proxy that applies the
project's policy. You set it with `--network` and `--allow` on `project create` or `project set`.

<!-- source: internal/core/net.go:21-39, internal/core/net.go:105-125, internal/core/net.go:141-156, internal/api/api.go:816-823 -->

| `--network` | What chats can reach |
| --- | --- |
| `open` | Any public internet address. This is the default. |
| `restricted` | Only the hosts in `--allow`. |
| `none` | Nothing. |

In every mode, private, loopback, link-local and tailnet addresses are refused. That keeps
agents away from your LAN and your other machines.

`--allow` is a comma-separated list. Each entry is one of:

- an exact host, like `api.example.com`;
- a wildcard, like `*.example.com`, which matches any name ending in `.example.com`;
- a preset: `@npm`, `@pypi`, `@docker`, `@github`, `@gitlab`, `@go`, `@crates`, `@pub`,
  `@debian` or `@unity`. Each one expands to that registry's hosts.

```sh
sbctl project set "$PROJ" --network restricted --allow @npm,@github,api.example.com
sbctl project set "$PROJ" --network open
```

Don't confuse this `--allow` with the one on `chat new` and `send`, which grants push and PR
permission.

## Chats and messages

A chat runs in its own container on its own branch, `sb/` followed by the chat id. A coordinator
(orchestrator) chat can start agent chats, and agents report back to it.

### sbctl chat new

<!-- source: cmd/sbctl/main.go:173-206, internal/api/api.go:965-1008 -->

```text
sbctl chat new <project-id> [--orchestrator] [--model ID] [--title T] [--allow push,pr] [--wait] [message]
```

This creates a chat with `POST /api/v1/projects/{id}/threads` and prints its id. When you give a
message, it becomes the chat's first message and the chat starts working. Before creating it,
sbctl notes the project's latest event (`GET /api/v1/projects/{id}/last_event`), so `--wait`
shows everything from the new chat on.

| Flag | What it does |
| --- | --- |
| `--orchestrator` | Creates the chat with kind `orchestrator` instead of `chat`. |
| `--model ID` | The model to use. Without it, the project's default model. |
| `--title T` | A title. Without it, `Orchestrator` or `New chat`. |
| `--allow push,pr` | The first message grants permission to push and/or open a pull request. See [send](#sbctl-send). |
| `--wait` | After creating it, follows the chat live until it and all its agents finish. Only works with a message. |

```sh
sbctl chat new "$PROJ" --orchestrator --wait "Add rate limiting to the API, with tests"
CHAT=$(sbctl chat new "$PROJ" "Write a README for calc")
```

### sbctl send

<!-- source: cmd/sbctl/main.go:207-232, cmd/sbctl/main.go:879-959, cmd/sbctl/main.go:999-1006, internal/api/api.go:445-455, internal/core/tools.go:365-375 -->

```text
sbctl send <chat-id> <message> [--wait] [--allow push,pr] [--mention MODEL-ID]...
```

This posts your message with `POST /api/v1/threads/{id}/messages`. First it looks the chat up
with `GET /api/v1/threads/{id}` to find its project, and notes the project's latest event with
`GET /api/v1/projects/{id}/last_event`.

- `--wait` follows the chat live on `GET /api/v1/stream`. It returns when the chat and every
  agent under it are idle with no messages waiting, which it checks with
  `GET /api/v1/projects/{id}/threads`. Then it prints `— done`. `chat new --wait` works the
  same way.
- `--allow push`, `--allow pr` or `--allow push,pr` attaches a grant to this message. `push`
  lets the chat push its own branch. `pr` lets it open a pull request, and push too. Only
  these two words count (any case, comma-separated, or `--allow` given twice); anything else is an error and nothing is
  sent, so a typo can't send your message without the permission you meant.
  <!-- source: cmd/sbctl/main.go:106-120 -->
- `--mention <model-id>` (repeatable) @mentions that model, as picking it with `@` in the
  app does. The server writes the token (`@<label>`, plus ` · <account>` when another account
  has a model with that label) and appends it to your message. In the project's main chat it
  names the exact model and account for the work; in any other chat it switches the chat to
  that model first, and two different models are refused. A model id that's gone is refused
  ("no longer available").

**Why grants:** an agent never pushes or opens a PR just because it decided to. You give that
permission with your message, and it lasts only for the turn that message starts, on the chat's
own branch. A coordinator passes it on to the agents it starts or messages in that turn, and
they too may use it only for their own branch. Without a grant, or for any other branch, the
push waits in your inbox as an approval.

<!-- source: internal/core/ctl.go:163-180, internal/core/base.go:37-46, internal/core/tools.go:142, internal/core/tools.go:371-375, internal/core/tools.go:546-549 -->

```sh
sbctl send "$CHAT" --wait "Run the tests and fix what fails"
sbctl send "$MAIN" --wait --allow push "Push your branch now."
sbctl send "$CHAT" --allow push,pr "Looks good. Push it and open a PR."
sbctl send "$MAIN" "Review the PR with" --mention "$WORK_OPUS"   # "… with @Claude Opus 5.5 · Work"
```

### sbctl chats

<!-- source: cmd/sbctl/main.go:233-242, cmd/sbctl/main.go:1007-1021, internal/api/api.go:203-213 -->

```text
sbctl chats <project-id>
```

This calls `GET /api/v1/projects/{id}/threads` and prints the project's chats as a tree, oldest
first. Agents are indented under the chat that started them. Each line shows the id, the title
(the role, for an agent), the status and the model. Then, when there are any, the pending
spawns (`GET /api/v1/projects/{id}/pending-spawns`): spawns the coordinator asked for that the
agent limit refused, not started yet, each with its id, role, the chat that asked and its task.

```sh
sbctl chats "$PROJ"
```

### sbctl log

<!-- source: cmd/sbctl/main.go:201-212, internal/api/api.go:436-444 -->

```text
sbctl log <chat-id>
```

This prints a chat's transcript from `GET /api/v1/threads/{id}/events`: your messages, the
agent's replies, tool calls with a one-line output, todos, agent activity and approvals.
It returns up to 5000 events.

```sh
sbctl log "$CHAT" | sed 's/\x1b\[[0-9;]*m//g' | less
```

### sbctl watch

<!-- source: cmd/sbctl/main.go:213-217, cmd/sbctl/main.go:810-860 -->

```text
sbctl watch <project-id>
```

This shows a whole project's activity live, from the server's event stream
(`GET /api/v1/stream?project=...&since=...`). It starts after the project's latest event, which it
gets from `GET /api/v1/projects/{id}/last_event`. Replies stream as they're written. It runs
until you press Ctrl+C.

```sh
sbctl watch "$PROJ"
```

### sbctl stop

<!-- source: cmd/sbctl/main.go:223-234, internal/api/api.go:477-479, internal/core/runtime.go:1013-1033 -->

```text
sbctl stop <chat-id> [--tree]
```

This stops a chat with `POST /api/v1/threads/{id}/stop` (`?tree=1` with `--tree`). Stopping
cancels the current turn and drops messages that haven't been delivered yet. It also ends the
turn's push/PR grant and denies any tool approvals that are waiting. `--tree` stops every agent
under the chat too.

```sh
sbctl stop "$ORCH" --tree
```

### sbctl compact and sbctl clear

<!-- source: cmd/sbctl/main.go, internal/api/api.go, internal/core/contextactions.go -->

```text
sbctl compact <chat-id>
sbctl clear <chat-id>
```

These are the composer's `/compact` and `/clear`. `compact` summarises the chat's
conversation now, the same compaction the agent does on its own as its context fills
(`POST /api/v1/threads/{id}/compact`); the chat shows "Context compacted" when it's done.
`clear` frees the chat's context (`POST /api/v1/threads/{id}/clear`): the agent's next turn
starts a fresh session with only its instructions, the project's memory and skills; the
transcript, branch, workspace, todos and artifacts stay. A chat at work does either when its
turn ends, and sbctl says so. `compact` fails with "Nothing to compact yet" when the agent has
no conversation (or it was just cleared).

```sh
sbctl compact "$ORCH"
```

### sbctl model

<!-- source: cmd/sbctl/main.go:235-239, internal/api/api.go:404-435 -->

```text
sbctl model <chat-id> <model-id>
```

This switches a chat to another model with `PATCH /api/v1/threads/{id}` (`model_id`).

```sh
sbctl model "$CHAT" "$OTHER_MODEL"
```

### sbctl effort

<!-- source: cmd/sbctl/main.go (case "effort"), internal/api/api.go (PATCH /threads/{id}), internal/core/effort.go -->

```text
sbctl effort <chat-id> <level|default>
```

This sets a chat's reasoning effort with `PATCH /api/v1/threads/{id}` (`effort`): a level its
model takes (`sbctl models` shows `caps.efforts`), or `default` to clear it (the project's
default effort then applies, else the model's own). A level the model doesn't take is refused
with the ones it does.

```sh
sbctl effort "$CHAT" high
sbctl effort "$CHAT" default
```

### sbctl rm

<!-- source: cmd/sbctl/main.go:218-222, internal/api/api.go:169-179, internal/core/cleanup.go:196-205, internal/core/cleanup.go:224-298, internal/store/cleanup.go:18-70 -->

```text
sbctl rm <chat-id>
```

This deletes a chat and all its agents with `DELETE /api/v1/threads/{id}`, with everything they
made: branches, transcripts and artifacts. There is no confirmation and no undo. The command
returns at once. The server finishes the cleanup in the background.

You can't delete a project's main chat this way. The server answers
`the project's main chat can't be deleted on its own: delete the project instead`, because the
main chat goes only with its project (`sbctl project rm`).

### Marking a chat done

sbctl has no `done` command. To archive a finished chat and free its disk, use the desktop app or
`POST /api/v1/threads/{id}/done`.

<!-- source: internal/api/api.go:527-539 -->

## Inbox and approvals

Agents ask you questions, and ask permission to push, run a command or call a connected
tool, through the inbox.

### sbctl inbox

<!-- source: cmd/sbctl/main.go:338-363, internal/api/api.go:568-575 -->

```text
sbctl inbox
```

This calls `GET /api/v1/inbox` and lists open items, one line each: the id, the kind in
brackets, the chat id and the body. Under a question with options it lists each option's label,
with `(recommended)` and a description when there is one. For a yes/no question it prints
`- Yes / No`.

A connected tool call (`[approval]` with `"action":"mcp_call"`) shows its body as stored:
the server, the tool, its title and the exact arguments as JSON. A sign-in item
(`[mcp_auth]`, no chat id) says which server needs you to sign in again and why; sign in with
[`sbctl mcp connect`](#sbctl-mcp-connect), or dismiss it with `sbctl answer <inbox-id> dismiss`.

### sbctl answer

<!-- source: cmd/sbctl/main.go:369-373, internal/core/ask.go:96-133 -->

```text
sbctl answer <inbox-id> <text>
```

This answers a question with `POST /api/v1/inbox/{id}/answer`. Each kind of question takes a
different answer:

- **Choice question:** give an option's label exactly.
- **Yes/no question:** give `Yes` or `No`.
- **Several options allowed:** give one label per line.
- **Free-text question:** any text.

The question decides whether other answers are allowed too.

```sh
sbctl answer "$ITEM" Postgres
sbctl answer "$ITEM" "$(printf 'Linux\nmacOS')"
```

### sbctl approve and sbctl deny

<!-- source: cmd/sbctl/main.go:364-368, internal/core/tools.go:563-610, internal/core/skills.go:658-712 -->

```text
sbctl approve <inbox-id> [--always]
sbctl deny <inbox-id>
```

These answer an approval with `POST /api/v1/inbox/{id}/answer`, sending the text `approve` or
`deny`. An approval is one of these:

- a push or pull request the chat had no grant for;
- a command waiting in a project that asks before running tools;
- a skill an agent wants to save. See [Skills](#skills);
- an automation an agent proposes;
- a call to a [connected tool](../concepts/connected-tools.md) set to Ask. `--always` also
  sets that tool to Allow for the project (it sends `"always": true`), so its next calls run
  without asking.

Denying a push throws away the staged commit. A skill is saved only if you approve it. In
`log` and `watch`, the request shows the skill's full text, so you can read it before you decide.

An agent's bootstrap script proposal is approved the same way. In `log` and `watch`, the request
shows what it does (set, change or remove the script), its reason, the names of the build
secrets the script can read, and the diff against the current script, so you can read it before
you decide. Approving builds the image from it first and saves the script only if the build
succeeds; nothing is saved if the script or the build secrets' names changed after the agent
read them.

```sh
APPROVAL=$(sbctl inbox | awk '/approval/ {print $1; exit}')
sbctl approve "$APPROVAL"
```

## Memory

### sbctl memory

<!-- source: cmd/sbctl/main.go:240-257, internal/api/api.go:215-236 -->

```text
sbctl memory <project-id> [path]
```

Memory is the notes agents keep for a project. With only a project id, this lists the memory
files from `GET /api/v1/projects/{id}/memory`, one path per line. With a path, it prints that
file from `GET /api/v1/projects/{id}/memory/{path}`.

```sh
sbctl memory "$PROJ"
sbctl memory "$PROJ" "$FILE"   # a path from the list above
```

### sbctl memory tidy, sbctl memory revert

<!-- source: cmd/sbctl/main.go:1094-1160, internal/api/memtidy.go -->

```text
sbctl memory tidy <project-id> [--wait]
sbctl memory revert <project-id> <commit>...
```

`memory tidy` starts a [memory tidy](../concepts/memory-hygiene.md) now and prints its chat
id. With `--wait` it follows the tidy's work and ends with its summary line and the diff of
what changed; it stops with an error if the tidy fails or is stopped. `memory revert` undoes
memory commits (a tidy's, from its `memory_tidied` event) with one new commit and prints
it.

## Skills

<!-- source: internal/core/skills.go:22-46, internal/core/skills.go:598-623, internal/core/runtime.go:940-948 -->

A skill is a written set of instructions for one kind of task, such as writing the bootstrap
script. Every agent in the project can use it, whatever its model.

- **System skills** ship with Switchboard and are read-only: `bootstrap`, `code-review`, `html-artifact` and `design-canvas`.
- **Project skills** are yours. A project skill replaces the system skill of the same name.
- **How agents use them:** agents see a list of names and descriptions, and load a skill's text
  when a task matches it.
- **How you run one:** start a message with a slash and the skill's name, for example
  `sbctl send "$CHAT" "/bootstrap"`. The server adds the skill's instructions to the message, so
  this works from sbctl as well as from the app.
- **What a skill can't do:** it runs nothing and grants nothing. Push and PR permission still
  come only from your own message.

### sbctl skills

<!-- source: cmd/sbctl/main.go:303-330, internal/api/skills.go:17-38, internal/core/skills.go:290-354 -->

```text
sbctl skills <project-id> [name]
```

With only a project id, this lists the project's skills from
`GET /api/v1/projects/{id}/skills`. Each line shows the name after a `/`, then `system` or
`project`, then the description. A system skill that a project skill replaces is marked
`(replaced by the project's)`.

With a name, it shows the skill in effect under that name, using
`GET /api/v1/projects/{id}/skills/{name}`. It prints a heading line, then an `arguments:` line
if the skill has one, then the instructions. The name works with or without the `/`, here and
in `skill save` and `skill rm`, so you can paste it as the list shows it.
<!-- source: cmd/sbctl/main.go:122-123 -->

```sh
sbctl skills "$PROJ"
sbctl skills "$PROJ" bootstrap
```

### sbctl skill save

<!-- source: cmd/sbctl/main.go:331-343, internal/api/skills.go:39-71, internal/core/skills.go:38-46, internal/core/skills.go:63-142, internal/core/skills.go:156-203, internal/core/skills.go:454-523 -->

```text
sbctl skill save <project-id> <name> <file.md>
```

This adds a project skill, or replaces one, from a local Markdown file. It sends the file as
`content` to `PUT /api/v1/projects/{id}/skills/{name}` and prints nothing on success.

The file starts with a short front-matter block, then the instructions:

```markdown
---
name: release
description: Tag and publish a new version
arguments: the version number (optional)
---
1. Run the tests.
2. ...
```

The server checks the file before it saves it:

- `name` must match the name you give on the command line. It is 1 to 40 lowercase letters,
  digits and dashes.
- `description` is required. It is one line of at most 200 characters.
- `arguments` is optional (`argument-hint` also works). It is one line of at most 100
  characters.
- The instructions can't be empty, can be at most 32 KB, and can't contain control or invisible
  characters.
- A project has at most 100 skills.
- A skill that contains the value of one of the project's secrets is refused. Every agent reads
  skills as plain text, so refer to a secret by its name.

sbctl doesn't send a base version, so a save replaces whatever is there, even if someone changed
it meanwhile. Your own saves don't need approval. When an agent wants to save a skill, you
approve it in the inbox, because agents follow a skill like your own words.

```sh
sbctl skill save "$PROJ" release release.md
```

### sbctl skill rm

<!-- source: cmd/sbctl/main.go:331-334, internal/api/skills.go:73-78, internal/core/skills.go:525-555 -->

```text
sbctl skill rm <project-id> <name>
```

This deletes a project skill with `DELETE /api/v1/projects/{id}/skills/{name}`. If it replaced a
system skill, the system skill comes back. System skills can't be deleted. The project keeps
the skill's history in git.

```sh
sbctl skill rm "$PROJ" release
```

## Artifacts

Artifacts are documents agents write for you, like plans, reports and notes, and they're
versioned.

### sbctl artifacts

<!-- source: cmd/sbctl/main.go:299-315, internal/api/artifacts.go:18-30, internal/store/artifacts.go:110-142 -->

```text
sbctl artifacts <project-id> [words]
```

This lists a project's artifacts, newest first, with `GET /api/v1/projects/{id}/artifacts`. Add
words to search (`?q=`). Each line shows the id, `v` with the version number, the kind in
brackets, the title and a snippet: the first line, or the matching text when you search. The
server returns up to 200.

```sh
sbctl artifacts "$PROJ"
sbctl artifacts "$PROJ" rate limiting
```

### sbctl artifact

<!-- source: cmd/sbctl/main.go:316-337, internal/api/api.go:541-549 -->

```text
sbctl artifact <id>
```

This prints one artifact from `GET /api/v1/artifacts/{id}`. First comes a heading line with the
title, version, kind and author, then the content.

### sbctl artifact rm

<!-- source: cmd/sbctl/main.go:320-331, internal/api/artifacts.go:31-43 -->

```text
sbctl artifact rm <id>...
```

This deletes artifacts for good, one `DELETE /api/v1/artifacts/{id}` at a time, and prints
`deleted ID` for each. It stops at the first one that fails, so the ones before it are already
gone.

```sh
sbctl artifact rm "$AR1" "$AR2"
```

## Automations

An automation starts an agent with instructions on a timetable; see [Automations](../concepts/automations.md).

### sbctl automation add

```
sbctl automation add <project> --name N (--cron "0 9 * * 1-5" | --once "2026-12-01 09:00") [options] "instructions"
```

Options: `--tz Europe/Berlin` (default this computer's zone), `--repo NAME` (repeat; default all), `--model ID`, `--mode helper|chat`, `--notify never|attention|always`, `--after archive|keep`, `--allow-push`, `--allow-pr`, `--allow-mcp-ask` (its runs may use connected tools set to Ask without asking, only while running), `--paused`. `--cron` is read in the time zone; `--once` is a local date and time there. Prints `automation ID added: <timetable in words>`.

### sbctl automation set

```
sbctl automation set <id> [--name N] [--cron C | --once T] [--task "instructions"] [options]
```

Changes only the flags given, and prints the timetable and the new revision. Switch a flag
such as `--allow-mcp-ask` off with `--allow-mcp-ask=false`.

### sbctl automation list, runs, preview

`list [project]` prints one line per automation (id, on or paused, name, timetable, next run) and its last run. `runs <id>` prints its run history. `preview (--cron C | --once T) [--tz Z]` prints a timetable in words and its next three runs, or what's wrong with it.

### sbctl automation pause, resume, run, rm

Switch it off or on, start a run now (prints the run's chat), or delete it with its history.

### sbctl schedule (older form)


A schedule starts an agent under the project's main chat at set times. The agent does the task,
reports back and is archived like any agent.

<!-- source: internal/core/schedules.go:13-75 -->

### sbctl schedule add

<!-- source: cmd/sbctl/main.go:384-397, internal/api/api.go:293-304 -->

```text
sbctl schedule add <project> --name N --cron "0 3 * * *" "task"
```

This adds a schedule, turned on, with `POST /api/v1/projects/{id}/schedules`, and prints
`schedule ID added`. `--cron` takes the usual five fields: minute, hour, day of month, month,
day of week. Both a name and a task are required, and the server refuses a cron line that never
comes round.

```sh
sbctl schedule add "$PROJ" --name nightly-deps --cron "0 3 * * *" "Update dependencies and run the tests"
```

### sbctl schedule list

<!-- source: cmd/sbctl/main.go:398-413, internal/api/api.go:285-292 -->

```text
sbctl schedule list <project>
```

This calls `GET /api/v1/projects/{id}/schedules`. It prints one line per schedule: the id, name,
cron line and the next run (`next YYYY-MM-DD HH:MM`), or `off`. If the last run failed, a second
line gives the reason.

### sbctl schedule run

<!-- source: cmd/sbctl/main.go:414-420, internal/api/api.go:320-327 -->

```text
sbctl schedule run <id>
```

This runs a schedule now with `POST /api/v1/schedules/{id}/run` and prints
`started agent ID`.

### sbctl schedule rm

<!-- source: cmd/sbctl/main.go:421-422, internal/api/api.go:317-319 -->

```text
sbctl schedule rm <id>
```

This deletes a schedule with `DELETE /api/v1/schedules/{id}`. sbctl can't turn a schedule off
without deleting it. The API's `PUT /api/v1/schedules/{id}` takes `enabled`.

## Connected tools

<!-- source: cmd/sbctl/mcp.go, cmd/sbctl/main.go (approve --always) -->

[Connected tools](../concepts/connected-tools.md) are remote MCP servers (Jira, Linear,
GitHub…) that agents use through the control plane. Add and sign in to a server once, for
every project (switched on everywhere, or only in the projects that switch it on) or as one
project's own. See
[Connect Jira, Linear, GitHub and other tools](../how-to/connect-tools.md).

### sbctl mcp list, catalog

```text
sbctl mcp list
sbctl mcp catalog
```

`list` prints one line per server: its id, slug (the name agents use), host, where it's used
(`global, on`, `global, off` or `project pj_…`), status (`new`, `connected`, `needs_auth`,
`error`), tool count, how many projects use it, and the status detail. `catalog` prints the built-in presets (`atlassian`, `linear`, `github`) with their
address and notes.

### sbctl mcp add

```text
sbctl mcp add <name> <url> [--preset ID] [--scope global|project:<id>] [--on] --oauth [--client-id ID [--client-secret S]]
sbctl mcp add <name> <url> [--preset ID] [--scope …] [--on] --key KEY [--header H] [--scheme bearer|basic|raw]
sbctl mcp add <name> <url> [--preset ID] [--scope …] [--on] --none
```

Adds a server with `POST /api/v1/mcp/servers` and prints its id, slug and status.
`--scope project:<id>` makes it that project's own (only its agents get it; it's deleted with
the project); the default, `global`, is for every project. `--on` switches a global one on for
every project at once; without it, no project gets it until one switches it on
(`sbctl project mcp on`). Choose one way to sign in:

- `--oauth`: in the browser, afterwards with `sbctl mcp connect`. `--client-id` (and
  `--client-secret`) give a client you registered with the service, for one without automatic
  registration such as GitHub; register the callback `http://127.0.0.1:33418/callback` there.
- `--key KEY`: a key or token, sent in `--header` (default `Authorization`) as a Bearer
  token (default), `basic` (write the key as `user:token`) or `raw`. It's tested at once: a
  refused key isn't saved.
- `--none`: the server needs no sign-in.

```sh
sbctl mcp add Linear https://mcp.linear.app/mcp --preset linear --key "$LINEAR_API_KEY"
sbctl mcp add Jira https://mcp.atlassian.com/v1/mcp/authv2 --preset atlassian --oauth --scope project:pj_…
```

### sbctl mcp on, off

```text
sbctl mcp on <id>
sbctl mcp off <id>
```

Switches a global server on or off for every project (`PATCH /api/v1/mcp/servers/{id}`
`{global_on}`). A project that switched it on or off for itself keeps its choice. A project's
own server has no such switch: use `sbctl project mcp on|off`.

A key given on the command line can end up in your shell history: read it from a variable
or a file, as above.

### sbctl mcp connect

```text
sbctl mcp connect <id> [--port 33418]
```

Signs in to a server in the browser, from any computer. It prints the scopes the service
will ask for and an address: open it in a browser and sign in. The browser then goes to
`http://127.0.0.1:33418/callback?…`, which may not load (nothing listens there, and that's
fine). Copy the whole address from the browser's address bar and paste it at the prompt.
`sbctl` sends it with `POST /api/v1/mcp/auth/complete` and prints the server's status and
tool count. Ending the input (Ctrl+D) without an address cancels the sign-in. The sign-in is good for 10 minutes.

`--port` changes the port in the callback address; a server with a client id you registered
needs the default, 33418.

### sbctl mcp disconnect, rm, tools

`disconnect <id>` signs out (the service is asked to revoke the sign-in) and keeps the
server. `rm <id>` removes it, with every project's switch and tool choices for it (the call
log stays). `tools <id>` reads its tool list again and prints what was added, removed
and changed.

### sbctl project mcp

```text
sbctl project mcp list <project>
sbctl project mcp on <project> <server-id>
sbctl project mcp off <project> <server-id>
sbctl project mcp attach <project> <server-id> [--off]
sbctl project mcp detach <project> <server-id>
sbctl project mcp policy <project> <server-id> <tool>=allow|ask|off...
sbctl project mcp calls <project> [--limit N]
```

- `list` first says how many tool names the servers put in its agents' instructions, then
  prints each server the project sees (every global one and its own): on or off, why
  (`this project's own`, `global, on everywhere`, `global, off everywhere`, or `global, on
  here` / `off here` when the project chose), status, and how many tools are allowed, ask or
  off; under it each tool: its policy, name, title and the marks `new`, `changed`,
  `destructive` and `too_large`. A project with no network says so first.
- `on` and `off` switch a server on or off for the project. The first time the project gets
  it, its tools get the default policies (for a catalog server, read-only tools Allow and the
  rest Ask; for others, every tool Ask). `attach` is the same as `on` (`--off`: `off`).
- `detach` forgets the project's switch and tool choices for a global server: it follows the
  server's switch for every project again. A project's own server is removed with
  `sbctl mcp rm` instead.
- `policy` sets tools' policies (the server's switch stays as it is):
  `sbctl project mcp policy pj_… ms_… getJiraIssue=allow createJiraIssue=ask`.
- `calls` prints the call log, newest first (50 by default): time, chat, server, tool, how it
  was let through, outcome and duration.

## Machines

Machines are the computers that run chats. The server's own computer is one, and you can add
more Linux machines with Docker.

### sbctl machine add

<!-- source: cmd/sbctl/main.go:1006-1027, internal/api/machines.go:29-50 -->

```text
sbctl machine add <name> [--label L]... [--capacity N]
```

This registers a machine with `POST /api/v1/machines`. `--label` gives it labels projects can ask
for (repeatable). `--capacity` is how many chats it runs at once; the default is 4.

It prints an install command to run on the new machine, and a one-time token. **The token is
shown only this once**, and the server keeps only its hash. If the install command has
`127.0.0.1` or `localhost` in it, sbctl warns you, because another machine can't reach that
address. Put `tailscale serve` in front of the server and restart it with `PUBLIC_URL` set to
your tailnet name.

```sh
sbctl machine add gpu-box --label gpu --capacity 8
```

<!-- source: internal/core/machines.go:380-385 -->

### sbctl machine list

<!-- source: cmd/sbctl/main.go:1028-1046, internal/api/machines.go:21-28 -->

```text
sbctl machine list
```

This calls `GET /api/v1/machines`. It prints one line per machine: the id, name, `online` or
`offline`, its state (`active` or `draining`), running chats out of its capacity, and its labels.

### sbctl machine drain and sbctl machine resume

<!-- source: cmd/sbctl/main.go:1047-1052, internal/api/machines.go:51-85 -->

```text
sbctl machine drain <id>
sbctl machine resume <id>
```

These set a machine's state with `PATCH /api/v1/machines/{id}`. `drain` sets it to `draining`, so
it takes no new chats. `resume` sets it back to `active`, which also cancels a pending removal.

### sbctl machine rm

<!-- source: cmd/sbctl/main.go:1120-1148, internal/api/machines.go:99-108, internal/core/machines.go:418-425 -->

```text
sbctl machine rm <id> [--now]
```

This removes a machine with `DELETE /api/v1/machines/{id}`. Without `--now`, the machine drains
first: it takes no new chats and leaves once its running ones finish. Its chats carry on
elsewhere with their next message, from their branches. With `--now` (`?force=1`), its chats
stop at once and its token stops working right away. `--now` can go before or after the id.

```sh
sbctl machine rm "$MACHINE"
sbctl machine rm "$MACHINE" --now
```

## Usage

sbctl has no usage command. Token usage and cost are in the desktop app and at
`GET /api/v1/usage?days=N` (30 days by default, up to 366).

<!-- source: internal/api/api.go:345-356 -->

## Server

sbctl has no server commands. The server's health, version, updates and restart are in the
desktop app and at these endpoints:

- `GET /api/v1/health`
- `GET /api/v1/whoami`
- `POST /api/v1/server/update`
- `POST /api/v1/server/restart`

```sh
curl -s "${SB_ADDR:-http://127.0.0.1:7777}/api/v1/health"
```

<!-- source: internal/api/api.go:51-61, internal/api/update.go:163-185 -->

## What the live views show

<!-- source: cmd/sbctl/main.go:669-786, cmd/sbctl/main.go:796-806 -->

`log`, `watch`, `--wait` and `project build` print each event as one line, starting with the chat
id. `warning` and `build` lines start with `project` instead, and build output lines have no
prefix. Events not listed here aren't printed.

| Event | Printed as |
| --- | --- |
| `user_message` | `you:` and your text, plus `(skill NAME)` when the message ran a skill |
| `skill_saved` | `✎ skill NAME created by ...` (or `updated`) |
| `assistant_text` | The finished reply. Only `log` prints it. |
| `assistant_delta` | The reply as it's written, in bold. Only the live views print it. |
| `reasoning` | `…` and the first 140 characters, dimmed |
| `tool_call` | `✓` or `✗` and the tool's title (`log` adds a line of output) |
| `todo_update` | `todos:` with ☐ to do, ▶ in progress, ☑ done |
| `agent_message` | `⇄ from → to [kind]:` and the text |
| `subagent_started`, `subagent_finished` | `+ spawned ID (role) on model`, `✓ agent ID (role) reported` (no role shown when it's the default, `agent`) |
| `status` | `status →` and the new status |
| `memory_write` | `✎ memory` with the path and reason |
| `artifact`, `artifacts_deleted` | `▤ artifact ...`, `▤ deleted N artifact(s) ...` |
| `media` | `▣ attached` with name, type and size; an agent's file in the main chat adds `by <agent id> (<role>)` |
| `approval` | `? wants to push REPO — sbctl approve ID (or deny)` (or `open a PR for`, or `run:` a command). For a skill: `? wants to save the skill /NAME (description) — read it, then sbctl approve ID (or deny)`, then the skill's text, each line after `│`. For a bootstrap script: `? wants to set|change|remove the bootstrap script (REASON) — read it, then sbctl approve ID (or deny)`, the names of the build secrets it can read, then the diff, each line after `│`. `approval_resolved` for it shows how the build went: `… building the image`, then `saved`, or why it wasn't saved. Invisible and control characters are removed first, so what you read is what's there. For a connected tool's call: `? wants to call SERVER TOOL with ARGS — sbctl approve ID [--always] (or deny)`, the arguments as one line of JSON, at most 300 characters. |
| `approval_resolved` | `✓ approved` or `✗ declined`; a connected tool's call adds how it ended (`· done`, `· failed`, `· stale`) |
| `mcp_call` | `⌁ SERVER · TOOL · N ms`, plus the outcome when it isn't `ok`, and "ran without asking: this automation may" when an automation's switch let it run |
| `pushed`, `pull_request` | `⇡ pushed BRANCH to REPO URL`, `⇡ pull request #N: URL` (or `merge request` on GitLab) |
| `question` | `? asks you (ID):` and the question |
| `warning`, `error` | `warning:` or `error:` and the message |
| `egress_blocked` | `network blocked:` with the host and reason |
| `build`, `build_log` | `image build:` with status, and the build's output lines |
| `run_finished` | `turn finished (stop reason)` |
| `start_hook` | `start hook ok=true` or `ok=false` |
| `handoff` | `⇆ model A → B` (a switch to another model) |

## Command index

<!-- source: cmd/sbctl/main.go:107-376, cmd/sbctl/main.go:378-643, cmd/sbctl/main.go:1001-1078 -->

Every command the program dispatches, with the REST call it makes:

| Command | REST call |
| --- | --- |
| `help`, `-h`, `--help` | none |
| `provider add` | `POST /api/v1/providers` |
| `provider list` | `GET /api/v1/providers` |
| `provider rm` | `DELETE /api/v1/providers/{id}` |
| `models` | `GET /api/v1/models`, or `POST /api/v1/models/test` with `--test` |
| `project create` | `POST /api/v1/projects` |
| `project list` | `GET /api/v1/projects` |
| `project show` | `GET /api/v1/projects/{id}` |
| `project set` | `PATCH /api/v1/projects/{id}` |
| `project secret` | `PUT /api/v1/projects/{id}/secrets/{name}` |
| `project build` | `GET /api/v1/projects/{id}/last_event`, `POST /api/v1/projects/{id}/build`, then `GET /api/v1/stream` (and `GET /api/v1/projects/{id}` while it's quiet) |
| `project rm` | `DELETE /api/v1/projects/{id}` |
| `chat new` | `GET /api/v1/projects/{id}/last_event`, `POST /api/v1/projects/{id}/threads` (with `--wait`: `GET /api/v1/stream`, `GET /api/v1/projects/{id}/threads`) |
| `send` | `GET /api/v1/threads/{id}`, `GET /api/v1/projects/{id}/last_event`, `POST /api/v1/threads/{id}/messages` (with `--wait`: `GET /api/v1/stream`, `GET /api/v1/projects/{id}/threads`) |
| `chats` | `GET /api/v1/projects/{id}/threads` |
| `log` | `GET /api/v1/threads/{id}/events` |
| `watch` | `GET /api/v1/projects/{id}/last_event`, `GET /api/v1/stream` |
| `stop` | `POST /api/v1/threads/{id}/stop` |
| `model` | `PATCH /api/v1/threads/{id}` |
| `rm` | `DELETE /api/v1/threads/{id}` |
| `inbox` | `GET /api/v1/inbox` |
| `answer`, `approve`, `deny` | `POST /api/v1/inbox/{id}/answer` |
| `memory` | `GET /api/v1/projects/{id}/memory`, `GET /api/v1/projects/{id}/memory/{path}` |
| `skills` | `GET /api/v1/projects/{id}/skills`, or `GET /api/v1/projects/{id}/skills/{name}` with a name |
| `skill save` | `PUT /api/v1/projects/{id}/skills/{name}` |
| `skill rm` | `DELETE /api/v1/projects/{id}/skills/{name}` |
| `artifacts` | `GET /api/v1/projects/{id}/artifacts` |
| `artifact` | `GET /api/v1/artifacts/{id}` |
| `artifact rm` | `DELETE /api/v1/artifacts/{id}` |
| `automation list` | `GET /api/v1/automations[?project=]` |
| `automation add` | `POST /api/v1/automations` |
| `automation set`, `pause`, `resume` | `PATCH /api/v1/automations/{id}` |
| `automation run` | `POST /api/v1/automations/{id}/run` |
| `automation runs` | `GET /api/v1/automations/{id}/runs` |
| `automation rm` | `DELETE /api/v1/automations/{id}` |
| `automation preview` | `POST /api/v1/automations/preview` |
| `schedule add` | `POST /api/v1/projects/{id}/schedules` |
| `schedule list` | `GET /api/v1/projects/{id}/schedules` |
| `schedule run` | `POST /api/v1/schedules/{id}/run` |
| `schedule rm` | `DELETE /api/v1/schedules/{id}` |
| `mcp list` | `GET /api/v1/mcp/servers` |
| `mcp catalog` | `GET /api/v1/mcp/catalog` |
| `mcp add` | `POST /api/v1/mcp/servers` |
| `mcp connect` | `POST /api/v1/mcp/servers/{id}/auth`, then `POST /api/v1/mcp/auth/complete` (or `DELETE /api/v1/mcp/auth/{state}` when cancelled) |
| `mcp disconnect` | `POST /api/v1/mcp/servers/{id}/disconnect` |
| `mcp rm` | `DELETE /api/v1/mcp/servers/{id}` |
| `mcp tools` | `POST /api/v1/mcp/servers/{id}/refresh-tools` |
| `project mcp list` | `GET /api/v1/projects/{id}/mcp` |
| `project mcp attach`, `project mcp policy` | `PUT /api/v1/projects/{id}/mcp/{server}` |
| `project mcp detach` | `DELETE /api/v1/projects/{id}/mcp/{server}` |
| `project mcp calls` | `GET /api/v1/projects/{id}/mcp/calls` |
| `machine add` | `POST /api/v1/machines` |
| `machine list` | `GET /api/v1/machines` |
| `machine drain`, `machine resume` | `PATCH /api/v1/machines/{id}` |
| `machine rm` | `DELETE /api/v1/machines/{id}` |

## `sbctl advisor`

```sh
sbctl advisor                 # the server's default advisor
sbctl advisor set <model-id>  # choose it
sbctl advisor off             # none (projects can still choose their own)
```

A project chooses its own with `sbctl project set <id> --advisor <model-id>|off|default`. See [The advisor](../concepts/advisor.md).

<!-- source: cmd/sbctl/main.go (advisorCmd, projectBody) -->
