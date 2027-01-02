# New Rex versions, packages and releases

For maintainers, and for changes to `packaging`, `tools/update` or the workflows.

## Follow a new Rex version

A Rex server describes its own API with `rex api list --json`. `fixtures/rex/<channel>/help.json` holds the last capture
for each channel, and `tools/apigen/apigen regen` rebuilds `pkg/rexapi` from the snapshot one.

`.github/workflows/update.yml` does this for every new Rex build. It captures the API, regenerates the code and tests it
against all three channels. If that passes, it commits, and the next release has it. If not, it changes nothing and opens an
issue. It never starts a release. `tools/update/check --force` tries the same on your machine and changes nothing.

The description does not cover the terminal stream. A pane starts with a Ghostty snapshot, which `pkg/snap` decodes. A
change in that format shows up only when a test opens a real terminal.

## Update the Blood packages

`vendor/blood` holds patched copies of two Blood packages. Log every change in
[vendor/blood/PATCHES.md](../vendor/blood/PATCHES.md), which also says how to update them.

## Build the package

```sh
E=docker    # or podman
tools/dev/dev run 'packaging/build-tarball'
$E run --rm -v "$PWD:/src" docker.io/library/archlinux:base-devel /src/packaging/arch/build
$E run --rm -v "$PWD:/src:ro" docker.io/library/archlinux:base-devel /src/packaging/arch/check
```

The result is in `dist/arch`. The last command installs it in a clean Arch container and draws a window there.

The Debian and Ubuntu package comes from the same tarball:

```sh
tools/dev/dev run 'packaging/deb/build'
$E run --rm -v "$PWD:/src:ro" docker.io/library/debian:12-slim /src/packaging/deb/check
$E run --rm -v "$PWD:/src:ro" docker.io/library/ubuntu:22.04 /src/packaging/deb/check
```

The result is in `dist/deb`. These two releases have the oldest libraries it supports. The program must run on glibc 2.34.

The package for Fedora, RHEL and openSUSE comes from that tarball too:

```sh
tools/dev/dev run 'packaging/rpm/build'
$E run --rm -v "$PWD:/src:ro" docker.io/library/almalinux:9 /src/packaging/rpm/check
$E run --rm -v "$PWD:/src:ro" registry.fedoraproject.org/fedora:latest /src/packaging/rpm/check
$E run --rm -v "$PWD:/src:ro" registry.opensuse.org/opensuse/tumbleweed:latest /src/packaging/rpm/check
```

The result is in `dist/rpm`. If `rpmbuild` is missing, your image is from before this package: run `tools/dev/dev build`.

The Nix package wraps that tarball as well. This builds it from the one in `dist`, starts it and draws a window:

```sh
$E run --rm -v "$PWD:/src:ro" docker.io/nixos/nix:latest /src/packaging/nix/check
```

The flake itself downloads the tarball of the last release, which is named in `packaging/nix/release.json`.

Each build is for the CPU of the image. For ARM packages on an x86-64 machine, set `ARCH=arm64` for the dev commands and add
`--platform linux/arm64` to the checks. Under emulation the tarball takes about five minutes. There, use AlmaLinux 10 instead
of 9 and skip Debian 12: their software Vulkan drivers are missing or too old.

## Release

A release goes through four stages. Nobody can download anything before the third.

| Stage | Who | What happens |
|---|---|---|
| Draft | `release.yml`, from a tag | Runs all tests, builds every package, installs it on every distribution, and uses the program against today's Rex servers. Then it makes a draft and compares the files there with the tested ones |
| Try | You | Install the package from the draft and use it |
| Publish | You, with a button | `publish.yml` puts it into the pacman repository and the flake |
| Confirm | `publish.yml` | Downloads and installs it from outside, the way the README says, and lets the release before update itself. If that fails three times, people get the release before again, and an issue says so |

### Write what changed

The text of a release is its section in [CHANGELOG.md](../CHANGELOG.md). Collect the points under `## Next` while you work, in this form:

```md
### New

- **Shortcut recorder**
  - Click a shortcut in `Settings > Shortcuts` and press the keys you want
  - `Esc` keeps the one you had (#12)

### Fixed

- **Links in long lines**
  - A link that wraps now opens as a whole
```

On GitHub each bold title becomes a heading with its items below it. What's New shows the same.

Whatever can be shown gets a short animation below its items, in every release. One more goes over all of it, as the first line below the
version: the biggest change, the one that is the nicest to look at, or something for the season. Without that one What's New shows the app's
icon on top.

```md
## 0.0.4 - 2027-01-01

[](fireworks "Fireworks over a row of windows")

### New

- **Quick terminal**
  - Turn it on in `Settings > Behavior`
  [](quick "A terminal slides down over two other windows and slides away again")
```

The app and GitHub's page load them from the branch `media`. None of them is in the app.

1. Draw `quick` in `app/demo/pictures.blood` and add it to `PICTURES` there, 720 by 240, or 720 by 210 for the one on top. It moves the way
   the app does, and ends as it starts. Who has animations off sees the frame halfway through. The words in quotes show when it can't be
   loaded, and are for people who can't see it
