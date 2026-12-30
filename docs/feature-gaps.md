# Feature gaps

What the official Rex apps can do and Rex Blood can't. Compared on 2026-12-28 with the notes of all 169 releases for the
Mac, iPhone and iPad, Windows, and the server. The comparison comes from reading code, not from running the apps side by
side. "Since" names a release whose notes mention the feature, not always the first one.

Size: **S** is a few places in the app and a server call that exists. **M** needs new interface or new state. **L** needs a
part the app doesn't have at all.

## You run into these today

Something looks as if it should work, or another client did something this app can't show.

| What | Official apps since | Size | What it takes, and what is there now |
|---|---|---|---|
| Drop a folder on a shell prompt of another host, or files into that shell's current folder | mac/1.0.1-preview.3 | M | Dropped and pasted files go to the server's upload folder (`app/servers/uploads.blood`), as `terminal.upload_begin` puts them there. Folders are refused |
| Minimize a floating pane, and bring back one that was minimized in another client | mac/0.1.0-preview.25 | M | `session.set_layer_state` and a place to list them. `Tab.place` in `pkg/model/state.blood` skips minimized panes, so they are invisible here |
| Drag files out of a file browser, into one, and between machines | mac/1.0.2 | L | Drag and drop, then `fs.drag`, `fs.drop` and `fs.download_begin`. The file browser itself works |
| Open a file path or `file://` link of a remote host | mac/0.1.0-preview.29 | M | `terminal.download_begin` and a place for the files. Files on this computer open |
| Open a `localhost` link of a remote host through a forwarded port | mac/0.1.0-preview.31 | L | Local listeners and `com.superlogical.tunnel`. The link opens on this computer today, where nothing listens |
| Open an `ssh://` host, or list the machines of your tailnet, without Tailscale on this computer | iPhone and iPad | L | The server's `/api/tailnet/dial` refuses port 22 and has no list of machines. `https://` hosts work, by their full address |
| Answer SSH password, passphrase and PIN questions, and show a login message with its link | mac/1.0.2 | L | An askpass helper and a dialog. `BatchMode=yes` in `pkg/hosts/ssh.blood` refuses every question |

## Small additions

| What | Official apps since | Size | What it takes, and what is there now |
|---|---|---|---|
| Tabs that bounce while their program waits, with its message in place of the title | mac/0.1.0-preview.34 | S | Only a dot shows it |

## Medium

| What | Official apps since | Size | What it takes, and what is there now |
|---|---|---|---|
| Go back and forward through visited panes | mac/0.1.0-preview.35 | M | `server.focus_history.reverse` |
| A tab or pane dragged out of the window gets a window of its own | mac/0.1.0-preview.16 | M | Dragging is in `app/input/carry.blood` |
| List a host's port forwards and close them | mac/1.0.1 | M | The app forwards no ports, see the `localhost` links above |
| Font list with styles and ligatures | mac/0.1.0-preview.25 | M | The font is a typed name |
| Answer questions a script asks (`rex.ui.input`, `rex.ui.pick`) | ios/0.1.0-preview.2127 | M | `client.reply` and a dialog. The script gets no answer from this app |
| Sounds, and a count on the app icon | mac/0.1.0-preview.13 | M | No audio code. The count is a D-Bus signal |
| Open a folder in the running window, also through `rex app FOLDER` with `REX_APP` | server/1.1.0-preview.1 | M | The app has no single-instance handoff |

## Large

| What | Official apps since | Size | What it takes, and what is there now |
|---|---|---|---|
| Several windows, tabs torn off into a window | mac/0.1.0-preview.18 | L | One window per process. New Window starts another one |
| Import and edit themes | mac/0.1.0-preview.22 | L | 14 built-in themes |
| Quick terminal over other apps, global shortcut | mac/1.0.0-preview.3 | L | Layer shell and the desktop's shortcut portal |
| Shortcuts, key sequences and actions from `init.lua` | mac/0.1.0-preview.8 | L | `client.keymap`, `client.action`. Keys already go out as `client.key` |
| `rex open` and `rex do client.*` from a host act on this client | server/1.0.0 | L | `client.perform`, `client.reply` |
| `rex://` links | ios/1.0.3 | M | A link handler and single instance |
| Pair a phone with the server by QR code | mac/0.1.0-preview.25 | M | `server.pairing.*`. Settings > Server has the rest: start, stop, restart and Tailscale |

## Smaller or rarer

- Tabs and sidebar: tab bar at the bottom or on the right, toolbar hidden until the pointer comes near, text size of the sidebar, a filter by host, preview pictures of tabs, tab
  numbers and shortcut hints while a modifier is held, several tabs selected at once, the waiting tab first when switching
  sessions
- Terminal: bold text in bright colors, selection colors, cursor thickness and effects, a font size per pane, scroll by
  half pages, copies that a program sends through the server, programs that read the clipboard, touch screens, pinch and
  swipe
- Windows and desktop: whole interface zoom, transparent background, full screen remembered, open at login, tray icon
- Hosts: proxies, web hosts that need a login, hosts shared with the `rex` command
- Other: a box to write long messages in, another shell or a startup command for a tab, links for other apps
  after a question, Ctrl+J and Ctrl+K in lists, network and graphics diagnostics, setup of agents and a first-run tour,
  microphone and speaker for another device

## Left out

Bug fixes, speed, the `rex` command itself, and what belongs to one system:
Finder, Siri, Handoff, Dock, Glass, WSL, PowerShell, Mica, haptics and the on-screen keyboard.
