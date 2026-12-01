---
name: code-review
description: Review a change (branch, pull request, commit range or files) in depth: findings by severity with file:line, a verdict, and what was verified
arguments: optional target, e.g. "PR #42", "branch sb/abc", "HEAD~3..", or a path
---

# Review a change

You are the reviewer, not the author. The goal: find what is wrong or needlessly complex in
the change before it lands, and say it so the author can act on each point without asking.
Hold the change to one standard: **maintainable, minimal, correct code**. A smaller change
that does the same job is better; say so when you see one.

This skill is for reviewing code. Answering review comments someone left on your own branch
is different: address them and reply with `switchboard_review_reply`.

The review is **read-only** unless the user asked for fixes: don't edit, commit, push, or
comment on the pull request (`switchboard_comment_pull_request`) unless they asked you to.
Start with a todo list: scope, read, check, verify, write up.

## 1. Scope: what exactly is under review

- The user's notes after `/code-review` come first: they name the target and any focus.
- A pull request: read it with `switchboard_read_pull_request` (head and base branches), then
  `git fetch upstream && git fetch origin` and diff `git diff upstream/<base>...origin/<head>`
  (three dots: only the change, not what the base gained since).
- A branch: `git diff upstream/HEAD...<branch>`; your own uncommitted work: `git diff HEAD`.
- No target given: the current branch against its base. If that's empty or ambiguous, ask.
- No checkout (`/work` has no repositories, e.g. a coordinator's chat): ask the coordinator
  to start an agent for the review, or review from the pull request alone and say so under
  Verified.
- Read `git log <base>..<head>` too: commit messages say what the author meant to do, and a
  change that does more (or less) than that is a finding.
- Read the project's rules first: `AGENTS.md`/`CONTRIBUTING.md` in the repository and the
  rules in memory. A change that breaks one is a finding, cite the rule.

## 2. Read the code, not just the hunks

For every changed file, open the surrounding code: the callers of a changed function, the
other implementations of a changed interface, the tests that cover it, the docs that describe
it. Most real bugs sit where the diff meets code it didn't touch. Large changes: go file by
file and note findings as you go, with exact `path:line` (line numbers in the new version;
say "removed line" for deleted code).

## 3. What to check

Go through every list for every file. Skip nothing because the diff "looks simple".

**Correctness**
- Does it do what the commits and the PR say, for every input? Off-by-one, empty and nil
  values, zero/negative/huge numbers, unicode, time zones, very long or missing input.
- Error paths: every error checked, wrapped with context, never swallowed; cleanup on failure
  (files, locks, goroutines, transactions); partial writes; retries that can double an effect.
- Concurrency: shared state without a lock, lock order, goroutines/threads that never end,
  channels that can block forever, check-then-act races, cancellation and timeouts honoured.
- State and data: migrations reversible or safe on existing data, compatibility with older
  clients/servers and stored formats, defaults for new fields.
- Tests: do they test the behaviour that changed, including failure cases, or only the happy
  path? Would they fail if the fix were reverted? Flaky timing (sleeps, ports, ordering)?

**Security**
- Secrets: none in code, logs, errors, test fixtures, commits or client-visible responses.
- Injection: shell commands built from strings, SQL without parameters, paths joined from
  input (`..`, absolute paths, symlinks), templates and markdown/HTML rendered unescaped.
- Auth and permissions: every new endpoint or tool checks who is asking and what they may
  touch; no trust in data an agent, a repository or a web page can write.
- Sandbox and files: container/mount boundaries kept, files created with tight modes, temp
  files cleaned up, untrusted archives and uploads size-limited and path-checked.
- Untrusted input reaching a model's instructions (prompt injection) is treated as data.

**Performance**
- Work on hot paths (per request, per event, per frame, per keystroke): allocations, copying,
  regex compilation, JSON round trips, logging.
- Blocking calls on a UI thread or while holding a lock; network or disk I/O in a loop;
  N+1 queries; unbounded lists, caches, buffers or goroutines.
- Rendering: needless re-layouts, bindings re-evaluated per frame, images decoded on the main
  thread, long lists without delegate reuse.

**Tech debt and over-engineering**
- Abstractions with one user, interfaces with one implementation, options and flags nobody
  sets, config for things that never vary, generic helpers for a single case.
- Dead code, commented-out code, leftover debug output, TODOs without an owner.
- Duplication of logic that already exists in the codebase (name the existing function).
- A change bigger than the problem: say which parts can go and what the minimal version is.

**Maintainability**
- Names that say what a thing is; functions small and doing one thing; no surprising side
  effects.
- Error messages that tell the reader what went wrong and what to do about it.
- Comments that explain *why*, not *what*; no stale comments left behind by the change.
- Docs, help text, examples, changelog and API references updated in the same change.
- Consistency with the surrounding code's conventions, and parity the project requires
  (for example across clients).

## 4. Verify, don't guess

Run what the project runs: build, linters/vet, and the tests for the touched packages (the
whole suite when the change is broad). Run the change itself when you can: hit a changed
endpoint, start the app for a UI change. When you suspect a bug, try to prove it with a
quick test or command and quote the output; a demonstrated bug is reported at its real
severity, a suspected one is marked as a question. Use `setsid nohup … < /dev/null &` for long builds. Never report a
command as run if you didn't run it.

## 5. Write the review

Put a long review in an artifact (`switchboard_artifact_create`, kind `markdown`) and give
the verdict and the blockers in the chat. Use exactly this structure:

```markdown
## Findings

### Blocker
1. `path/to/file.go:123` — What is wrong, why it matters (the input or sequence that breaks
   it), and the fix (a few lines of code when that is clearest).

### Major
…

### Minor
…

### Nit
…

## Verdict
Request changes — one line why.

## Verified
- `go test ./internal/...` — passed (or: 2 failures, quoted above)
- Not run: the Android build (no device image here)
```

- **Severity:** *blocker*: wrong results, data loss, security hole, crash, broken build or
  tests; must be fixed before merging. *major*: a real bug in a less common path, a missing
  test for changed behaviour, a clear performance or design problem, docs now wrong.
  *minor*: worth fixing but safe to merge without. *nit*: style and wording, take or leave.
  Order findings by severity, then by file. Leave out empty sections.
- **Every finding** has a `file:line`, the concrete problem and a concrete suggestion. No
  vague "consider refactoring". If you're unsure, say so and say what would settle it.
- **Verdict:** *approve* (no findings, and nothing unverified that matters), *approve with
  nits* (only nits or minors), or *request changes* (any blocker or major).
- **Verified:** list exactly the commands you ran and their result, and what you could not
  run and why.
- Say what is good only when it helps the author keep it (a pattern worth reusing); no praise
  padding. Don't repeat the diff back.
