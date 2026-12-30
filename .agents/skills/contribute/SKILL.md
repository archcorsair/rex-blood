---
name: contribute
description: Change Rex Blood's own code. Use when a task edits a `.blood` file, a setting, a shortcut, a view, a call to the Rex server, a package or a script in this repository.
---

# Contribute to Rex Blood

## 1. Know the task

Read what the task touches in `docs/ARCHITECTURE.md`: "Where things are", and "From a key to the server and back" for anything a
person can do. Its words matter: a tab is a `window` in Rex's API, a pane is a `block`.

For a feature, find its official name and behavior first. Search https://www.superlogical.com/rex/docs: the pages about the Mac app's
settings say the most.

Done when you can name the files you will change, and why no others.

## 2. Learn to write Blood

If `tools/dev/dev sh 'blood check'` doesn't run yet, do "Set up" in `CONTRIBUTING.md` first.

Blood is new, and close enough to Rust to mislead you. Read its guide before the first line, also if you think you know it:

```sh
tools/dev/dev sh 'cat /root/.blood/toolchains/v0.0.25/share/skill/SKILL.md'
```

`references/errors.md`, `language.md` and `traps.md` beside it explain a compiler message, a rule and a crash. Then read a file next
to the one you change, and write like it.

What surprises people here:

- There are no imports. `model.State` is a full path, and all of `app` is one namespace, so names must be unique in all its folders.
- A `match` without `_` is how the compiler finds the places you forgot. Keep it that way in `Ui.apply`, `Ui.run` and `Live.perform`.
- An array's length is part of its type.
- `needs { ... }` on a function says what it may do outside. A function in `app/state` that suddenly needs one is in the wrong place:
  push an `Out` instead.

## 3. Make the change

`docs/RECIPES.md` has the steps for a setting, an action, a call to the server and a view, with what the compiler doesn't catch. Follow
the one that fits, all of its steps.

Check as you go. This takes seconds:

```sh
tools/dev/dev sh 'blood check'
```

## 4. Show that it works

Run "Check your work" in `CONTRIBUTING.md` once, with the part about real servers if your change is in `pkg/link`, `pkg/wire`,
`pkg/snap`, `pkg/hosts` or `app/servers`.

Try what you changed. For behavior, use the demo with `kwinctl` or a test with `Rig`, as "Check your work" describes. For looks, draw one
scene as a picture:

```sh
tools/dev/dev run 'blood build app -o out/rex-blood && cp /usr/local/lib/libwgpu_native.so out/ && LD_LIBRARY_PATH=out out/rex-blood --screenshot out/shot.png --scene SCENE'
```

The first build takes about two minutes. `SCENES` in `app/dev/try` has the names of the scenes. Run `tools/dev/dev down` when you are
finished.

Done when every check has passed or you can say why it can't run here, the recipe's last step is done, and `git diff` holds only the
task. Then say in your summary what you changed, what you checked, and what you noticed and left alone.

## 5. Send it

Only when the person asks for a pull request. Read "Send it" in `CONTRIBUTING.md` again first, and do every point of it, also those about
the text.
