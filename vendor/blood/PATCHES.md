# Vendored Blood packages

Source: `github.com/anomalyco/blood`, tag `v0.0.25`, `pkg/ui` and `pkg/vt`. MIT, see `LICENSES/`.

To update: copy the new tag over these folders, reapply the list below, run every test.

## Changes

- Not copied: `pkg/ui/android`, `pkg/ui/web`, `pkg/ui/examples`, `pkg/ui/inbox`. Nothing here uses them.
- `package.blood` files: paths point at `vendor/blood`, and packages we don't vendor use `source: .Blood`.
- Tests run from `vendor/blood`: in every `*_tests.blood`, `sed -E 's#pkg/(ui|vt)([/" ])#vendor/blood/\1\2#g; s#clang-23#clang#g'`,
  except `ui/terminal/transport_tests.blood` and the two header lines quoted in `ui/win_shell_tests.blood`, which quote
  text from other files. Reverse it before offering anything upstream.
- Tests that need files not vendored here: `ui/android_vk_tests.blood` removed; the lines that read `examples/smoke.blood`
  and `tools/ui-preview/build.sh` removed from the mac, win and rounded-clip tests.
- Tests that assume macOS when a renderer is present, now correct on Linux: font names in `engine_layout_tests.blood`,
  glass in `mac_shell_tests.blood`, a transparent clear in `rounded_clip_tests.blood`.
- `vt/roundtrip_tests.blood` removed (5 tests): it needs `pkg/terminal`, which pulls in a second `ui.tokens`.
- `vt/restore.blood` added: builds a `Terminal` from decoded state (rows, prompt marks, kitty images). `pkg/snap` uses it.
  Tests in `vt/restore_tests.blood`.
- `vt/style.blood`: `Palette.base_extended` holds the host's own base colors 16 to 255. Empty means the xterm defaults, as before.
  `ui/terminal/session.blood` copies and compares it with the rest of the palette, so it reaches the screen.
- `vt`: erasing the display (`CSI J`) drops the OSC 133 prompt marks of the erased rows, which stayed at the pane's edge after
  `clear` (`mk_drop_rows` in `protocol/marks.blood`, called by `op_erase_display`). Test in `ops_m2_tests.blood`.
- `ui/terminal`: `PaneState.plain_paths` makes paths without a line number links too (`detect_path_at` in `links.blood`). The
  terminal can't look at files, so the app puts what doesn't open in `dead_link`, and `link_cwd` says where relative paths
  start. Off and empty by default. New `LinkTarget.key`.
- `ui/terminal`: a link stays under a pointer at rest when the text around it changes (`PaneState.hover_cell`, `pointer_left`), and
  `mailto:` addresses are links.
- `ui/terminal`: `PaneState.set_view_size`, for an app that sizes the grid itself: without it the scrollbar's place for the pointer
  stayed where the pane's edge was at first. `PaneState.on_scrollbar` says when to show an arrow instead of a text cursor.
- `ui/terminal`: `PaneState.link_shown`, true by default. While it is false, the link under the pointer has no underline and no
  preview. On X11 a modifier alone now sends `EV_MODS`, as on Wayland (`x11_push_mods` in `x11_linux.c`).
- `ui/terminal`: `PaneState.find_card`, true by default. An app that draws its own find bar sets it to false; the match
  highlights and scrollbar marks stay.

### `ui/linux` patches

"Backport" means the code comes from upstream `main` after 0.0.25: drop it when the new tag has it.

- **Keys (backport of upstream `8bda538` and what it builds on).** `shell_linux.c`: `linux_chord_sym` makes Ctrl and
  Super shortcuts work on non-Latin layouts and reports the unshifted key; keypad arrows, Insert and keypad Insert are
  named keys; holding F11 toggles fullscreen once. Tests: the key-repeat and chord tests from upstream.
- **Seams at fractional scales (backport from upstream `main`, `59de9f9` and before).** `shaders.wgsl.inc` is upstream's
  file: points come from the pixel position and the real target size (`target_px`, binding 9 in `wgpu_linux.c`), and quads
  and clips are half-open, so two panes that share an edge have no gap or overlap at 1.25, 1.5 or 1.75. A live resize
  configures the swapchain once per frame. Tests: upstream's seam test and its lost-device test.
