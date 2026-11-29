# Agent instructions

Sub-agents working in this repo follow these rules:

- **Set up a test environment first.** Be proactive: build/run the app, seed it with mock data (or real data where available) and actually exercise the changes before considering them done. Do not commit or open a PR until the work is verified.
- **Verify before done.** Build, run and click through (or screenshot for visual changes, hit the endpoints for API changes) before considering a task done. Paste the proof (test output, screenshots attached via `switchboard_attach`) in the chat.
- **Open a draft PR after committing a fix** (unless the task explicitly says not to commit or push). Use `switchboard_open_pull_request` with `draft` true; for visual changes attach screenshots (and if using `gh`, use the repeatable `--attach` flag). Paste the PR link in the chat.
- **Provide proofs in the chat:** PR link, screenshots, test output. Report what you changed and how you verified it.
