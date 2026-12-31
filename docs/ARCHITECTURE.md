# Architecture

Rex Blood is a native Linux client for [Rex](https://www.superlogical.com/rex) servers, written in Blood 0.0.25. The server
runs the shells. The app connects to it, draws what is in them and sends back what you type.

## Words

| In the app and its code | In Rex's API | What it is |
|---|---|---|
| host | server | A machine that runs a Rex server. The app shows several at once |
| session | session | A named group of tabs on a host |
| tab | window | One screen of a session, with one or more panes |
| pane | block | A terminal, or another program's surface. `block` in our code is the server's ID of one |

## Where things are

| Path | What it does | I/O |
|---|---|---|
| `app` | The program: its window, what is in it, and what happens when you use it | yes |
| `pkg/settings` | The config file, every action with its shortcuts, the terminal's color themes | none |
| `pkg/model` | What the app knows about hosts, sessions, tabs and panes, and how the server's news changes it | none |
| `pkg/link` | The connections to Rex servers, on a thread of their own | yes |
| `pkg/wire` | The protocol those connections speak: which message may come when | none |
| `pkg/snap` | Reads the picture of a terminal that a server sends when a pane opens | none |
| `pkg/rexapi` | The types of Rex's API. Generated, never edited by hand | none |
| `pkg/hosts` | Addresses, SSH, host keys and agents, Tailscale and the list of saved hosts | yes |
| `pkg/updates` | Finds the newest release of the app, installs it with the system's package manager, and reads what changed | yes |
| `pkg/qr` | Makes QR codes | none |
| `pkg/dbus` | The message format of the desktop's session bus | none |
| `vendor/blood` | Patched copies of Blood's `ui` and `vt` packages. `PATCHES.md` there lists every change | |
| `tools/dev` | The build container, private test servers and a desktop without a screen | |
| `tools/apigen` | Writes `pkg/rexapi` from `fixtures/rex/*/help.json` | |
| `tools/update` | Follows new Rex versions. A workflow runs it | |
| `tools/icon`, `tools/sound`, `tools/film` | Make the app icon, the notification sounds and the README's video | |
| `packaging` | The packages for each distribution | |

A package without I/O has `caps: []` in its `package.blood`, and the compiler refuses code in it that opens a file or a socket.
Keep them that way: these are the parts that tests can run whole.

### Inside `app`

| Path | What is there |
|---|---|
| `main.blood`, `run.blood` | The options, and the loop that everything runs in |
| `window.blood` | The window: its events, when to draw, the clipboard |
| `state/` | `Ui`, which is everything the window shows, the messages that change it, and the names of drawn things |
| `views/` | What draws `Ui`. One file for each part of the window, and `widgets`, `icons` and `theme` for all of them |
| `input/` | Keys, pointer and wheel, dragging, copy mode |
| `servers/` | Between `Ui` and the servers: calls, answers, uploads, downloads, the list of hosts |
| `desktop/` | Notifications, colors, links, what another start of the program hands over, how the windows find each other, the quick terminal's process and shortcut, the config file and themes on disk, the entry in the desktop's menu |
| `demo/` | `--demo` with its made-up server, the scenes for screenshots, and the film |
| `tests/` | Tests that need more than one of these |

All of `app` is one namespace. The folders are for people, so a name has to be unique in all of them.

## From a key to the server and back

1. `Win.turn` in `app/window.blood` takes an event from the window. `carry_event` in `app/input/carry.blood` sees it first and
   keeps it while a tab, session, pane or host is dragged. Then `Ui.on_event` in `app/input/input.blood` gives it to the
   terminal, finds the shortcut it is, or leaves it to the drawn controls. A shortcut and a click both become a `Msg`.
2. `Ui.apply` in `app/state/update.blood` handles each `Msg`, and `Ui.run` each action. They change `Ui`. They do no I/O: what
   has to happen outside goes into `Ui.out` as an `Out`.
3. `run_live` in `app/run.blood` takes each `Out` to four places in turn: `Win.local`, `Files.local`, `Desktop.local` and
   `Live.perform`. Each does what it is for and passes on the rest.
4. `Live.perform` in `app/servers/live.blood` gives calls to `link`, which sends them from its own thread.
5. What a server says comes back as a `link.Event`. `Live.on_link` and `Live.on_reply` hand it to `pkg/model`, where
   `State.apply_event` and `State.apply_view` change the hosts, sessions and tabs. They return `Effect`s, the things
   that need another call.
6. `Win.paint` draws when `Ui.dirty` is set. `draw` in `app/views/draw.blood` lists the parts from back to front.

The window never waits for a server. What a program prints doesn't pass through `pkg/model`: `Live.on_link` gives it to the
pane's terminal.

Before you act on the pointer or a key, ask who has it: `Ui.grab` is what a held button took hold of, `Ui.overlay` the open menu or
dialog, and `Ui.finding()` an open find bar, which is no overlay. `Ui.pane_at` finds the pane at a point, and `Ui.focus_pane` gives a
pane the keyboard and tells the server.

The demo has a small loop of its own, `run_demo`, in which `app/demo/server.blood` answers in place of a server. The tests in
`act_tests` and `carry_tests` use that server too.

## What the packages promise

- **`snap`** takes input that is cut at any byte. It checks every length against a limit before it allocates, and skips records it
  doesn't know once their checksum is right. What comes after the end belongs to the live stream.
- **`wire`** takes and gives whole WebSocket messages and has no sockets. The control connection speaks `rex.control.v1` at
  `/api/control`, a pane's stream `rex.data.terminal.v1` at `/api/data`.
- **`link`** takes `Command`s and gives `Event`s, each with the number of its host. A file descriptor wakes the window when there
  are new ones. It connects again by itself.
- **`rexapi`** has one type for each request and each answer. Reading one ignores fields it doesn't know and keeps enum values it
  doesn't know, so a newer server doesn't break an older app.
- **`hosts`** runs the system's `ssh`. It finds Tailscale machines with `tailscale status --json` and only reads from them.
- A first login never asks anything. If the machine wants an answer, and the person started the connection or looks at that host,
  `hosts` logs in once more with this program as `SSH_ASKPASS`. That second process gives the question to the app over a private
  socket and prints the answer for `ssh`. The other runs of `ssh` share this login, so it asks only once.
- With `connect_through_tailscale`, a tailnet host is reached through the Rex server on this computer: `link` asks its socket for
  `/api/tailnet/dial` and then speaks TLS with the host over that connection. The server only does it for hosts in its own list, so
  `app/servers/tailnet.blood` adds them. If it can't, `link` takes the usual way.

### API revisions

The app offers every revision from 0 to `rexapi.API_REVISION`, and the server picks one. Code for a newer feature asks
`wire.Feature` whether that revision has it. Raising the maximum needs the live tests to pass with that Rex version.

## Rules

- Tests never touch a real Rex server. `tools/dev/rex-server` starts private ones.
- The app never starts, stops or changes a server unless you ask it to.
- Everything from a terminal, a server, `tailscale`, `ssh` or the session bus is untrusted. Check it before use, and clean text
  with `model.clean_line` before you show it.
- Never log what is in a terminal, what somebody types, or a token.
- The app should feel like the official Rex apps. Their icons and artwork are theirs: draw your own.
