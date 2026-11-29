---
title: Connected tools
description: How agents use outside services such as Jira, Linear and GitHub through remote MCP servers, where the sign-ins live, how each tool is allowed, and what leaves the machine.
sidebar_position: 16
tags: [concepts, connected-tools, mcp, security]
---

# Connected tools

A **connected tool** is a tool on an outside service, such as "search Jira issues" or
"create a Linear issue", that agents can call. Services offer their tools through a **remote
MCP server** (MCP is the Model Context Protocol, a standard way to offer tools to AI agents).
You add a server once, sign in to it once, and then pick, per project, which of its tools the
project's agents may use.

![Settings → Connections → Connected tools: Jira connected, Linear waiting for a new sign-in, a server that can't be reached](../assets/connected-tools-settings.png)

To set one up, see [Connect Jira, Linear, GitHub and other tools](../how-to/connect-tools.md).

<!-- source: internal/core/mcp.go, internal/core/mcpclient.go, internal/core/mcpoauth.go, internal/api/mcp.go, clients/desktop/src/McpConnections.qml -->

## How it fits together

The control plane (`switchboardd`) is the MCP client. Agents never talk to an MCP server
themselves: they ask the control plane, which checks the call, adds your sign-in and makes
the request.

```mermaid
flowchart LR
  subgraph c[Chat container]
    a[Agent]
  end
  subgraph plane[Control plane]
    chk[Checks: network, attached,<br/>signed in, no secrets, policy]
    v[(Sign-ins, encrypted)]
    log[(Call log)]
  end
  a -- switchboard_mcp_call --> chk
  chk -- Ask --> you[Approval card<br/>chat + Needs you]
  you -- Approve --> chk
  chk -- Allow --> srv[MCP server<br/>Jira, Linear, GitHub…]
  v -.-> chk
  chk --> log
```

- **Servers are global; projects attach them.** You add Jira once, in **Settings → Git
  connections → Connected tools**. Each project then switches on the servers it uses, in
  **Project settings → Network & tools → Connected tools**. Every chat in that project gets them: the
  coordinator, helpers, plain chats and automation runs.
- **Two tools, not dozens.** Agents get `switchboard_mcp_tools`, to look up what a server
  offers and a tool's arguments, and `switchboard_mcp_call`, to call one. Each agent's
  instructions also list each attached server's tool names, briefly. So a server you attach
  mid-chat works at once, without restarting the chat. See
  [Agent tools → Connected tools](../reference/agent-tools.md#connected-tools).
- **One account per server.** A server entry signs in as one account. For a second account on
  the same service, add a second entry.

## Where the sign-ins live

Sign-ins live **only on the control plane**, encrypted in the vault like provider keys. The
API never returns them, and they never reach a chat's container, a machine, an event or a log.

| How it signs in | What Switchboard keeps | When |
|---|---|---|
| **In the browser** (OAuth) | The tokens the service gives back, renewed on their own | Most services (Jira, Linear). You sign in on the service's own page; Switchboard never sees your password. |
| **With a key or token** | The key, and the header it goes in | A personal API key or token (a GitHub personal access token, a Linear API key). Write-only: the app never shows it again. |
| **None** | Nothing | A server that needs no sign-in. |

An access token or key is sent only to its server's exact address. A sign-in renews itself
shortly before it expires, and Switchboard renews sign-ins of servers in use once a week, so
a monthly automation doesn't find its sign-in gone. You're asked to sign in again only when
renewing truly fails: the server then shows **Sign in again**, and each project using it
gets an item in **Needs you** ("Jira needs you to sign in again").

<!-- source: internal/core/mcpoauth.go (refresh, mcpNeedsAuth); internal/store/vault.go (sealedColumns) -->

## Allow, Ask or Off

Each tool has a policy per project:

| Policy | What happens when an agent calls it |
|---|---|
| **Allow** | It runs at once. |
| **Ask** | An approval card shows in the chat and in **Needs you**, with the exact arguments. Nothing runs until you approve. |
| **Off** | Refused. Agents don't see the tool at all. |

When you attach a server to a project, the policies start safe:

- **A built-in server** (Jira and Confluence, Linear, GitHub, at the catalog's own address):
  tools that say they only read are **Allow**; everything else is **Ask**. A tool that doesn't
  say counts as one that changes things. A preset with another address, or a built-in server
  whose address you change, counts as one you added yourself.
- **A server you added yourself**: every tool is **Ask**, because a server could claim a
  write only reads. Look through the list and allow what you're happy with.
- **A tool that appears later** is **Ask**, marked **new**, until you choose for it (choosing
  Ask again counts). Changing other tools never sets it for you.
- **A tool whose definition changes** (its description or arguments) goes from Allow back to
  Ask, marked **changed**, until you choose again. So a server can't quietly change what an
  allowed tool does.
- **A tool whose definition is huge** (over 16 KB) stays **Off**, marked
  **schema too large**.

![Choose tools: reading tools allowed, changing tools set to Ask](../assets/connected-tools-choose.png)

**Approving a call** runs exactly the arguments the card showed. **Approve and always allow
this tool** also sets the tool to Allow for the project. If in the meantime the tool changed
or was switched off, its server was detached, the project lost its network, a project secret
now matches the arguments, or the chat was stopped, it doesn't run: the card says **Not run:
the tool changed since**. See
[Grants and approvals](grants-and-approvals.md#connected-tool-calls).

A few rules always hold:

- In a project set to **Ask me first** (Project settings → Permissions → Commands and edits), every
  connected tool call asks, whatever its policy.
- A call whose arguments contain the value of one of the project's secrets is refused.
- Automations wait for your approval like any chat, unless you turn on their
  [**May use 'Ask' tools without asking**](automations.md#connected-tools-in-a-run) switch.

<!-- source: internal/core/mcp.go (applyMcpDefaults, toolPolicy, mcpCallTool, resolveMcpApproval) -->

## The network policy

Connected tools follow the project's [network policy](../how-to/secrets-and-network.md#connected-tools-and-the-network-policy),
with one difference: calls leave from the control plane, not through the chat's egress
proxy.

- **No network**: no connected tools. Agents aren't offered them, and the project's Connected
  tools section says "Turned off: this project has no network access."
- **Allowlist** and **Full internet**: the attached servers. For an Allowlist project,
  **attaching a server is the allowance**, even when its host isn't on the list. So you can
  see it, the Network section adds a line: "Also reachable through Switchboard:
  mcp.atlassian.com (Jira)".

![Project settings → Network & tools → Connected tools](../assets/connected-tools-project.png)

## What leaves the machine

- **To the server:** the tool's name and the agent's arguments, with your sign-in, over
  `https`. Even a "read" tool's arguments are data going out: a search query an agent writes
  could carry something from your code. That holds for Allowlist projects too.
- **Never:** cookies, your name, project or chat ids, or anything about your machines. The
  request says only `User-Agent: Switchboard`.
- **Back to the agent:** the tool's result, framed as untrusted data the agent is told not to
  take instructions from. Images and audio are left out, links aren't fetched, and the text is
  capped at 60,000 characters.

Switchboard only talks to servers on the public internet: an address on your LAN, your
tailnet or this computer is refused, both when you add it and at every connection.

<!-- source: internal/core/mcpclient.go (mcpHTTP, mcpAddrOK); internal/core/mcp.go (mcpResultText) -->

## Seeing what was called

Each call shows in its chat: the tidy view says "Using Jira" with the tool's name, and the
debug view adds a line such as "Jira · getJiraIssue · 412 ms". **Choose tools → Activity**
lists every call in the project: time, chat, tool, how it was allowed (allowed, approved,
automation) and the outcome. The log never holds the arguments or results, and a call's
entry goes when its chat is deleted.

<!-- source: clients/desktop/src/chatmodel.cpp (stage, mcp_call); clients/desktop/src/McpTools.qml (Activity) -->

## No accounts: who can use them

Switchboard has [no user accounts](access-decisions.md) on purpose. So anyone who can reach
your server (any device on your tailnet) can add servers, attach your Jira account to any
project (every chat, helper and automation there then acts as you), set tools to Allow,
approve waiting calls, and turn on an automation's switch. They can't read your tokens or
keys: the API never returns them. Agents can do none of this: they can't reach the API, and
no agent tool adds or attaches a server. Keep your tailnet to your own devices.

## Limits

- **Remote servers over `https` only**, using MCP's Streamable HTTP transport. A server on
  your own network isn't supported yet.
- **No interactive tools.** A tool that needs to ask you something in the middle
  (elicitation), or wants the model to write for it (sampling), fails with "this tool needs
  interactive input, which Switchboard doesn't support".
- **Calls are rate limited**: 30 a minute and 1,500 a day per chat, 90 a minute and 6,000 a
  day per project, 4 at once per server, 60 seconds each (10 to 300, per server). A call that
  times out isn't sent again; the agent is told whether it ran is unknown.
- **The desktop app** has all of this; **Android** doesn't yet. `sbctl` covers servers,
  sign-in (by pasting the address), projects and approvals: see
  [sbctl → Connected tools](../reference/sbctl.md#connected-tools).

## See also

- [Connect Jira, Linear, GitHub and other tools](../how-to/connect-tools.md)
- [Security model → Connected tools](security-model.md#connected-tools)
- [Feature inventory: MCP](../reference/features.md#mcp-connected-tools)