- **Input methods.** `third_party/text-input-unstable-v3-*` generated from wayland-protocols 1.44 with wayland-scanner
  1.23.1 (`client-header` and `private-code`), which turns `UI_LINUX_HAS_TEXT_INPUT` and `UI_CAP_IME` on. In
  `wayland_linux.c` the text input is enabled once per focus instead of on every cursor move (enabling resets the
  composition), waits for `enter`, disables on `leave`, sends a rectangle only when it changes, applies `done` in protocol
  order with an absent preedit clearing the old one, drops a composition from before the last enable, splits commits longer
  than one event, and turns `delete_surrounding_text` into Backspace for text it committed itself just before. A headless
  shell accepts `set_ime_cursor` as the Mac's does. `ui.terminal` gains `PaneState.ime_cursor`, draws a composition under a
  hidden cursor, scrolls to it, and keeps it inside the right edge.
- **Fractional scaling.** `third_party/fractional-scale-v1-*` and `viewporter-*`, generated as above. When the compositor
  offers both, `wayland_linux.c` sizes the buffer to `round(surface * scale / 120)`, leaves `buffer_scale` at 1 and gives
  the surface its size through the viewport; the outputs' whole scales are the fallback, unchanged. `wgpu_linux.c` gains
  `ui_gpu_resize_px`, which draws exactly `scale` pixels a point over a size that need not be a whole number of points, and
  `linux_exact_resizes` reports that size to the app in `EV_RESIZE`. `window_display` answers the fractional scale. A
  scale change repaints like an output change does.
- **Terminal cells on the pixel grid.** `ui.terminal`: `cell_art.blood` and its tests are upstream `main`'s (`59de9f9`),
  which draw box lines on whole pixels; `render.blood` now lays cell art, underlines and strikes out in device pixels, and
  `PaneState.set_metrics` stores `CellMetrics.snapped`, so cells, padding and line widths are whole pixels at any scale.
- **Window controls and app id.** New `ui/window/linux.blood` and the two functions behind it, `blood_linux_window_defaults`
  and `blood_linux_window_control` (`shell_linux.c`, `wayland_linux.c`, `wayland_stubs.c`). `set_window_defaults` sets the
  app id, who draws the title bar, and whether Ctrl+Q and F11 stay with the host; `Window.begin_move`, `begin_resize`,
  `minimize`, `set_maximized`, `show_window_menu`, `set_decorations` and `set_edge_cursor` are for a title bar of the app's
  own. `Window.state` and `WindowInfo.state` say whether the window is maximized, fullscreen or tiled and who decorates
  it, from new bits in `UiDisplayMetrics.flags`. A new state or scale always reaches the app as `EV_RESIZE`, also when the
  resize was drawn inside `poll_window`; `poll_window` gains `live`, and the runner turns it off on Linux for a window
  with an `on_change`, which got no resizes there before. On X11 all of it is in `linux/chrome_x11.h`: Motif hints hide the
  desktop's title bar, and the window manager moves, resizes and maximizes the window. `WindowState.square` says that the
  corners are never round there. A Wayland window that was shown maximized gets back the size it had before (`own_w`, `own_h`),
  where the compositor leaves the size up to it.
- **Font fallback and color emoji.** New `linux/fonts_linux.h`, shared by `text_linux.c` (draws) and `wgpu_linux.c`
  (measures). A character the run's face lacks comes from the first installed font Fontconfig's sort gives for the face's
  style, and an emoji from a color font; upstream has DejaVu Sans only and draws no color. Runs are split per font,
  shaped whole, and cached by character and by run (the shape cache is 16 times larger: a CJK screen no longer shapes
  again every frame). Color glyphs go to an RGBA atlas (binding 10, `UI_GLYPH_COLOR` in `clip_ix`), at most two cells wide
  beside a fixed-width face. A fixed-width face's advances are whole pixels, so text lies on the terminal's cells at any
  scale, and it gets no `liga` or `clig` (from upstream `main`). A face spec may be a generic family at any weight (also
  upstream) or a Fontconfig pattern such as `JetBrains Mono:italic`, refused when the family has no slanted face.
  `field/offsets.blood`: a prefix cut inside an Arabic word is measured joined, so the caret has a place of its own after
  each letter whichever font draws it.
