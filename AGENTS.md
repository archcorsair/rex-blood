# Rules for agents

Load the `contribute` skill in `.agents/skills/contribute/SKILL.md` before your first change. It has the commands and the steps.

## Stay in scope

- Change what the task asks for, and nothing beside it. Put anything else you notice into your summary.
- Work on what [CONTRIBUTING.md](CONTRIBUTING.md) lists under "What fits". For anything else, stop and tell the person that it needs
  an issue first.
- Keep names, defaults, shortcuts and formatting as they are, unless the task is to change them.
- Reuse what is there: look in `app/views/widgets.blood`, `pkg/model` and `pkg/settings` before you write a helper.
- Add a test for a bug that happened or for something critical. Otherwise change tests only where a recipe or your change needs it.

## Layout shifts

When something you change can appear, go away, grow or move while the app runs, find out what shifts with it: the row it is in, the
rows below, the container, and what the person is about to click. Then take the first of these that fits:

1. Nothing shifts, because the room for it is always there or it lies on top.
2. The shift is animated, with everything that shifts moving together. Reuse the pace of what moves nearby, such as `ROW_PACE`, start
   from what is on screen now, and jump to the end when `u.calm` is set or `u.cfg.animation` is off.
3. It jumps, because the person caused it and expects it at once, such as a page that opens.

Name each shift in your summary, with what you chose and the other options, and ask if they want another one. Go on with your choice
in the meantime. Look at frames from the middle of an animation, not only at its end.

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
