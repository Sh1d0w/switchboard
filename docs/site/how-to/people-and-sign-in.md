---
title: People, roles, budgets and single sign-on
description: Claim a server, invite people, give them project roles, set spend limits and model rules, and connect an identity provider.
sidebar_position: 2
tags: [how-to, accounts, security, operations]
---

# People, roles, budgets and single sign-on

Every request to a Switchboard server comes from a signed-in person. This page covers
running a server for a team: who can do what, how much they can spend, and signing in
through your company's identity provider.

<!-- source: internal/api/accounts.go; internal/api/signin.go; internal/api/roles.go; internal/api/budgets.go; internal/api/sso.go; cmd/switchboardd/admin.go -->

## Claim the server

A new server answers nothing until someone claims it. It prints a **setup code** in its log and
writes it to `setup-code` in its data directory (only its own user can read the file). The code
works once, for an hour.

In the app, choose **Claim this server**, then enter the code, a name and a password of 12
characters or more. With sbctl, run `sbctl claim --code-file ~/.local/share/switchboard/setup-code`.
You're now the admin. Set up an authenticator app (TOTP) when asked: an admin has no admin
powers until they do.

A server upgraded from before accounts is claimed the same way. Until then it answers nothing;
its projects, chats and settings are all there once it's claimed. Plan the upgrade with whoever
will be its admin: the setup code is in the log of the first start.

## Invite people

**Settings → People → Invite** gives a one-time code (7 days). The person enters it under **Have
an invitation?** and picks their name and password. Make them an admin only if they should run
the server. Everyone else sees nothing until a maintainer adds them to a project.

To offboard someone, disable them: their sessions and tokens end at once, and their event stream
closes. **Footprint** shows their projects and the automations that run for them. **Transfer**
hands those automations to someone else; until then, they stop starting.

## Project roles

| Role | Can |
|---|---|
| Viewer | Read the project's chats, artifacts, automations and budget |
| Member | Also work in its chats: messages, attachments, review comments, answering questions |
| Maintainer | Also change the project, its members, secrets and automations; answer approvals (pushes, pull requests, skills, tools); grant a push or PR on a message; export its chats |
| Admin (server) | Everything, in every project, plus people, providers, machines, budgets and backups |

Add people under **Project settings → Members**. By default only admins create projects;
**Settings → People → Who can create projects** lets everyone. Whoever creates a project
maintains it.

An automation runs for its owner (whoever made, saved or approved it). If the owner is disabled,
removed or no longer a maintainer, it stops starting with a notice until a maintainer saves it.

## Budgets and models

**Settings → Budgets** sets monthly limits for the whole server, a project or a person.

- A **soft** limit (USD) warns the project once a month.
- A **hard** limit (USD, or tokens for free self-hosted models) refuses the next model call. The
  chat says so and nothing is lost.
- **Top up** adds to a hard limit for the rest of the month.

A turn counts against the project's budget and the budget of whoever started it: the sender of
the message, or an automation's owner. Requests already running finish, so a limit can be passed
by what was in flight. **Pause all agents** stops every turn and refuses every model call until
you resume.

**Project settings → Models** limits which models a project's chats use. It can cap their
reasoning effort, and keep a confidential project on self-hosted models only. **Settings →
Models → Restricted** marks models only maintainers may use. **Usage report** downloads a
month's spend per person, project and model as CSV.

## Single sign-on (OIDC)

Connect one identity provider: Entra ID, Okta, Google Workspace, Keycloak, Authentik, or any
OIDC provider.

1. At the IdP, register Switchboard as a **native (public) app** with PKCE, and add both
   redirect URIs: `http://127.0.0.1:33418/callback` (desktop and sbctl) and
   `app.switchboard:/oidc` (Android). Add a client secret only if your IdP insists. To map
   groups, have the IdP put a `groups` claim in the ID token.
2. In **Settings → Sign-in**, enter the issuer URL and client id. Optionally, map IdP groups to
   admin and to project roles. Memberships that come from groups are applied again at every
   sign-in. A membership a maintainer changes by hand becomes theirs and stays.
3. Run **Test sign-in**. It signs you in at the IdP, changes nothing, and shows what your groups
   would give you. Then turn single sign-on on (it needs a passing test).

The IdP never calls the server: it redirects to the person's own device, and the app hands the
code to the server over the mesh. With **Check daily**, the server asks the IdP about each
person once a day. Someone the IdP no longer accepts is disabled; an IdP that can't be reached
changes nothing.

Accounts link to the IdP by its subject id, never by email. **Link by verified email** lets a
first sign-in take over the local account whose name is that email, and only when the IdP marks
the email verified. A person can also link their own account from **My account** while signed in.

Keep at least one local admin with a password and TOTP. It still works when the IdP is down.

## The audit log

**Settings → Audit log** lists sign-ins, failures and every change people make, never the
values (passwords, keys, secrets). To collect it in a SIEM, start the server with
`-audit-syslog`: every entry also goes to the system log (facility `auth`, tag `switchboard`)
as one JSON object per line.

## Harden the server

The vault key in the data directory seals every credential in the database (provider keys,
secrets, Git connections, second factors). Keep it off the disk:

- **TPM2, with systemd.** Seal it to this computer:
  `systemd-creds encrypt --with-key=tpm2 --name=vault.key data/vault.key /etc/switchboard/vault.key.cred`.
  Add `LoadCredentialEncrypted=vault.key:/etc/switchboard/vault.key.cred` to the unit, then
  delete `data/vault.key`. A copy of the disk alone no longer opens the credentials.
- **A KMS or secrets agent.** Use `-vault-key-command 'your-cli get switchboard-vault-key'`. Any
  command that prints the 32 bytes (raw, hex or base64) works.

Backups still carry the key, encrypted with the backup key, so a restore opens everything.
Keep the backup key apart from the backups. A restore puts the backup's key in
`data/vault.key`. If the key from your credential or command doesn't open the restored data,
the server runs on that file and its log tells you to move the key into the credential or
command. If both keys are the same, the log asks you to delete the copy.

The rest:

- **TLS on the mesh.** On a mesh without its own certificates, start with `-tls-cert` and
  `-tls-key` (e.g. from your internal CA). `tailscale serve` doesn't need them.
- **Managed updates.** `-enterprise` turns off updating the server from the apps; update it with
  your package or image.
- **A leaked machine token.** **Settings → Machines → New token** replaces it; run the install
  command it shows on that machine.

**Settings → Security** shows where the vault key is and whether the data is on an encrypted
volume (LUKS). It also shows TLS, single sign-on, and any admin without a second factor.
`GET /api/v1/metrics` serves Prometheus metrics to an admin's token.

## Locked out

From the server's own shell, as its user (the server must be running):

```bash
switchboardd admin users
switchboardd admin reset-password NAME   # a one-time code for "Use a reset code"
switchboardd admin reset-totp NAME
switchboardd admin make-admin NAME
```

These talk to the server over a socket only its user can open. Every use is in the audit log.