- **Font features and the list of fonts.** `Window.font_features` works on Linux for the faces an app registers
  (`ui_features_parse` in `fonts_linux.h`, `ui_text_set_features`, `ui_gpu_set_features`), in what is drawn and what is
  measured. The features go to the run's own font only, not to a fallback font. `ui.fixed_fonts` (`ui/window/linux.blood`,
  `blood_linux_fixed_fonts`) lists the installed fixed-width fonts with their styles. A font file in a face spec can have
  a `#3` at its end, the face in the file or its named style as Fontconfig counts them.
- **Scrolling both ways.** `wayland_linux.c` takes both axes of a `wl_pointer` frame in one `EV_SCROLL` (upstream drops the
  horizontal one), a wheel by `axis_value120` (seat version 8) at 40 points a notch, and fingers point for point with
  `UI_WHEEL_PRECISE` and a beginning and end. `x11_linux.c` maps buttons 6 and 7. `ui.terminal`: `PaneInput.Scroll` gains
  `delta_cols`, sent as WheelLeft and WheelRight to a program that tracks the mouse; a touchpad scrolls along the axis it
  moves most on.
- **Primary selection.** `third_party/primary-selection-unstable-v1-*` generated like the text input's, and new
  `linux/primary_linux.h`. `Window.primary_write` and `Window.primary_read` (`ui/window/linux.blood`) set and get what a
  middle click pastes. Text selected in a window of the same process is read from memory, since asking that window for it
  from the same thread would wait forever. On X11: `linux/offers_x11.h`.
- **Images and files from other programs.** `Window.offered_image` (`ui/window/linux.blood`, `wayland_offered_image` in
  `wayland_linux.c`) gives the reading end of a pipe with the clipboard's PNG, JPEG, WebP or GIF, in that order of
  preference. The app reads it as it arrives, so a large picture never holds up the window. `Window.offered_files` reads
  `text/uri-list`. Both also read what was dropped on the window, as does `Window.dropped_text`. A drag from another
  program arrives as an event of its own (`UI_EV_DRAG`, `ui.drag_of`), and the app answers with `Window.take_drag` and
  `Window.drag_done`; upstream refuses every drag. `wl_data_device_manager` is bound at version 3 for that. On X11, new
  `linux/offers_x11.h` asks a selection's owner which types it has before anything else (upstream took a picture's bytes
  for text when the owner sent them, as xclip does), and a thread with a connection of its own brings a picture. New
  `linux/drag_x11.h` is XDND.
- **Taking the focus.** `third_party/xdg-activation-v1-*` generated like the text input's. `Window.activate`
  (`ui/window/linux.blood`) brings the window to the front with a token from the desktop, such as the one that comes with a
  click on a notification. X11 needs no token: `_NET_ACTIVE_WINDOW` with the server's time. `Window.activation_token` asks
  for one to give to a program that the window starts.
- **A new scale on X11.** `x11_follow_scale` (`x11_linux.c`) follows `Xft.dpi` while the window is open; upstream reads it once.
  `x11_window_scaling` adds Xfce's window scaling, which is only in XSETTINGS (`Gdk/WindowScalingFactor`).
- **Round corners and a shadow.** `WindowDefaults.corner_radius` and `shadow`, for a window whose title bar the app draws;
  both go while it is maximized, fullscreen or tiled. New `linux/frame_linux.h`: the shadow is eight subsurfaces below the
  window that show parts of one image drawn once, so the window's size, coordinates and buffers are untouched and a resize
  only moves and stretches them. Only the ten units next to the window take the pointer, to resize by. `wayland_dress`
  sets the opaque region and the window geometry with each new size. `wgpu_linux.c`: `ui_gpu_set_corners` cuts the corners
  out of the finished frame (`corner_vs`, `corner_fs`; binding 9 now also carries the radius). Wayland only.
- **Ligatures in pieces.** Some fixed-width fonts draw `==>` as one glyph for each cell. `mark_pieces` (`text_linux.c`) finds them and
  `raster` loads them without hinting: FreeType 2.15 moves the lines of each differently, so that they don't meet.
- **Tooltips.** `Scene.unseen_button` (`step.blood`) gives the name and message of a button whose font has no size, so the app can
  say what an icon is for.
- **Runs on glibc 2.34.** `shell_linux.c` reads the number after `--frames` without `strtol`, which needs glibc 2.38 to run
  when it is built against 2.38 or later. `frame_linux.h` uses `sqrtf` instead of `hypotf`, which needs 2.35.
