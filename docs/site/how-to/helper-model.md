---
title: Choose a model for a helper
description: Run a helper on a different model from its parent, by model id today and by name soon.
sidebar_position: 7
tags: [how-to, models, agents]
status: draft
---

# Choose a model for a helper

> **Coming soon.** Choosing a helper's model **by name** ("use Fable 5.2 for the review") is
> being built on a separate branch. The first section describes what works **today**
> (verified); the rest is the design.

## Today: by model id

<!-- source: internal/core/tools.go:37-38,493-520 (spawn_agent, spawn) -->

`switchboard_spawn_agent` takes an optional `model`: a model **id** as Switchboard lists it
(`<provider id>/<model>`, see `sbctl models`).

- Without `model`, the helper **inherits its parent's model**.
- With an id Switchboard doesn't know, the call fails with `unknown model "…"`, and the agent
  can try again.

So you can ask the coordinator, for example: *"Have a reviewer helper check it, on
`claude/claude-sonnet`."* Use `sbctl models` to see the exact ids.

You can also switch any chat, including a helper, to another model yourself: open it and
press **Ctrl+K**.

## Coming: by name

<!-- source: design brief (not yet in code); verify against the merged branch -->

You'll be able to name a model the way you'd say it: *"use Fable 5.2 for the tests"*.

- **Fuzzy matching.** `spawn_agent` resolves names like `Fable 5.2`, `fable-5.2` or
  `fable 5.2 latest` to the model id they mean, ignoring case, spaces and punctuation.
- **Ambiguity is refused, with a list.** If a name fits more than one model (say, the same
  model from two providers), the call fails and returns the candidates, so the agent can pick
  one or ask you. It never guesses.
- **Inheritance by default.** Without a model, a helper still runs on its parent's model.

Combined with [OpenRouter](openrouter.md), this lets a coordinator on one model hand a review
to another vendor's model.

```mermaid
flowchart TD
  s[spawn_agent with model] --> none{model given?}
  none -- no --> inh[Inherit the parent's model]
  none -- yes --> exact{Exact id?}
  exact -- yes --> use[Use it]
  exact -- no --> fuzzy[Fuzzy match on names]
  fuzzy --> n{How many matches?}
  n -- one --> use
  n -- several --> refuse[Refuse, listing the candidates]
  n -- none --> unknown[Refuse: unknown model]
```

## Related

- [Add providers and models](providers-and-models.md)
- [Agent tools reference](../reference/agent-tools.md)
