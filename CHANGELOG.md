# Changelog

What people who use the app notice. Each section becomes the text of its release, so
[docs/RELEASING.md](docs/RELEASING.md#write-what-changed) says how to write one.

## 0.0.5 - 2027-01-02

[](paint "The name Rex Blood and its icon are drawn in a terminal, and the cursor draws a rainbow behind it")

### New

- **Files in Compose Input**
  - Drop files or paste a screenshot into the box and send them along with your message
  [](drop "A picture is dropped into the box, then a message about it is written")
- **Insert from Compose Input**
  - Put your message in the terminal without sending it, with `Insert` or `Ctrl+Enter`
- **Drafts in Compose Input**
  - `Save Draft` tucks your message into a pen in the pane's header, click it to go on writing
  - Every pane keeps its own draft until you quit the app
  [](draft "Save Draft puts the message away, and a click on the pen in the header brings it back")
- **Syntax highlighting in Compose Input**
  - Start a code block with three backticks and a language, like `js`, and your code gets colors
  [](code "Two lines of JavaScript get their colors while they are written")
- **Drag several tabs at once**
  - Select tabs with `Ctrl` or `Shift`, then drag one and the rest come along, also to another session
  - Drop them outside the window to open them in a new one together, or on another window to move them there
  [](several "Three selected tabs are dragged out of a window and open together in a new one")
- **Tabs at the bottom or on the right**
  - Put your tabs at the top, at the bottom, or in a sidebar on the left or right, in `Settings > Appearance`
  [](places "The tabs move from the top to the bottom, to the left and to the right")
- **Hide the toolbar or the sidebar**
  - Your panes get the whole window, press `Alt+/` for the sidebar or `Alt+Shift+T` for the toolbar, and it stays that way after a restart
  - Move the pointer to the edge and it slides in over your panes, turn off `Show on hover` in `Settings > Appearance` if you don't want that
  [](hide "The pointer goes to the left edge, the sidebar slides in over the pane, and a click opens another tab")
- **Tray icon**
  - See when a tab needs you and jump to it from the icon's menu, turn it on in `Settings > Behavior`
  - Close your last window and Rex Blood can keep running there, so notifications still come
  [](tray "The icon gets an orange dot, and its menu opens the tab that needs you")
- **Filter hosts in the sidebar**
  - Pick which hosts you want to see with the filter button at the bottom, or right-click a host to show only that one
  - `Go to Tab` was behind that icon before, it's the magnifier next to it now
  [](hosts "Two of three hosts are unchecked in the filter, and the sidebar shows only the third")
- **Badge colors**
  - Programs that need you are orange, failed ones red and finished ones green, so you can tell them apart
  - Pick your own colors in `Settings > Notifications`
  [](badges "Dots come up on three tabs, and the one that waits changes from orange to pink and back")
- **Selection color**
  - Pick the color of selected text in `Settings > Terminal`, or swap text and background with `Inverted`
  - Selections have round corners, which you can turn off there
  [](selection "Selected text turns purple, then orange, then inverted")
- **Cursor effects**
  - Let the cursor glide, or draw a trail, a comet's tail or a rainbow behind it, in `Settings > Terminal`
  - Click in the little terminal there to try them
  [](cursor "The cursor jumps around in Neovim with each effect")
- **Crash reports**
  - If Rex Blood ever crashes, it offers to report that the next time you start it, and the GitHub issue is already filled in
  - No personal data is shared, and nothing is posted until you submit it
- **Copy mode shortcuts**
  - Change the keys of copy mode in your `init.lua`

### Changed

- **Animations in What's New**
  - See new features in action, right below their description
- **New window for a tab**
  - Move a tab to a new window and that window shows only this tab, not all your others again
- **Menu for selected tabs**
  - Right-click selected tabs and the menu shows how many there are
- **Closing several tabs asks first**
  - Also when nothing is running in them, unless `Ask before closing` is set to `Never`

### Fixed

- **Accent color on Plasma**
  - Some color schemes made the app's accent color far too dark, it's the one from your Plasma settings now
- **Startup commands come back after a server restart**
  - Commands with arguments, like `fish --login`, came back as your default shell, fixed now
  - Only works for terminals you open from now on
- **Title bar buttons on Plasma**
  - Moving them in System Settings needed an app restart, now they move right away
- **Windows that start maximized**
  - Un-maximizing one left it as big as your screen, now it gets its old size back
- **Notifications show up once**
  - With more than one window open, each of them sent the same one
- **New SSH hosts always ask about their key**
  - The question got lost when something else was open, and the host kept connecting
- **`Tab` in Settings**
  - The page now scrolls to where you are
- **Backslashes in the config file**
  - A value ending in a backslash wasn't read right
- **Quick terminal shortcut**
  - The command palette and the menu now show its keys
- **Images made of blocks in light themes**
  - Tools that draw pictures in the terminal with block characters got dark stripes, now the colors are right

## 0.0.4 - 2027-01-01

[](fireworks "Fireworks over a row of windows")

This is a big one!

Enjoy and Happy New Year 🎆! Thank you for using Rex Blood

### New

- **Quick terminal**
  - Trigger a Rex Blood terminal window from anywhere with a shortcut that slides out from the top, toggle it again and it hides. You don't need to have Rex Blood focused to bring it up
  - Turn it on in `Settings > Behavior`
  [](quick "A terminal slides down over two other windows, runs git status and slides away again")
- **Tabs in their own window**
  - Drag a tab or pane out of the window and drop it anywhere
  - `Restore to Main Window` brings a tab back to the original window
- **Drag between windows**
  - Drag a tab or pane into another Rex Blood window and place it beside a pane there
  - On Wayland, dragging panes between windows needs KDE Plasma
  [](windows "Neovim is dragged from one window into another, then Vite is pulled out into a window of its own")
- **Drag and drop files**
  - Drop files into your shell, even on another computer, or drag them out into your file manager, browser or chat
  - ℹ️ Rex 1.1.0 or higher required
  [](files "A picture is dragged from the file manager into a shell, which types its path")
- **Open links and files from other computers**
  - `Ctrl+click` a `localhost` link or a file path and it opens right here
  - Pick `Forward Port` for ports without a link
- **Themes**
  - Import themes from Ghostty and iTerm, or make your own in the **new theme editor** in `Settings > Themes`
  [](themes "A click on each theme changes the colors of the window")
- **Transparent background (I _needed_ this)**
  - Let your desktop show through the window, with or without blur, in `Settings > Appearance`
  - Adjust transparency to your heart's desire
  [](clear "The desktop shows through the window while Window transparency goes up to 40%")
- **Font picker**
  - Pick any fixed-width font on your computer in `Settings > Terminal`, choose a style like Light, and turn ligatures on or off
- **Zoom**
  - Make the whole app bigger or smaller, or change the font size of just one pane
  - Before, it was changing for every pane
- **Notification sounds 🔔**
  - Hear when a program needs you, fails or finishes
  - Keep your desktop's sound or pick from our new curated sounds: Wood, Chime, Glass or Arcade in `Settings > Notifications`
- **Compose Input**
  - Write a longer message in a box over your terminal and send it in one go (just like iOS)
  [](compose "Three lines are written in a box over the terminal and sent at once")
- **Tab previews**
  - Hover your pointer on a tab to see a live preview of its panes
  [](preview "The pointer rests on a tab and a small live picture of its panes shows")
- **Tab numbers**
  - Hold `Alt` or `Ctrl+Shift` to see which number takes you to which tab
  [](numbers "Alt is held down, each tab shows its number, and 3 opens the third one")
- **Go back and forward between panes**
  - Press `Ctrl+Alt+[` and `Ctrl+Alt+]`, or use the side buttons on your mouse
- **Minimize floating panes**
  - Click the minus in the header or press `Ctrl+Alt+M`
- **SSH passwords and passphrases 🔐**
  - Connect to hosts that ask for a password, passphrase, security key PIN or code
- **Startup command**
  - Pick another shell or your own command for new tabs in `Settings > Terminal`
- **Clipboard access for programs**
  - Programs can read your clipboard with OSC 52, after you allow it
- **Lua scripts**
  - Your own shortcuts and actions from `init.lua` work here now, scripts can ask you questions, and `rex open` and `rex do` can control the app

### Fixed

- **Installing an update no longer gets stuck**
  - On desktops without a password dialog the app kept waiting for a password
  - Now it opens a tab where you type it and see the update install
  - `Settings > About` shows you how to get a password window next time
- **Update channel in the terminal**
  - `rex-blood --update` ignored your update channel and only looked for releases, we now follow `Settings > About > Update channel`

## 0.0.3 - 2026-12-31

[](panes "The pointer drags the point where four panes meet, and all four change their size")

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

[](programs "Three rows of program icons glide past each other")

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