- **Scrolling by less than a line.** `PaneState.scroll_by` and `scroll_whole` (`ui/terminal/session.blood`) move the view by a part
  of a line. `Terminal.taller_snapshot_into` (`vt/snapshot.blood`) then adds the row above the viewport, and `view_pane`
  (`render.blood`) shows the lower part of it and everything else that much lower.
- **Dots that light up in turn.** `Drift.Pulse` (`canvas.blood`): a stroke that rests and swells once in a period, with an offset.
  `Scene.only_drifts` (`step.blood`) says that drifting strokes alone ask for frames, so the app can draw those less often.
  `ui.draws_in_software` (`ui/window/linux.blood`, `wgpu_linux.c`) says that there is no GPU.
- **The terminal's own cursor shape.** `PaneState.cursor_shape` shows where no program asked for a shape, and with `force_cursor_shape`
  everywhere (`ui/terminal/render.blood`). `vt.Cursor.chosen` (`vt/screen.blood`, `vt/ops.blood`) says that a program asked.
- **Cursor thickness and bright bold.** `PaneState.cursor_thickness` replaces the fixed widths of a bar, an underline and a hollow cursor,
  and `PaneState.bold_bright` with `text_color` draws bold text in colors 0 to 7 with 8 to 15 (`ui/terminal/render.blood`).
- **Pictures at any scale.** `UI_HEADLESS_SCALE`, 1 to 8, sets the scale of a window without a desktop (`shell_linux.c`). `tools/film` draws
  the app at 6.
- **Pictures in placeholder cells keep their proportions.** `km_emit_virtual_run` (`ui/terminal/kitty_media.blood`) fits the image into the
  cells of a virtual placement and centers it, as kitty and Ghostty do. Upstream stretches it over all of them. Rex's viewer places
  pictures this way.
- **A closed hand.** `PointerCursor.Grabbing` (`host/abi.blood`, `ui_host_abi.h`, `wayland_linux.c`, `x11_linux.c`) while something is
  dragged. Linux only.
- **Four arrows.** `PointerCursor.ResizeAll` (the same files), for where two dividers meet. Wayland's `all_resize` needs a newer protocol than
  most desktops have, so it is `all_scroll`, which looks the same.
- **No pointer.** `PointerCursor.Hidden` (the same files): no pointer at all, for while the person types.
- **A selection that is written over goes.** `se_wrote_over_selection` (`ui/terminal/session.blood`) drops a selection when its text is no
  longer there, as after `clear`; upstream keeps the place highlighted. `PaneState.select` sets one, and can ask for the place
  instead, which copy mode does.
- **How a selection looks.** `PaneState.selection_fg` is the color of all selected text and `selection_contrast` how far it stands out at
  least, both behind what a program chose. `rn_selected_ink` (`ui/terminal/render.blood`) has them, also for lines and box drawing, which
  kept their own color before. `selection_radius` rounds the corners (`rn_paint_round_span`).
- **Blocks keep their color.** `min_contrast` leaves U+2580 to U+259F alone (`rn_collect_pinned_cell_art` in `ui/terminal/render.blood`), because
  programs draw pictures from them, which got stripes. Test in `ui/terminal/render_tests.blood`.
- **Where the cursor is.** `PaneState.cursor_rect`, `cursor_lit` and `cursor_colors` (`ui/terminal/render.blood`) say where it is drawn, whether it
  shows in its blinking, and in which colors. With `cursor_elsewhere` the pane leaves it out, for an app that draws it on its way.
- **Where a selection is.** `PaneState.selection_rects` (`ui/terminal/render.blood`) gives the rectangles a selection takes up on
  screen, so the app can light it up when it is copied.
- **The side buttons of a mouse.** They come as `EV_KEY` with `HOST_KEY_BACK` and `HOST_KEY_FORWARD` (`ui/window/core.blood`,
  `ui_host_abi.h`, `wayland_linux.c`, `x11_linux.c`), because a press has room for three buttons only. Linux only. Checked in
  `linux_shell_tests.blood`, where upstream expects nothing from them.
- **Zoom.** `Window.zoom` (`ui/window/linux.blood`, control 8 in `shell_linux.c`, `wayland_zoom`, `x11_zoom`) sets the UI scale, 0.75 to 2,
  of a window that keeps its size on the screen, so it comes to more or fewer points; `set_ui_scale` keeps the points and makes the window
  larger. A window that would go below its smallest size grows, unless it is maximized, fullscreen or tiled. The pointer's place is reported
  again, and the input method's. `x11_rescale` is what `x11_follow_scale` did, for both. `frame_linux.h` draws the shadow again when the
  corners get another radius. Checked in `linux_shell_tests.blood`.
