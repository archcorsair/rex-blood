# Changelog

What people who use the app notice. Each section becomes the text of its release, so
[docs/RELEASING.md](docs/RELEASING.md#write-what-changed) says how to write one.

## Next

### New

- **Compose Input:** Write a message over several lines in a box over your terminal and send it in one go. Open it from the command palette or give it a shortcut in `Settings > Shortcuts`. Press `Escape` and your text waits there for you
- **Quick terminal:** Press a shortcut anywhere and a terminal slides over your other windows, press it again and it's gone. Turn it on in `Settings > Behavior`
- **Import color themes:** Add a theme from Ghostty or iTerm in `Settings > Themes`, or drop its file into `~/.config/rex-blood/themes`. Edit the file and the colors change right away
- **Theme editor:** Make a theme your own in `Settings > Themes`: duplicate one, pick its colors and watch your terminals change as you go. You can rename and delete your themes there too
- **Tab numbers:** Hold `Alt` or `Ctrl+Shift` and each tab shows the number that takes you there
- **Drop folders and files into your shell on another computer:** They're copied into the folder you're in and their paths are typed for you, without replacing anything that's already there. Rex 1.1.0 or higher required
- **Drag files out of the file browser:** Drop one on a terminal to type its path, or on another file browser to copy it, even on another computer. Hold it over a tab to get there. Files from your desktop can be dropped on a file browser too. Rex 1.1.0 or higher required
- **Drag files into other apps:** Pull a file or folder out of the window and drop it in your file manager, a browser or a chat. From another computer it's downloaded first, so keep holding until it's there. Rex 1.1.0 or higher required
- **Minimize floating panes:** Click the minus in the header or press `Ctrl+Alt+M`, and the pane waits in the lower right corner until you click it. The ones you minimized in Rex on another device show up there too
- **Answer questions from scripts:** When a Rex script asks for text or a choice with `rex.ui.input` or `rex.ui.pick`, you can answer it right in the app
- **SSH passwords and passphrases:** Open hosts that ask for a password, your key's passphrase, a security key's PIN or a code. If a machine wants you to approve the login on a website, you get a button for the link
- **Go back and forward between panes:** `Navigate Back` returns to the pane you were in before, in any tab, session or host. Press `Ctrl+Alt+[` and `Ctrl+Alt+]`, or the side buttons of your mouse. `Settings > Appearance` can add buttons for it
- **More settings:** Sidebar text size, cursor thickness, bright colors for bold text, and opening Rex Blood at login
- **Port forwarding:** `Ctrl+click` a `localhost` link on another host and it opens in your browser here. `Close Port Forward` lists the open ones. Rex 1.0.0 or higher required
- **Forward any port:** Pick `Forward Port` in the command palette or a host's menu and type its number, no link needed. `Edit Host` lists the open ones, with links to copy
- **Open files from other hosts:** `Ctrl+click` a file path or `file://` link in a pane on another computer. You get a copy in `Downloads/Rex`, and it opens right away
- **Count on the app icon:** See in your taskbar or dock how many tabs need you
- **Waiting tabs first:** Switching to a session opens the tab that waits for you
- **Ctrl+J and Ctrl+K in lists:** Move down and up without leaving the letters
- **Full screen stays:** Close the window in full screen and it opens that way again
- **Scroll by half pages:** `Scroll Half Page Up` and `Scroll Half Page Down`. Give them a shortcut in `Settings > Shortcuts`
- **Open a folder from the command line:** `rex-blood FOLDER` and `rex app FOLDER` open it in a tab of the window you already have. `rex://session` links work now too
- **Font picker, font styles and ligatures:** Pick from the fixed-width fonts on your computer in `Settings > Terminal`, with a style like Light. Ligatures can be turned off
- **Tabs in their own window:** Drag a tab or a pane out of the window and drop it anywhere, or pick `Move Tab to New Window` in the tab's menu. Close that window and the tab is still in its session
- **Go to a tab's own window, or bring it back:** Click `Restore to Main Window` at the top of its own window. In the main window, the tab's menu has `Go to Window` and `Restore to This Window`
- **Drag panes and tabs between windows:** Pull a pane or a tab into another Rex Blood window and drop it beside a pane, on the tab bar or in the sidebar, like you do inside one window. On Wayland you need KDE Plasma for this. On other Wayland desktops you can still drag a window's own tab back
- **Notification sounds:** Hear when a program needs you, fails or finishes while you look elsewhere. Keep your desktop's sound or pick Wood, Chime, Glass or Arcade in `Settings > Notifications`, or None if you like it quiet
- **Clipboard access for programs:** Programs can read your clipboard with OSC 52 once you allow it, and long copies from programs work now too. Pick ask, allow or deny in `Settings > Terminal`
- **Zoom the whole app:** Make everything bigger or smaller, from 80% to 200%, in `Settings > Appearance` or with `Zoom In` and `Zoom Out`. Give them a shortcut in `Settings > Shortcuts`
- **Startup command:** Pick another shell or type a command of your own for new tabs, splits and sessions on this computer, in `Settings > Terminal`. If it can't start, you get your default shell instead
- **Font size for each pane:** `Ctrl+Plus`, `Ctrl+Minus` and `Ctrl+wheel` only change the pane you're in or point at, and `Ctrl+0` puts it back. For every pane at once there's `Increase Font Size in All Panes`
- **Shortcuts and actions from `init.lua`:** Key sequences like `Ctrl+A C`, key modes and your own actions work here too. The actions are in the command palette
- **Tab previews:** Rest the pointer on a tab to see a small live picture of its panes. Tabs you haven't opened yet only list what's in them
- **`rex open` and `rex do`:** Open links and files from any host on your computer, and control the app from a script. Turn on Remote Control in `Settings > Behavior` first
- **Transparent background:** Let your desktop show through the window, with or without blur, in `Settings > Appearance`. Text, colors and menus stay solid

### Fixed

- **Installing an update no longer loads forever:** On desktops without a password dialog the app kept waiting for a password. Now it tells you and copies the command to run instead
- **Update channel in the terminal:** `rex-blood --update` ignored your update channel and only looked for releases, now it follows `Settings > About > Update channel`

## 0.0.3 - 2026-12-31

### New

- **Onboarding experience:** `Getting Started` in the main menu points out what's worth knowing first. A new install opens with a page that finds your Rex server
- **Resize panes in both directions at once:** Drag the point where the gaps between panes meet
- **Changelog viewer:** `What's New` shows what changed in each version. Check out what's new before you install an update
- **Browse files next to your terminal:** `Open File Browser` starts in the folder of your pane, and opens files in a viewer. Rex 1.1.0 or higher required
- **Faster updates with Tip update channel:** Choose Tip in `Settings > About > Update channel`

### Fixed

- **Panes go back to the size of your window:** When opening your session from Rex on mobile your desktop session wouldn't size back to normal, fixed now
- **Pictures keep their shape:** The file viewer no longer stretches them out

## 0.0.2 - 2026-12-31

### New

- **Pair your phone with a QR code:** Scan the code in `Settings > Server` to open your computer's sessions on another device, with Tailscale or without it
- **Reach your tailnet without installing Tailscale:** Rex Blood can use the Tailscale that's built into Rex to connect to your other computers. Turn it on in `Settings > Server`. It needs Rex 1.1.0 or newer
- **Select several tabs at once:** Hold `Ctrl` or `Shift` and click tabs, then move, mute or close them together
- **Icons for many more programs:** Coding agents such as Pi, Amp and GitHub Copilot have their own icon now. So do more languages and terminal tools
- **Find your way back to the current tab:** When you scroll it out of sight in the sidebar, a button takes you back to it

### Changed

- **Sign in to Tailscale with one button:** The other Tailscale settings show up once you're signed in
- **Smoother Activity:** Programs in the sidebar slide to their new place, and rows grow and shrink smoothly
- **See when a new Rex is ready:** `Settings > Server` says so at the top, next to the button that restarts the server

## 0.0.1 - 2026-12-30

The first public release of Rex Blood, an unofficial Linux client for Rex terminal servers.

### New

- **Connect to your Rex servers:** Open the one on your own computer, or add others over SSH, Tailscale or HTTPS
- **Run your own server:** Start, stop or restart it in Settings, and reach it from your other devices with Tailscale
- **Arrange your panes:** Split a tab, drag panes to swap them, or float one over the others
- **See what needs you:** Activity shows which programs are working, done or waiting for you
- **Find any action or setting:** Type part of its name in the command palette
- **Choose your look:** Pick a dark and a light theme, and put your tabs on top or in a sidebar
- **Set your own shortcuts:** Click one in Settings and press the keys you want
- **Update from the app:** Rex Blood tells you about a new version and installs it with your package manager
- **Try the demo:** `rex-blood --demo` opens the app with made-up sessions, so you don't need a server

This is a first version, so expect bugs. The README lists the
[known limits](https://github.com/archcorsair/rex-blood#known-limits).
