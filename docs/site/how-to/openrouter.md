---
title: Connect OpenRouter
description: Use hundreds of models through one OpenRouter account, signing in through the browser or with a pasted key.
sidebar_position: 2
tags: [how-to, models, providers]
status: draft
---

# Connect OpenRouter

> **Coming soon.** OpenRouter support is in review on a separate branch and isn't in a
> release yet. This page describes the design; check the steps when it merges.

<!-- source: design brief (not yet in code); verify against the merged branch and add file:line sources -->

[OpenRouter](https://openrouter.ai) gives you many vendors' models through one account and
one key. In Switchboard it's a provider kind of its own, next to Self-hosted, Anthropic,
OpenAI and Google.

## Connect

In **Settings → Models → Add a provider**, pick **OpenRouter**, then either:

- **Sign in with OpenRouter.** Your browser opens OpenRouter's sign-in page. After you
  approve, OpenRouter hands Switchboard a key through an OAuth **PKCE** exchange: the server
  makes a one-time secret, and only the server that started the sign-in can trade the code
  for a key. You never copy a key by hand.
- **Paste a key** you created on OpenRouter's key page.

Either way the key is stored encrypted on the control plane like every other provider key,
and the gateway adds it to requests: it never enters a container.

## Pick models

OpenRouter lists hundreds of models, so Switchboard shows its **catalog** with a **search
box**, and you **enable** the models you want. Only enabled models appear in the model
picker (Ctrl+K) and can be used by chats and helpers.

## Cost

OpenRouter reports what each request cost (`usage.cost` in its response). Switchboard records
that figure, so **Settings → Usage** shows real costs for OpenRouter models without you
entering prices by hand.

Test a model before you rely on it, as with any provider: agents need tool calling.

## Related

- [Add providers and models](providers-and-models.md)
- [Choose a model for a helper](helper-model.md)
