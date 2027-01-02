# Rex Blood

An unofficial Linux client for [Rex](https://www.superlogical.com/rex/docs) terminal servers, written in
[Blood](https://blood-lang.org) 🩸

Runs on Wayland and X11, and has been used/tested on KDE Plasma, GNOME, Cinnamon and Xfce

Fun interactive demo: https://archcorsair.com/rex-blood

<a href="https://github.com/user-attachments/assets/4b2a060a-6d78-4b03-81c1-6168f1cd9f37">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (prefers-color-scheme: light)" srcset="docs/images/light.png">
    <source media="(prefers-reduced-motion: reduce)" srcset="docs/images/dark.png">
    <img src="https://github.com/user-attachments/assets/124a60a8-a460-44f1-ba17-8c015be32553" alt="A short film of the Rex Blood window: hosts and sessions in the sidebar, terminal panes that split and swap places, and the change from dark to light">
  </picture>
</a>

Rex Blood is not made or supported by Superlogical. Setting expectations :warning: Expect bugs: this is a first version, and Blood itself is pre-alpha

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/light.png">
  <img src="docs/images/dark.png" alt="The Rex Blood window: four tabs across the top and three terminal panes">
</picture>

# Install

Install instructions can be found [here](https://archcorsair.com/rex-blood/#install)

You need a Vulkan driver and a CPU with x86-64-v3 (Intel Haswell, AMD Zen, or newer) or 64-bit ARM. The ARM packages
are built and tested on ARM servers, but haven't been tested on a desktop yet. There is none for Arch

You also need [Rex](https://www.superlogical.com/rex/docs/linux/installation) on each computer you connect to. Use the official
install. A package somebody else made, such as one from the AUR, can be an older version. If a command like `rex block new` says
`is not implemented`, your Rex is older than 1.1.0, or you may not have the official one

## Arch or CachyOS

Download `rex-blood-*.pkg.tar.zst` from the [releases page](https://github.com/archcorsair/rex-blood/releases), then:

```sh
sudo pacman -U ./rex-blood-*.pkg.tar.zst
```

To get new versions with `pacman -Syu`, add the repository to `/etc/pacman.conf`:

```ini
[rex-blood]
SigLevel = Optional TrustAll
Server = https://github.com/archcorsair/rex-blood/releases/download/arch
```

`Optional TrustAll` accepts packages that are not signed, which they are not yet.

## Debian or Ubuntu

The package is for Debian 12, Ubuntu 22.04, and newer releases. On GNOME it has only been tried on Ubuntu 26.04

Download `rex-blood_*_amd64.deb` from the [releases page](https://github.com/archcorsair/rex-blood/releases), or
`rex-blood_*_arm64.deb` for a 64-bit ARM computer:

```sh
sudo apt install ./rex-blood_*.deb
```

There is no apt repository. The app [updates itself](#updates)

## Fedora, RHEL or openSUSE

The package is for Fedora 45, RHEL 9 and its rebuilds, openSUSE Leap 16 and Tumbleweed. It has been installed and started
on Fedora, AlmaLinux 9 and both openSUSE releases, but not yet used on a desktop there. On ARM it needs RHEL 10, because
RHEL 9 has no Vulkan driver for it

Download `rex-blood-*.x86_64.rpm` from the [releases page](https://github.com/archcorsair/rex-blood/releases), or
`rex-blood-*.aarch64.rpm` for a 64-bit ARM computer. Then, on Fedora or RHEL:

```sh
sudo dnf install ./rex-blood-*.rpm
```

On openSUSE, where `zypper` has to be told to accept a package that is not signed:

```sh
sudo zypper install --allow-unsigned-rpm ./rex-blood-*.rpm
```

There is no dnf or zypper repository. The app [updates itself](#updates)

## Nix

You need Nix with flakes turned on:

```sh
nix run github:archcorsair/rex-blood
nix profile add github:archcorsair/rex-blood
```

To get a new version, run `nix profile upgrade rex-blood`. On NixOS, add it to the flake of your system instead:

```nix
{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";
  inputs.rex-blood.url = "github:archcorsair/rex-blood";
  inputs.rex-blood.inputs.nixpkgs.follows = "nixpkgs";

  outputs = { nixpkgs, rex-blood, ... }: {
    nixosConfigurations.HOSTNAME = nixpkgs.lib.nixosSystem {
      modules = [
        ./configuration.nix
        ({ pkgs, ... }: {
          environment.systemPackages = [ rex-blood.packages.${pkgs.stdenv.hostPlatform.system}.default ];
        })
      ];
    };
  };
}
```

### Known Limitations

It has only been started in a container with a software graphics driver, not on a NixOS desktop, and not on ARM

On other distributions, programs from Nix do not find the graphics driver, and the app stops with "No suitable graphics
adapter found". [Home Manager](https://github.com/nix-community/home-manager/blob/master/docs/manual/usage/gpu-non-nixos.md)
can set the driver up for them

# Updates

Once a day Rex Blood asks GitHub for the newest version, you'll be alerted with a notification when there's an update available. Install downloads the package, compares
its checksum and gives it to your package manager, after your desktop has asked for the password. Your sessions keep running
while the app restarts. Check for Updates in the main menu, or with the default shortcut: `Alt+Shift+U`. What's New in the same menu shows what changed
in each version

To get every change before it is released, choose Tip in `Settings > About > Update channel`. These builds passed the tests, but
nobody has used them yet. If you go back to releases, you keep the build you have until a newer release is out. With Nix there are
only releases

If your desktop has no password dialog, Install opens a tab that asks for the password there. To get a password window next time,
install and start a polkit agent. On Hyprland that's the package `hyprpolkitagent`: start it with
`systemctl --user start hyprpolkitagent`, and put the same command in Hyprland's autostart. On Sway, niri and other small window
managers, install `lxqt-policykit` and have `lxqt-policykit-agent` start with your desktop

#### Updates without opening Rex Blood

```sh
sudo rex-blood --update        # follows your update channel, add --tip for the build of the last change
```

If you get the app from the pacman repository or with Nix, it only tells you the command for the update. A package that somebody
else made never looks by itself. Adjust how often you want to check in: `Settings > About`

# Connect

Rex Blood opens the server on your own computer, and can start it if it isn't running. `Getting Started` in the main menu shows
you around. To add another server, choose `Add Host` in the main menu at the top left. It lists the machines on your tailnet that
run Rex, if Tailscale is installed on this computer. You can also type an address:

| Address | Connects over |
| --- | --- |
| `ssh://user@machine` | SSH, with your own SSH keys and settings |
| `https://machine` | a Rex server's web address |
| `/path/to/server.sock` | a socket on this computer |


#### Open a server without saving
```sh
rex-blood --host ADDRESS
```

Right click on a host in the sidebar to disconnect it. It then stays at the end of the list, also after a restart, until you
press Connect. Edit Host in the same menu changes its address, name and icon

With more than one host, the filter button under the sidebar's list picks which hosts it shows. Show Only This Host and Hide
Host in a host's menu do the same

`Ctrl+click` a `localhost` or `127.0.0.1` link in a terminal of another host, and it opens in the browser on this computer. Rex
Blood forwards the port, under the same number if it is free here, and only programs on this computer can reach it. For a port
without a link there is `Forward Port` in the command palette and in the host's menu, where you can also pick the port here.
`Close Port Forward` in the same places lists the forwards and closes them, and so does Edit Host, which has their links to copy.
They also end when you quit or disconnect the host, and with the session they were made in. This needs Rex 1.0.0 or newer on the
host

`Settings > Hosts` lists every host. Drag one by the dots at its left to change the order. For hosts over SSH, choose there which
agent has your keys: the desktop's own, 1Password, Bitwarden, GNOME Keyring or GnuPG

If a machine wants a password, the passphrase of your key, the PIN or a touch of your security key, or a code, the app asks you.
It shows a login message too, with a button for its link. Answers are never saved, so a lost connection asks again: at once for
the host you are looking at, while others show `Log In` in the sidebar. This needs OpenSSH 8.4 or newer on your computer

`Settings > Server` starts, stops and restarts the Rex server on your computer, and signs it in to Tailscale so that your other
devices reach it. A server that was stopped starts without Tailscale, also after a reboot. To always have it on, start the
server with the option `--tailscale`

To add your computer to Rex on a phone or another computer, choose `Pair` there and scan the QR code. It works for the hosts on
your tailnet too. A device that isn't on your tailnet can use Superlogical Networking instead: the code is for one device, and
you let it in once both show the same number. Paired devices are listed in `Settings > Server`, where you can remove them

You can open the other computers on your tailnet without installing Tailscale on this one. Sign the server in to Tailscale, then
turn on `Connect through this server's Tailscale` there. Add a computer by its full address, such as `studio.example.ts.net`. It
is saved in Rex's own list of hosts too, because the server only connects to those. This needs Rex 1.1.0 or newer on your
computer, and doesn't work for `ssh://` addresses

#### Open a folder
```sh
rex-blood FOLDER
```

It opens in a new tab on this computer, in the window you used last. With Rex 1.1.0 or newer, `rex app FOLDER` does the same in
tabs that Rex Blood opened. For other terminals, set `REX_APP` to the path of `rex-blood`

A `rex://session` link shows the session it names, if that is on one of your hosts

# Shortcuts

Shortcuts based off the official Windows app, except where Linux uses the keys for something else

| Keys | Action |
| --- | --- |
| Ctrl+Shift+T, Ctrl+Alt+W | New tab, close tab |
| Ctrl+Tab, Ctrl+Shift+1 to 8, Ctrl+Shift+9 | Next tab, go to that tab, go to the last tab. Alt with the number works too. Hold the modifier and the tabs show their numbers |
| Alt+D, Alt+Shift+D, Ctrl+Shift+D | Split right, split down, split the longer side |
| Alt+arrow, Alt+], Alt+[ | Move to the pane beside, the next, the previous |
| Ctrl+Alt+[, Ctrl+Alt+] | Back to the pane you were in before, in any tab, session or host, and forward again. The side buttons of a mouse do the same, unless the program under the pointer uses the mouse. With Shift they always do |
| Alt+Shift+arrow, Ctrl+Alt+Shift+arrow | Swap the pane with its neighbor, move its border |
| Ctrl+Shift+W, Ctrl+Shift+R | Close pane, undo close |
| Ctrl+Shift+Enter, Ctrl+Alt+Enter | Zoom the pane, float it |
| Ctrl+Alt+M | Minimize a floating pane, or bring back the last one |
| Alt+N | New window |
| Ctrl+Shift+N, Alt+K | New session, change session. A name typed into the list can become a new session |
| Alt+/, Alt+. | Hide the sidebar or show it again, show what programs do in it |
| Alt+Shift+T | Hide the toolbar, or show it again |
| Alt+T | Show a hidden toolbar or sidebar for a moment |
| Ctrl+1, Ctrl+2, Ctrl+3 | In the open list: sessions, panes, activity |
| Ctrl+J, Ctrl+K | Move down and up in any list, like the arrow keys |
| Ctrl+Alt+U | Mark the tab as unread, to come back to it later. The next visit clears the mark |
| Ctrl+Shift+C, Ctrl+Shift+V | Copy, paste. A pasted image is uploaded and its path typed. Copied files and folders are uploaded too, or just their paths typed when the terminal is on this computer. At a shell's prompt they go into the folder it is in, and one whose name is taken gets a number. Folders, and the shell's own folder, need Rex 1.1.0 or newer. Dropping files, images or text on a terminal does the same, and files dropped on a file browser are copied into the folder it shows |
| Ctrl+Shift+M | Copy mode, see below |
| Ctrl+Shift+I | Insert a path: a list of the files and folders there. Tab completes |
| Ctrl+Shift+E | Open Rex's file browser beside the pane, in the pane's folder. Enter opens a file in a viewer. It needs Rex 1.1.0 or newer |
| Ctrl+Shift+G, Alt+G | Open a tab in a folder, or in a favorite one. Toggle Favorite Folder in the Favorites menu adds the pane's folder |
| Ctrl+Shift+Up, Ctrl+Shift+Down | Previous prompt, next prompt |
| Ctrl+Plus, Ctrl+Minus, Ctrl+0 | Bigger or smaller text in this pane, and back to the size from the settings. Ctrl+wheel does it for the pane under the pointer. Increase Font Size in All Panes changes every pane and the setting |
| Ctrl+Shift+F, F3, Shift+F3 | Find, next match, previous match |
| Ctrl+click | Open a link or a file. A file on another host is downloaded to `Downloads/Rex` first |
| Ctrl+Insert, Ctrl+Shift+Insert | Send the next key to the program, or all of them until pressed again |
| Ctrl+Shift+P | Command palette, with every other action |
| Ctrl+, or Ctrl+Shift+, | Settings |
| Alt+Shift+U | Check for updates. The same keys then install one and restart the app |
| Ctrl+Shift+. | Dismiss a notice |

Hold `Ctrl` and click tabs to select several, or `Shift` to select all up to the one you click. Their menu and the shortcuts for
a tab then move, mute, mark or close all of them. Drag one of them and the others on its host come along. A plain click or `Escape`
ends the selection

Panes, tabs and sessions move when you drag them, a pane by its header. Dropped near an edge of another pane it goes beside
that one, and in the middle the two change places. A floating pane goes where you drop it. Hold `Ctrl` to put it back beside
another pane. The gaps between panes, the edges of a floating pane and the sidebar's edge can be dragged too. Where gaps meet, a
drag resizes in both directions. With the sidebar or the toolbar hidden, or the tabs at the bottom, the empty part of the headers
along the top moves the window

Drop a tab or a pane outside the window and it opens in a window of its own. `Move Tab to New Window` in the tab's menu does the
same. That window lists only its tab and the ones you open in it. The tab stays in its session, so closing the window closes
nothing in it. Your other windows mark the tab and show two buttons in place of its panes: `Go to Window` brings its window to the
front, and `Restore to This Window` closes that window and shows the tab here. Both are in the tab's menu and the command palette
too. To bring the tab back from its own window, click `Restore to Main Window` at the top. This needs a session bus, which every
desktop has

Select several tabs first and they open in one new window together. `Restore to This Window` then brings back one tab and leaves
the window open for the rest, and `Restore to Main Window` at the top brings back all of them

Drag a tab or a pane into another Rex Blood window and it goes to the same places as inside one window: beside a pane, in the middle
of one to change places, or onto the tab bar or the sidebar. A tab with several panes only goes onto the bar or the sidebar.
Several selected tabs stay tabs: drop them on the panes of a window that doesn't have them yet and they join its tabs, without a
split. When the last of a window's own tabs leaves it like this, the window closes. On Wayland this needs KDE Plasma. On other
Wayland desktops only a window's own tabs, dragged all at once, go into another window, and anything else opens in a new one

Files and folders move between panes too: drag one out of a file browser onto a terminal to type its path, or onto another file
browser to copy it there. Hold it over a tab to open that tab first, also one of another host. Between hosts the files go through
this computer, and a terminal there gets the path of the copy. The original always stays, and a copy whose name is taken gets a
number. It needs Rex 1.1.0 or newer on both hosts

Drag a file or folder on out of the window and drop it on another app, such as a file manager or an upload box in a browser. The
app gets a copy, never the original. A file on another host is downloaded to `Downloads/Rex` first, up to 1 GB, so keep holding
until the download at the pointer is done. If you let go earlier the file still arrives there, and a message says where. Links in
a folder from another host are left out

Minimized floating panes wait in the lower right corner of their tab, also those you minimized in another client. Click one to
bring it back

`Compose Input` in the command palette opens a box over the pane to write a longer message in, for a coding agent for example.
`Enter` sends it all at once, as if you had pasted it and pressed Enter. `Shift+Enter` starts a new line. `Escape` or `Save Draft`
closes the box and keeps your text for that pane until you quit the app. Files and pictures you drop on the pane or paste into the box go along with your
message. On another computer they are uploaded first. `Ctrl+Enter` or `Insert` puts the message in the terminal without pressing Enter
there. Code between two lines of `` ``` `` is colored when you name the language after the first one, such as `` ```js ``. A pen in the
header of a pane says that it has a draft, and opens it. Most other shortcuts close it too and then do what they always do. It has no
shortcut of its own, because `Ctrl+Shift+E` opens the file browser here. Give it one in Settings under Shortcuts

To change a shortcut, click it in Settings under Shortcuts and press other keys. A program in the terminal doesn't get the
keys of a shortcut. To give them back, press `Backspace` there instead, or set it to nothing under `[keys]` in the config file:
`split_right = ""`

### Shortcuts from your server

Shortcuts, key sequences, key modes and actions from a server's `init.lua` work while a pane of that server is on screen, and
change when you reload that file:

```lua
rex.bind("ctrl+a>c", "client.tab.new")
rex.bind("ctrl+a>t", "run_checks")
rex.action{ name="run_checks", title="Run Checks", category="Harbor", run=function() return "All good" end }
```

- Shortcuts you set in Settings win over those in `init.lua`, and those win over the defaults of this app.
  `rex.unbind` takes a default away. The keys for Settings, the command palette and sending keys to the program can only be
  changed in Settings
- After the first keys of a sequence, a box shows what can come next. `Escape` or a click cancels it, and so does a key that
  doesn't fit. None of these keys reach the program
- Your actions are in the command palette, and a short notice shows their result or error. Those that need arguments only work
  from a shortcut that gives them
- `client.window.close` always asks first, and an action can't paste your clipboard or install an update

### Commands from your hosts

Turn on Remote Control in `Settings > Behavior`, and the `rex` command on any connected host can act in this app:

```sh
rex open https://example.com report.pdf
rex do pane.split direction=right
```

- `rex open` opens links in the browser of this computer. A file from another computer is copied to `Downloads/Rex` and opens from
  there, and one that could run as a program is only shown in the file manager
- A `localhost` link from another computer opens through a forwarded port, as `Ctrl+click` does. So does a sign-in that returns to
  `localhost`, if that port is free here and `rex` on the host is 1.1.0 or newer
- `rex do` does what the action does from a shortcut, in the session on screen. `rex -C CLIENT actions` lists the actions, and
  `rex client ls` the clients
- It is off until you turn it on, because every program on those hosts can use it. At most 8 links, files and windows open in a
  minute

# Copy mode

`Ctrl+Shift+M` starts a cursor that moves through the terminal's text with the keyboard. This matches the vi keys of tmux

| Keys | Action |
| --- | --- |
| h j k l, arrows, w b e, 0 ^ $, { }, %, g G, H M L | Move. A number before a key repeats it |
| Ctrl+U, Ctrl+D, PgUp, PgDn | Half a page, a page |
| v, Shift+V, Ctrl+V, Shift+arrows | Select characters, lines, a block. o goes to the other end |
| / ? n Shift+N, f t ; | Search the text, find a letter in the line |
| y or Enter, Shift+D | Copy the selection, or up to the end of the line, and leave |
| q or Esc | Leave |

Your `init.lua` can change these keys with the `pane.copy_mode` actions of Rex. They only count while copy mode is on:

```lua
rex.bind("x", "pane.copy_mode.select", { mode = "char" })
```

# Quick terminal

A terminal that slides over your other windows and hides again with the same shortcut. Turn it on in `Settings > Behavior`, and your
desktop asks you for the keys. To pick them later, click `Choose` or `Change` next to `Shortcut`. On Plasma that opens System Settings, so
don't forget `Apply` there. Your desktop suggests the keys you write under `[keys]` in the config file, such as
`quick_terminal = "alt+shift+q"`, when it asks for the first time

If Settings shows no button for it, give this command a shortcut in the desktop's keyboard settings:

```sh
rex-blood --quick
```

It has a session of its own, `quick-terminal`, on this computer or a host you pick. `exit` ends it. The shortcut works once Rex Blood
has started, also after you close its windows. Turn on `Open at login` to have it right away

On GNOME and X11 it is a normal window that comes to the front

# Settings

Settings are kept in `~/.config/rex-blood/config.toml`. You can also edit that file; changes apply when you save.
`Ctrl+F` in Settings searches all pages, and the command palette finds settings too

```toml
tabs = "sidebar"            # or "right_sidebar", "top", "bottom"
show_toolbar = true         # false hides it, or the sidebar if that has the tabs
show_on_hover = true        # a hidden one slides in when the pointer is at its edge of the window
appearance = "auto"         # follows the desktop; or "light", "dark"
dark_theme = "Tokyo Night"
light_theme = "Default"
app_icon = "crimson"        # blood red; or "sunset", the one it starts with
sidebar_width = 250
sidebar_font_size = 13      # 11 to 16
zoom = 100                  # 80 to 200 percent: the size of everything in the window, terminals too
window_transparency = 0     # up to 80 percent: how much of the desktop shows through the window and its panes
background_blur = true      # blurs what shows through, on desktops that can, such as Plasma
pane_headers = true         # each pane's program and folder, above it
desktop_title_bar = false   # true: the desktop's own title bar above the toolbar
back_buttons = false        # true: buttons to go back and forward between panes
font = "JetBrains Mono"
font_style = ""             # one of the font's styles, such as "Light"
font_size = 13              # what panes start at; 6 to 48
ligatures = true            # join characters like -> and != into one symbol
line_height = 1.0           # 0.8 to 2
padding = 10                # around the text in a pane
cursor_blink = true
cursor_shape = "bar"        # or "block", "underline"; a program can ask for another one
force_cursor_shape = false  # true: programs can't
cursor_thickness = 2        # 0.5 to 3
cursor_effect = "off"       # how the cursor moves: "smooth", "trail", "comet" or "rainbow"
selection_color = "theme"   # or "inverted", "red", "orange", "yellow", "green", "blue", "purple", "pink", or your own like "#3D59A1"
round_selection = true      # false: square corners
improve_contrast = false    # true: text that is hard to tell from its background gets lighter or darker
bold_bright = "off"         # bold text uses the bright colors: "always", "light_themes" or "dark_themes"
startup_command = "fish --login"  # what new tabs, splits and sessions on this computer run; empty is your default shell
session_folder = "~/code"   # where new sessions start; ~ works on this computer only
confirm_close = "auto"      # asks when a program is running or several tabs close; or "always", "never"
closing_last_tab = "close_session"  # or "keep_session", which leaves it with no tabs
remote_control = false      # true: rex open and rex do on your hosts can act in the app
check_updates = "daily"     # looks for a new version of the app; or "hourly", "weekly", "never"
update_channel = "release"  # or "tip", a build of every change before it is released
undo_close = "30s"          # how long something closed can come back: up to "10m", or "off"
favorites = ["~/code"]      # the folders Go to Favorite lists
animation = true            # panes move to their place, and pop in and out
hide_buttons = ["new_tab"]  # or "activity", "commands", "switch_session", "split_right", "split_down",
                            # "float_pane", "minimize_pane", "zoom_pane", "close_pane"
copy_on_select = false      # a middle click pastes the selection either way
open_at_login = false       # true: starts with the desktop
tray_icon = false           # true: an icon in the desktop's tray
keep_in_tray = false        # true: closing the last window leaves the app there
quick_terminal = false      # true: a terminal over your other windows, see above
quick_terminal_host = ""    # a saved host's ID from hosts.json. Empty is this computer
quick_terminal_hides = true # hides when you click another window
quick_terminal_edge = "top" # or "bottom", "left", "right"
quick_terminal_width = 100  # percent of the screen, from 20
quick_terminal_height = 50
focus_follows_mouse = false # true: the pane the pointer moves onto gets the keyboard, without a click
programs_may_copy = true    # the program in the focused pane can set the clipboard
clipboard_read = "ask"      # whether that program can read the clipboard; or "allow", "deny"
connect_through_tailscale = false # true: the Rex server on this computer connects you to your tailnet
notifications = true        # and one switch for each kind: notify_waiting, notify_failed, notify_finished,
                            # and notify_messages for those a program sends itself
notification_sound = "desktop"  # the desktop's own; or "wood", "chime", "glass", "arcade", "none"
badge_waiting = "orange"    # the badge on a program that needs you; or "red", "yellow", "green", "blue", "purple", "pink",
                            # or a color such as "#3dcb74"
badge_failed = "red"
badge_finished = "green"    # also on tabs marked as unread
idle_in_activity = true     # programs that say they are idle stay in Activity
count_on_icon = true        # how many tabs wait, failed or have something new, on the app's icon
ssh_agent = ""              # the socket of the agent with your SSH keys, such as "~/.1password/agent.sock".
                            # Empty is the desktop's own

[keys]
new_tab = "ctrl+shift+t"
```

Color themes of your own go in `~/.config/rex-blood/themes`: Ghostty theme files, or `.itermcolors` files from iTerm. `Import` in
Settings > Themes puts them there. A theme is called like its file, and its background decides whether it is a dark or a light one.
Changes to the file apply when you save.
The menu of a theme there edits, renames, duplicates or deletes it. The ones that come with the app can only be duplicated, and the
copy is yours to edit. Saving in the editor changes nothing in the file but the colors you changed

## Known limits

- Servers behind a login page can't be added
- Secure connections need TLS 1.3
- On X11 there are no input methods or round corners, and a shadow only where the desktop draws one
- A see-through window on X11 needs a compositor, shows after you restart the app, and has no blur
- Slanted text needs a font with a real italic, and emoji fonts in the COLRv1 and SVG formats are skipped
- Arabic letters in a terminal are not joined
- Files you drag out of Rex's file browser go to the terminal, not into Compose Input
- Notifications make no sound on Plasma before 6.4, or when your desktop mutes notification sounds
- Only ports of the host itself can be forwarded, not those of other machines it reaches, and links to names such as
  `app.localhost` open without a forward
- Apps in a sandbox, such as Flatpaks, may not be able to read a file you drag to them
- Output can be missing or repeated right after a busy pane opens or reconnects. Open the pane again when it is quiet

## Contribute

[CONTRIBUTING.md](CONTRIBUTING.md) shows how to build the app and what fits. [docs/feature-gaps.md](docs/feature-gaps.md) lists what
the official apps can do and this one can't yet.

## Thanks

A big thank you to [@steelbrain](https://github.com/steelbrain) for supporting this project early on.

## License

[MIT](LICENSE). [THIRD_PARTY.md](THIRD_PARTY.md) lists the code of others in it.