- **Layer surfaces that hide and come back.** `Window.show_layer` (`ui/window/wayland.blood`) shows a hidden layer surface at a share of the
  screen in use, for the quick terminal. Hiding now destroys the layer surface and showing makes a new one (`create_layer`, `show_layer` in
  `wayland_linux.c`), so it can move to another screen and edge. `uses_layer_shell` is true for a hidden one too, and `wayland_activate`
  takes a layer surface. Normal windows go the way they went.
- **Files dragged out of the window.** `Window.begin_drag` and `end_drag` (`ui/window/linux.blood`, `blood_linux_drag_start` and
  `blood_linux_drag_end` in `shell_linux.c`) give the desktop the drag of the button that is down, with `text/uri-list` and
  `text/plain` and only the copy action. New `linux/drag_out_wayland.h` (`wl_data_source`, version 3 or newer) and
  `linux/drag_out_x11.h` (XDND 5), and `linux/drag_out.h` for the data and the small card at the pointer. The app gets moves and the
  release as before: with their place over its own window, outside it elsewhere. On Wayland each request is answered on a thread of
  its own, at most 16 at once and 2 seconds long, so a slow reader never holds up the window. `shm_image` in `frame_linux.h` was part
  of `shadow_draw`.
- **A card outside the window, and drags between windows of the app.** `Window.set_card` and `place_card` (`ui/window/linux.blood`,
  `blood_linux_card_show` in `shell_linux.c` and `UI_CONTROL_CARD`) show a card with a name at the pointer outside the window too, for a
  drag that no other program hears of: a subsurface without input on Wayland (`drag_out_wayland.h`), an override-redirect window on X11
  (`drag_out_x11.h`). `DragOut.own` gives the desktop a drag that offers only `application/x-APP_ID.drag`, and `DragOver.own` and
  `Window.dropped_own` take it in another window of the same app ID (`UI_DRAG_OWN`, `UI_TAKE_DROPPED_OWN`). `drag_card_draw` takes the
  card's shape and a note after its name. Such a drag has the move action and the card with its middle at the pointer, which
  `set_card` changes while the desktop has the drag. `Window.tells_drag_end` (`UI_CONTROL_TELLS_END`) says whether the app can tell a
  release that nobody took from Escape, which it then gets as a key: on X11, and on KWin, known by its `org_kde_plasma_shell`. The
  window accepts its own drag also beside itself, as KWin else shows a cursor that forbids the drop on the empty desktop. On X11 the
  card has an empty input shape (`x11_see_past`, the SHAPE extension without its library), so that the window beneath it is found.
- **The shadow while a button is down.** KWin moves the pointer from the window to the subsurfaces of its shadow also with a button down,
  so the app missed moves and the release on the strip that resizes the window. Such a pointer still counts as the window's
  (`UiFrame.held` in `frame_linux.h`, `ptr_enter`, `ptr_leave` and `ptr_button` in `wayland_linux.c`).
- **See-through windows.** `Style.see_through` and `PaintRect.see_through` (`QUAD_SEE_THROUGH`) mark what belongs to a window's own ground,
  and `Window.see_through` (`ui/window/linux.blood`, control 9 in `shell_linux.c`) says how opaque that is. Text, borders, shadows and
  every other quad stay solid. `ui_gpu_set_ground` in `wgpu_linux.c` blends the marked quads' alpha with a constant and multiplies the
  colors by alpha in a last pass (`cover_vs`, `cover_fs`); at 1 there is no extra pass and pictures are the same as before.
  `gpu/encode.blood` draws a marked surface's shadow, ground and border as quads of their own. A see-through window has no opaque region
  (`wayland_dress`), and its shadow is left out under it (`frame_linux.h`). X11 needs a compositor and a window with alpha, which
  `WindowDefaults.see_through` asks for before it opens. Checked in `linux_shell_tests.blood`.
- **Blur behind a window.** `blur_linux.h` asks for it by `ext-background-effect-v1` (`third_party/`) or KDE's `org_kde_kwin_blur`, in the
  shape of the window. `Window.set_shape` (control 10) gives the shape of a layer surface's content while it slides. Wayland only.
- `ui/examples` is ours, not upstream's: a window with a text field and an echoing terminal pane, to look at in KWin.