2. Film it, dark and light: `--film DIR --take note-quick --theme dark --every 2`
3. Turn each into a lossless animated WebP with 30 frames a second: `ffmpeg -framerate 30 -pattern_type glob -i 'DIR/f*.png' -c:v libwebp_anim
   -lossless 1 -quality 90 -compression_level 6 -loop 0 -pix_fmt bgra quick-dark.webp`
   Aim for 1 MB, and stay below 4. A width of 1080, colors rounded to steps of 3, or lossy frames help with one that is bigger. The app
   can't read lossy frames with see-through parts, so each lossy one has to be a whole picture (`kmax=1` in Pillow)
4. Before the tag, push `quick-dark.webp` and `quick-light.webp` to the branch `media`, in a folder with the version as its name. Until the
   version has its number the app looks for them in the folder `next`
5. Remove the drawing again once its files are out. The one of `quick` stays as an example

Files that are out stay where they are, because every version of the app and the releases on GitHub load them from there.

- The headings are New, Changed and Fixed, in this order. Leave out the ones with nothing below them
- A point is a bold title, which is the name people already use for the feature. One to three items follow, one fact each: what people can do
  now, where to turn it on, what it needs. A title has no colon, and neither a title nor an item ends with a period
- Put the names of actions, settings and keys in backticks, exactly as the app has them: `` `Open File Browser` ``,
  `` `Settings > About > Update channel` ``, `` `Ctrl+Shift+E` ``. In What's New a click on them does the action or opens the setting
- Leave out what only developers notice
- A few words above `### New` are fine, such as a greeting. Write an emoji as itself, because What's New doesn't know `:bell:`
- End the last item with the pull request if there is one, as in `(#12)`, or `(#12, #15)`. The release then thanks its author. Merged pull
  requests that no point names are added by themselves

The downloads and the link to every change are added too. `packaging/release/notes VERSION` prints the whole text.

### Make a release

1. In one commit, rename `## Next` to the version and the day in UTC, as in `## 0.0.2 - 2026-12-31`, and put the same version into
   `packaging/VERSION`. Look at What's New once, with its animations from the branch `media`.
2. Push it to `master`, then its tag: `git tag -m 0.0.2 v0.0.2 && git push origin v0.0.2`
3. When the Release run is green, open the draft on the releases page. Install its package and use it. See that the
   animations play.
4. Press Publish release. The Publish run takes about ten minutes. Wait until it is green.

If a run fails before step 4, nobody has noticed anything. Delete the tag, fix the cause and start again with the same version:
`git push --delete origin v0.0.2 && git tag -d v0.0.2`

To release `master` for a new Rex build without a new version, run `gh workflow run release.yml`. The draft gets a fourth number, as in
0.0.2.57. Go on with step 3.

The Arch package is signed if the repository has a `PACKAGE_SIGNING_KEY` secret with an armored GPG private key.

### Builds of every change

A push to `master` starts `tip.yml`. It runs the tests, builds the packages and installs them on one distribution of each kind. Then
`packaging/release/tip` puts them into the prerelease `tip`, in place of those before. People who chose Tip in Settings get them as an
update. The version is that of the last release with a fourth number from 1000 on, as in 0.0.2.1036, so the next release is newer.
Packages you build to try something stay below: use 0.0.2.900 and up.

Nobody tries these builds first, and they don't run against Rex servers. Push to `master` only what you would use yourself. If one is
bad, push the fix. Changes to documents and workflows alone make no build.

### Take a release back

Start Publish from the Actions tab. Enter the last good release as the version, and the bad one as the one to take back. Or:

```sh
gh workflow run publish.yml -f version=0.0.1 -f withdraw=0.0.2
```

The releases page, the pacman repository and the flake then give people 0.0.1 again. The bad release becomes a draft with all its files.
If there is no good release, enter `none` as the version.

This stops new installations. Nobody who already has 0.0.2 goes back by themselves, because package managers only go up:

- Fix it, or revert the commit that broke it, and release 0.0.3. Everybody gets that one. Never use a number again that was out.
- Until then, people on Arch can go back with `sudo pacman -Syu rex-blood`, and with Nix by `nix profile upgrade rex-blood`. Others
  install the older package from the releases page.

## The README's video

`tools/film/make` makes it, from the app to the finished files. It needs Blender and about three hours on a fast graphics card, and
its first lines say what else. The app draws its part itself, from the script in `app/demo/film.blood`.

GitHub doesn't play videos from the repository. Put the two files into a comment field of any issue here, and use the links it makes:

| File from `out/film/videos` | Where its link goes in `README.md` |
|---|---|
| `readme.webp` | `src` of the first picture |
| `github.mp4` | `href` around it |

A video of the demo alone needs no Blender:

```sh
tools/dev/dev run 'app/dev/try film /src/out/demo'
ffmpeg -framerate 60 -i out/demo/f%05d.png -pix_fmt yuv420p -crf 16 out/demo.mp4
```
