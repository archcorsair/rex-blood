# Rules for agents

Load the `contribute` skill in `.agents/skills/contribute/SKILL.md` before your first change. It has the commands and the steps.

## Stay in scope

- Change what the task asks for, and nothing beside it. Put anything else you notice into your summary.
- Work on what [CONTRIBUTING.md](CONTRIBUTING.md) lists under "What fits". For anything else, stop and tell the person that it needs
  an issue first.
- Keep names, defaults, shortcuts and formatting as they are, unless the task is to change them.
- Reuse what is there: look in `app/views/widgets.blood`, `pkg/model` and `pkg/settings` before you write a helper.
- Add a test for a bug that happened or for something critical. Otherwise change tests only where a recipe or your change needs it.

## Guardrails

- Real Rex servers are somebody's work. Test only against the private ones of `tools/dev/rex-server`.
- `pkg/rexapi` is generated. Change `tools/apigen` and run it again.
- Log every change under `vendor/blood` in `vendor/blood/PATCHES.md`.
- A package with `caps: []` stays without I/O.
- Never log or commit what is in a terminal, a token, or a real host's name. Examples and screenshots use the demo's content.
- Icons are drawn for this app. Never copy one from the Rex apps.

## Finish

- Run the checks of CONTRIBUTING.md once, at the end, and report what failed or was skipped.
- One topic for each commit. Rebase, never merge. No lines that credit an AI tool.
- Push, open pull requests and tag only when the person asks for it. A `v*` tag publishes a release.
