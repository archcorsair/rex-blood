# Recipes

The steps for the changes people make most, with what the compiler doesn't tell you. [ARCHITECTURE.md](ARCHITECTURE.md) explains the
parts they mention.

## Add a setting

1. In `pkg/settings/config.blood`, add a field with its default to `Config`, and a line for its name to `set_key`. Wrong values
   return false there.
2. Use it as `u.cfg.NAME`. A change in the config file reaches `Ui.take_config` in `app/run.blood`, which draws everything again.
   What a terminal has to be told goes into `style_pane`.
3. Give it a row in `SETTING_ROWS` in `app/views/settings_index.blood`, under the same name and beside the other rows of its card
   (`group`). The search in Settings and the command palette find it there. Then add its control at the same place of the page in
   `app/views/settings.blood`: `on_off` for a switch, `choice` for a menu with its choices in `setting_choices`, or `setting` with
   `segments`, `stepper` or `words`.
4. Add the name and its default to the test "every setting key parses its own default" in `pkg/settings/settings_tests.blood`, and to the
   list in the README. Take it off `docs/feature-gaps.md` if it was there.

The compiler doesn't compare the names in steps 1 and 3. If they differ, the control does nothing but show "Can't set".

## Add an action

An action is anything with a name in the command palette. It can have shortcuts, and people can change them.

1. In `pkg/settings/actions.blood`, add it to `Action` and give it a row in `ACTIONS`: its name in the config file, its title, its
   shortcuts. The length of the array is part of its type, so count it up.
2. Say what it does in `Ui.run` in `app/state/update.blood`.
3. Add it to a menu in `app/views/menus.blood` if the official apps have it there.
4. Add its shortcut to the table in the README.

The compiler asks for step 2, but not for the row in step 1. Without it the action has no title, no shortcut and no place in the
palette. Take the shortcut of the official Windows app, unless Linux uses those keys for something else. A test finds shortcuts that
are used twice.

## Call the server

1. Find the request in `pkg/rexapi/generated`, and read what the server says about it (see below).
2. Send it from `app/state/update.blood` with `call`, or with `block_call` for a method of a pane. If older servers don't have it,
   add a line to `Feature` in `pkg/wire/revision.blood` and ask that first.
3. Don't change the model yourself. The server sends an event for what happened, to every client, and `State.apply_event` in
   `pkg/model/apply.blood` is where it arrives.
4. If you need the answer, add a `Purpose` in `app/servers/live.blood`, send the call from there with `Live.ask`, and take the
   answer in `Live.on_reply`. A call from step 2 that fails shows its error by itself.
5. Teach the call to `Demo.answer` in `app/demo/server.blood`, so that the demo and the tests can use it.

A server describes its own calls. These start a private one and ask it, with the server programs from
[CONTRIBUTING.md](../CONTRIBUTING.md#with-real-rex-servers):

```sh
tools/dev/rex-server snapshot '$REX_BINS/snapshot/rex api list'
tools/dev/rex-server snapshot '$REX_BINS/snapshot/rex api describe session.zoom_block'
```

## Add something to look at

1. Write a function in `app/views` that takes `u: Ui` and `mut v: ui.View<Msg>`, and call it from `draw` in `app/views/draw.blood` or
   from the part it belongs to. Colors come from `u.pal`, sizes from `theme.blood`, buttons and text from `widgets.blood`.
2. Give a click a message with `v.on_click`. A new one is a line in `Msg` in `app/state/state.blood`, and `Ui.apply` in
   `app/state/update.blood` says what it does.
3. Give controls a name with `v.describe` or `v.describe_click_label`, for screen readers. Mark what is only decoration with
   `v.decorative`.
4. If other code looks for the thing you drew, put its name into `app/state/places.blood`.
5. Add a scene to `app/demo/shot.blood`, and look at it in both themes:

   ```sh
   tools/dev/dev run 'app/dev/try shots /src/out/shots'
   ```

A view only reads `Ui`. After a message the window draws by itself. If you change `Ui` anywhere else, set `u.dirty`. For movement,
use the springs in `motion.blood`, which also follow the desktop's setting for less motion.
