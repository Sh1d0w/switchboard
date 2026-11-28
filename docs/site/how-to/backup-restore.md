---
title: Back up and restore
description: Protect the control plane's state with encrypted backups to S3-compatible storage, and restore it after a disaster. Includes the manual method that works today.
sidebar_position: 11
tags: [how-to, operations, data-safety, backup]
status: draft
---

# Back up and restore

> **Coming soon.** Encrypted, scheduled backups to S3-compatible storage are being built on a
> separate branch. Until they merge, use the [manual backup](#today-a-manual-backup) below,
> which works now.

## What's at stake

Your **code** is safe on GitHub or GitLab once it's pushed. What lives only on the control
plane is everything else: projects and their settings, chats and transcripts, project memory
and skills, artifacts, attachments, provider keys and secrets, Git connections, the project
bases (`sb/main`) and unpushed branches in the mirrors, schedules and machine enrolments. If
that box's disk dies without a backup, all of it goes.

<!-- source: internal/core/engine.go:23-26 (DataDir: durable state); docs/plan.html "No backups now" -->

## Today: a manual backup

Everything durable is in the control plane's data directory, by default
`~/.local/share/switchboard` (or `$XDG_DATA_HOME/switchboard`, or the `-data` flag). See the
[data directory reference](../reference/data-directory.md) for every path.

**Back up `switchboard.db` and `vault.key` together.** Provider keys, project secrets and Git
connection secrets are encrypted in the database with the key in `vault.key`. Without the key,
a restored database can't decrypt them; without the database, the key is useless. Keep the
backup somewhere as private as the server itself: together, they reveal every secret.

<!-- source: cmd/switchboardd/main.go:38-41,86-98; internal/store/vault.go -->

1. Stop the server so the SQLite database is consistent (chat containers keep running):

   ```sh
   systemctl --user stop switchboardd      # or: make stop
   ```

2. Copy the data directory, minus caches you don't need:

   ```sh
   tar -C ~/.local/share -czf switchboard-$(date +%F).tar.gz \
     --exclude='switchboard/threads/*/work' --exclude='switchboard/threads/*/home' \
     --exclude='switchboard/tmp' --exclude='switchboard/build' \
     switchboard
   ```

   Excluding `threads/*/work` and `threads/*/home` skips chats' workspaces and caches:
   committed work is in the mirrors (`projects/<id>/repos`), but **uncommitted work in
   running chats isn't backed up** this way.

3. Start it again: `systemctl --user start switchboardd` (or `make start`).

4. Encrypt the archive before it leaves the machine, for example with `age` or `gpg`.

To restore, install Switchboard on the new box, stop it, unpack the archive into
`~/.local/share/`, and start it. Machines reconnect on their own if the server keeps its
address; otherwise re-add them.

<!-- source: Makefile stop/start; cmd/switchboardd/main.go:141-147 -->

## Coming: encrypted backups to S3

<!-- source: design brief (not yet in code); verify against the merged branch and add file:line sources -->

### What's in a backup

One archive holds everything needed to bring a control plane back:

- the **database** (projects, chats, events, artifacts, settings, encrypted secrets);
- **project memory** and skills;
- the **mirrors** (including `sb/main` and every published branch);
- **blobs** (attachments and images);
- **machine identities**, so pool machines reconnect to the restored server.

The archive is encrypted with **AES-256-GCM** before it leaves the server, so the storage
provider sees only ciphertext. You keep the passphrase; without it, a backup can't be read,
by anyone.

### Turn it on

Backups are **off by default**. You opt in:

1. **Settings → Backups**: enter an S3-compatible bucket (AWS S3, Backblaze B2, Cloudflare R2,
   MinIO, Wasabi…): endpoint, bucket, access key and secret.
2. Choose a **schedule** (for example daily) and a **retention** (how many backups to keep;
   older ones are deleted from the bucket).
3. Set and confirm the encryption passphrase. Store it somewhere safe, away from the server.
4. **Back up now** to make the first one, then **Verify**: Switchboard downloads it, decrypts
   it and checks it's complete.

<!-- screenshot needed: Settings → Backups with a bucket configured, schedule, retention and the last backup's status -->

### Restore

- **From the command line** on the new server: point the restore at the bucket, give the
  passphrase, choose a backup (the newest by default), and start the server.
- **From the app's first-run screen**: on a fresh install, choose to restore from a backup
  instead of starting empty, then enter the bucket details and passphrase.

<!-- screenshot needed: first-run screen with the "Restore from a backup" option -->

```mermaid
flowchart LR
  subgraph cp[Control plane]
    db[(Database + vault)]
    mem[Memory and skills]
    mir[Mirrors]
    blobs[Blobs]
    ids[Machine identities]
  end
  cp -->|on schedule or Back up now| arc[Archive]
  arc -->|AES-256-GCM with your passphrase| enc[Encrypted archive]
  enc -->|upload| s3[(S3-compatible bucket)]
  s3 -->|retention: drop old ones| s3
  s3 -->|Verify: download, decrypt, check| ok[OK]
  s3 -->|Restore: CLI or first-run screen| new[New control plane]
  new -->|machines reconnect| pool[Machines]
```

## Related

- [Data directory reference](../reference/data-directory.md)
- [Security model: keys and secrets](../concepts/security-model.md#keys-and-secrets)
