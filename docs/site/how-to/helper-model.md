---
title: Choose a model for a helper
description: Run a helper on a different model from its parent, by model id today and by name soon.
sidebar_position: 7
tags: [how-to, models, agents]
status: draft
---

# Choose a model for a helper

> **Coming soon.** Choosing a helper's model **by name** ("use Fable 5.2 for the review") is
> in review on a separate branch. The first section describes what works **today**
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

<!-- source: design summary of the branch in review (not yet in master); verify against the merged code and add file:line sources -->

> **In review.** This part is written from the branch's design; check it when it merges.

You'll be able to name a model the way you'd say it: *"use Fable 5.2 for the tests"*.
`spawn_agent(model=…)` then takes either a model id or a name, and resolves it in this order:

1. an **exact id** (`claude/claude-fable-5-2`);
2. an **exact name** (as the provider lists it);
3. the **name's words**: every word you gave appears in the model's name;
4. **all words with the fewest leftovers**: of the models containing every word, the one with
   the fewest extra words wins.

Rules that keep it predictable:

- **Versions are whole words.** "Fable 5.2" never matches "Fable 5.25".
- **Ties go to the spawning chat's provider**: the same model offered by two providers
  resolves to the one the parent already uses.
- **Ambiguity or no match is refused, with the candidates**, so the agent can choose one or
  ask you. It never guesses.
- **Inheritance by default.** Without `model`, a helper runs on its parent's model.
- The helper's card shows the model it runs on.

Clients can resolve a name the same way with `GET /api/v1/models/resolve?q=Fable%205.2`.

```mermaid
flowchart TD
  s[spawn_agent with model] --> none{model given?}
  none -- no --> inh[Inherit the parent's model]
  none -- yes --> id{Exact id?}
  id -- yes --> use[Use it]
  id -- no --> nm{Exact name?}
  nm -- yes --> use
  nm -- no --> words[Models whose names contain every word<br/>versions as whole words]
  words --> n{How many?}
  n -- one --> use
  n -- several --> few[Fewest leftover words;<br/>tie: the parent's provider]
  few -- one winner --> use
  few -- still tied --> refuse[Refuse, listing the candidates]
  n -- none --> unknown[Refuse: no match, with the closest candidates]
```

## Related

- [Add providers and models](providers-and-models.md)
- [Agent tools reference](../reference/agent-tools.md)
