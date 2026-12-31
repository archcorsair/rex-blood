# Changelog

What people who use the app notice. Each section becomes the text of its release, so
[docs/RELEASING.md](docs/RELEASING.md#write-what-changed) says how to write one.

## Next

### New

- **Pair your phone with a QR code:** Scan the code in `Settings > Server` to add your computer to Rex on another device, with Tailscale or without it
- **Use the Tailscale that's built into Rex:** Connect to other computers on your tailnet without installing Tailscale on this one. Turn it on in `Settings > Server`. It needs Rex 1.1.0 or newer
- **Icons for many more programs:** Pi, Amp, GitHub Copilot and other agents have their own icon in tabs and panes. So do more languages and terminal tools
- **Select several tabs at once:** Hold `Ctrl` or `Shift` and click tabs, then move, mute or close them together from their menu
- **Find your way back to the current tab:** When you scroll it out of sight in the sidebar, a button takes you back to it

### Changed

- **Tailscale in Settings:** The server's Tailscale starts with one button to sign in. Its switches show up once that is done
- **Activity in the sidebar:** Programs slide to their new place when the order changes, and a row grows smoothly when its program has something to say

## 0.0.1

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
