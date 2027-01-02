// Internal shared types and backend contracts for pkg/ui/linux/{shell,wayland,x11}_linux.c.
#pragma once
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "ui_linux.h"
#include "../ui_ime.h"
#include "../ui_inbox.h"

#if UI_LINUX_HAS_SHELL
#include "third_party/xdg-shell-client-protocol.h"
#include "third_party/xdg-decoration-unstable-v1-client-protocol.h"
#include "third_party/cursor-shape-v1-client-protocol.h"
#include "third_party/viewporter-client-protocol.h"
#include "third_party/fractional-scale-v1-client-protocol.h"
#include "third_party/primary-selection-unstable-v1-client-protocol.h"
#include "third_party/xdg-activation-v1-client-protocol.h"
#include "third_party/ext-background-effect-v1-client-protocol.h"
#if UI_LINUX_HAS_TEXT_INPUT
#include "third_party/text-input-unstable-v3-client-protocol.h"
#endif
#include "../ui_host_table.h"
#include "../ui_shell_core.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>
#if !defined(UI_LINUX_HAS_XRANDR) && defined(__has_include)
#  if __has_include(<xcb/randr.h>)
#    define UI_LINUX_HAS_XRANDR 1
#    include <xcb/randr.h>
#  endif
#endif
#ifndef UI_LINUX_HAS_XRANDR
#  define UI_LINUX_HAS_XRANDR 0
#endif
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#ifndef UI_LINUX_A11Y_ENABLED
#define UI_LINUX_A11Y_ENABLED 0
#endif

// When shell_linux.c unity-includes wayland_linux.c and x11_linux.c (default so package.blood
// requires no extra c_sources), internal helpers stay translation-unit static. Compiling each .c
// standalone (or with -DUI_LINUX_SHELL_SEPARATE_TU) gives them external linkage with zero warnings.
#ifdef UI_LINUX_SHELL_UNITY
#  define UI_LINUX_INTERNAL static
#else
#  define UI_LINUX_INTERNAL
#endif

#define INBOX_CAP   256u
#define BENCH_MAX   512u
#define MAX_OUTPUTS 8u
#define TICK_NS     8333333uLL
#define WL_FRAME_WAIT_NS 100000000uLL
#define UI_TI_COMMIT_CAP 4096u // no Wayland message is longer

#define EV_TICK   1u
#define EV_RESIZE 2u
#define EV_MOVE   3u
#define EV_DOWN   4u
#define EV_UP     5u
#define EV_SCROLL 6u
#define EV_KEY    7u
#define EV_TEXT   8u
#define EV_QUIT   10u
#define EV_BLUR   12u
#define EV_FOCUS  13u
#define EV_MODS   14u

// Something dragged from another program. `a` and `b` are where, as for a move, and `mods` is what
// happened with what the drag holds. The values are those of ui/window/linux.blood.
#define UI_EV_DRAG      32u
#define UI_DRAG_OVER    0u
#define UI_DRAG_LEFT    1u
#define UI_DRAG_DROPPED 2u
#define UI_DRAG_FILES   0x10u
#define UI_DRAG_IMAGE   0x20u
#define UI_DRAG_TEXT    0x40u
#define UI_DRAG_OWN     0x80u // from a window of this app
// The app's answers to it.
#define UI_DRAG_REFUSE 0u
#define UI_DRAG_TAKE   1u
#define UI_DRAG_DONE   2u
// What the app lets be dragged out of its window: files as a list of addresses and as text, and the look of the card at
// the pointer, with colors as 0xRRGGBB. With `own`, `files` is something for the app's other windows and there is no text.
// `note` is what the card says after the name, in the color `faint`. Borrowed for the call.
typedef struct DragOffer {
    const uint8_t *files, *text, *label, *note;
    uint64_t       files_len, text_len, label_len, note_len;
    uint32_t       face, paper, edge, ink, faint;
    bool           own;
} DragOffer;
// What wayland_offered_text and x11_offered_text read.
#define UI_TAKE_CLIPBOARD_FILES 0u
#define UI_TAKE_DROPPED_FILES   1u
#define UI_TAKE_DROPPED_TEXT    2u
#define UI_TAKE_DROPPED_OWN     3u
// The one of blood_linux_window_control that both desktops share. The others are where they are done.
#define UI_CONTROL_ZOOM 8u
#define UI_CONTROL_SEE_THROUGH 9u
#define UI_CONTROL_SHAPE 10u
#define UI_CONTROL_CARD 11u
#define UI_CONTROL_TELLS_END 12u
// What it answers.
#define UI_SEE_THROUGH_WINDOW  1u
#define UI_SEE_THROUGH_BLUR    2u
#define UI_SEE_THROUGH_RESTART 4u

// HostEvent.mods, as the Mac host sends them.
#define MOD_PRIMARY 1u
#define MOD_SHIFT   2u
#define MOD_ALT     4u
#define MOD_SUPER   8u
#define MOD_REPEAT  16u
_Static_assert(MOD_REPEAT == UI_MOD_REPEAT, "MOD_REPEAT must match UI_MOD_REPEAT");

// Events from blood_ui_post_event, apart from the shell's own inbox so that a producer on any
// thread can never use up the room compositor events need. Guarded by LinuxShell.mu.
typedef struct LinuxPosts {
    HostEvent ring[INBOX_CAP];
    uint32_t  head, tail;
    uint32_t  lead; // posts to deliver before the shell's next event
    bool      quit_pending;
    uint32_t  quit_pending_mods;
    uint64_t  quit_pending_ns;
} LinuxPosts;

typedef struct LinuxShell {
    UiSurfaceKind kind;
    UiGpu        *gpu;
    uint32_t      w_pt, h_pt;
    float         scale;
    float         ui_scale;
    // From blood_linux_window_defaults, as this window opened.
    char          app_id[256]; // empty: made out of the title
    bool          client_deco;
    bool          no_quit_chord;
    bool          no_fullscreen_keys;
    float         min_w_pt;
    float         min_h_pt;
    bool          fullscreen; // as last asked for; a hidden Wayland window comes back this way
    bool          animating;
    atomic_bool   dead;
    bool          focused;
    bool          is_panel;
    bool          is_overlay;
    bool          no_key;
    bool          ignores_mouse;
    bool          activating;
    uint64_t      next_tick_ns;
    char          title[256];

    // Headless: the PNG close writes, and how many events the input script runs before it quits.
    bool          custom_headless;
    bool          headless_daemon;
    const char   *png_path;
    char          png_buf[1024];
    int           script_step;
    int           script_len;
    // Live windowed --frames N limit (0 = unlimited).
    int           live_frame_limit;
    uint32_t      live_frames_presented;
    bool          live_quit_sent;

    // Wayland
    struct wl_display    *wl_dpy;
    struct wl_registry   *wl_reg;
    struct wl_compositor *wl_comp;
    uint32_t              wl_comp_ver;
    int32_t               wl_buffer_scale;
    bool                  wl_scale_pending; // a new buffer scale waits for a buffer that fits it
    struct xdg_wm_base   *xdg_base;
    struct zxdg_decoration_manager_v1 *deco_mgr;
    struct zxdg_toplevel_decoration_v1 *deco;
    struct xdg_activation_v1 *act_mgr;
    struct wl_seat       *wl_seat;
    uint32_t              wl_seat_ver;
    struct wl_keyboard   *wl_kbd;
    struct wl_pointer    *wl_ptr;
    struct wp_cursor_shape_manager_v1 *cur_mgr;
    struct wp_cursor_shape_device_v1 *cur_dev;
    uint32_t              cur_kind;
    uint32_t              ptr_serial;
    bool                  ptr_inside;
    uint8_t               ptr_buttons; // bit 0 left, bit 1 right, bit 2 middle
    uint8_t               left_buttons; // what was down as the pointer left, until the end of that event
    struct wl_output     *wl_out[MAX_OUTPUTS];
    int32_t               out_x[MAX_OUTPUTS];
    int32_t               out_y[MAX_OUTPUTS];
    int32_t               out_w_px[MAX_OUTPUTS];
    int32_t               out_h_px[MAX_OUTPUTS];
    int32_t               out_scale[MAX_OUTPUTS];
    int32_t               out_transform[MAX_OUTPUTS];
    uint32_t              out_name[MAX_OUTPUTS];
    bool                  out_shows[MAX_OUTPUTS]; // the window is on this output
    uint32_t              out_n;
    uint32_t              active_out;
    bool                  has_active_out;
    struct wl_surface    *wl_surf;
    struct wp_viewporter *vp_mgr;
    struct wp_viewport   *vp;
    struct wp_fractional_scale_manager_v1 *frac_mgr;
    struct wp_fractional_scale_v1 *frac;
    uint32_t              frac_120;       // the compositor's scale in 120ths; 0 leaves it to the outputs
    uint32_t              surf_w, surf_h; // the size it asked for, surface-local; 0 follows w_pt and h_pt
    uint32_t              own_w, own_h; // the size it had before it was maximized, fullscreen or tiled
    uint32_t              buf_w, buf_h;   // the buffer that makes, once frac_120 is known
    struct xdg_surface   *xdg_surf;
    struct xdg_toplevel  *xdg_top;
#if UI_LINUX_HAS_TEXT_INPUT
    struct zwp_text_input_manager_v3 *ti_mgr;
    struct zwp_text_input_v3         *ti;
    bool                              ti_pending_preedit;
    bool                              ti_pending_commit;
    char                              ti_preedit_pend[UI_IME_BUF_CAP];
    uint32_t                          ti_preedit_pend_len;
    int32_t                           ti_preedit_pend_begin;
    int32_t                           ti_preedit_pend_end;
    char                              ti_commit_pend[UI_TI_COMMIT_CAP];
    uint32_t                          ti_commit_pend_len;
    uint32_t                          ti_del_before; // bytes
    uint32_t                          ti_del_after;
    bool                              ti_focus;    // the compositor lets this surface use ti
    bool                              ti_on;         // enabled and committed
    uint32_t                          ti_commits;    // what `done` counts
    uint32_t                          ti_on_commit;  // ti_commits when it was last enabled
    UiImeCursor                       ti_want;       // the app's cursor, sent once ti_focus
    int32_t                           ti_rect[4];    // as last sent, surface-local
    char                              ti_tail[64];   // the end of the last commit, while it is what the caret follows
    uint32_t                          ti_tail_len;
#endif
    struct wl_callback   *frame_cb;
    bool                  frame_skipped;
    bool                  configured;
    int32_t               pending_w, pending_h;
    bool                  pending_full;
    bool                  acked_full; // the last acked configure was fullscreen
    uint32_t              pending_state, state; // UI_DISPLAY_WINDOW_* without the decorations
    uint32_t              deco_mode;  // as the compositor last said; 0 when it has not
    bool                  told_live; // the next resize has news in it: a scale or a state
    uint32_t              press_serial;
    struct UiPrimary     *primary; // primary_linux.h; NULL without the protocol
    bool                  has_shadow; // asked for
    struct UiFrame       *frame; // frame_linux.h; NULL without the globals it takes
    float                 corner_pt; // the radius asked for
    uint32_t              frame_edge; // the edge under a pointer that is over the shadow, or 0
    uint32_t              dressed_w, dressed_h; // what the opaque region and the window geometry are set for
    int32_t               dressed_cut;
    float                 see_through; // how much the window's own ground lets through, 0 to 1
    bool                  wants_blur;
    bool                  wants_argb; // X11: whether it is to have a window that can be see-through
    struct UiBlur        *blur; // blur_linux.h; NULL without a protocol for it
    // Where in the surface a layer surface's content is, for the blur behind it: its offset, and the round corners from the top
    // left clockwise, a bit for each.
    struct { int32_t x, y; float radius; uint32_t round; } shape;
    uint32_t              edge_cursor; // xdg_toplevel resize edge whose cursor to show, or 0
    double                ptr_x, ptr_y;
    // What wl_pointer has said about scrolling since its last frame, across ([1]) and down ([0]).
    struct {
        bool    fine;     // fingers or a button held down, not a wheel
        bool    fingers;
        bool    moved;
        bool    stopped;
        double  by[2];    // surface-local
        int32_t notch[2]; // 120 a wheel notch
    } axis;
    bool                  axis_gesture; // fingers are down and have scrolled
    double                axis_rest[2]; // less than a sixteenth of a point, not reported yet

    // Keyboard: xkbcommon state, and key repeat on Wayland (X11 repeats on its own).
    struct xkb_context   *xkb_ctx;
    struct xkb_keymap    *xkb_map;
    struct xkb_state     *xkb_st;
    struct xkb_compose_state *compose; // NULL without a Compose table: keys then type as they are
    bool                  compose_held; // the last key went into a sequence, so its repeats type nothing
    int32_t               rep_rate;
    int32_t               rep_delay_ms;
    bool                  rep_active;
    uint32_t              rep_key;
    uint64_t              rep_next_ns;

    // X11
    xcb_colormap_t    x11_argb_colormap;
    xcb_connection_t *xcb;
    xcb_window_t      xwin;
    xcb_window_t      xroot;
    // The window with the desktop's XSETTINGS, and the property they are in.
    xcb_window_t      x11_settings;
    xcb_atom_t        x11_settings_prop;
    bool              x11_positioned;
    uint16_t          xscr_w, xscr_h;
    xcb_atom_t        wm_protocols, wm_delete, net_state, net_full, net_above, net_workarea;
    uint32_t          x11_last_rel_time;
    uint8_t           x11_last_rel_detail;
    bool              x11_has_rel;
    // Latched by X11 expose/map and Wayland frame_done on skipped frames; drained as EV_RESIZE
    // with the current dimensions.
    bool              repaint_pending;
    // Zero until a full poll leaves the repaint behind, then one more than the inbox events ahead of it.
    uint32_t          repaint_turn; // guarded by mu
    bool              x11_has_xkb;
    bool              x11_mods_valid;
    bool              x11_mods_dirty;
    bool              x11_lock_map_empty;
    bool              x11_xkb_shifted_caps_only;
    uint8_t           x11_xkb_ev;
    uint8_t           x11_xkb_core_dev;
    xcb_atom_t        xkb_rules_names;
    xcb_keysym_t     *x11_syms;
    uint8_t           x11_min_kc;
    uint8_t           x11_max_kc;
    uint8_t           x11_syms_per_kc;
    uint8_t           x11_mod_num_lock;
    uint8_t           x11_mod_mode_switch;
    uint8_t           x11_mod_level3;
    uint8_t           x11_mod_level5;
    uint8_t           x11_mod_preserve;
    uint8_t           x11_lock_mode;
    uint8_t           x11_xkb_mod_num;
    uint8_t           x11_xkb_mod_level3;
    uint8_t           x11_xkb_mod_level5;
    uint64_t          x11_mod_kc_bits[4];
    char             *x11_xkb_names;
    uint16_t          x11_xkb_names_len;
    xcb_font_t        x11_cursor_font;
    bool              x11_cursor_font_failed;
    xcb_cursor_t      x11_cursors[UI_CURSOR_HIDDEN + 1u];

    pthread_mutex_t mu;
    bool            mu_init;
    int             wake_fds[2];
    bool            fd_waiting; // guarded by g_fd_mu
    bool            fd_first;
    uint32_t        fd_next;
    UiShellCore     core;
    HostEvent inbox[INBOX_CAP];
    uint32_t  head, tail;
    bool      quit_pending;
    uint32_t  quit_pending_mods;
    uint64_t  quit_pending_ns;
    LinuxPosts posts;
#if UI_LINUX_HAS_ATSPI && UI_LINUX_A11Y_ENABLED
    UiLinuxA11y *a11y;
#endif
#if UI_LINUX_HAS_TEXT_INPUT
    char         ime_preedit[UI_IME_BUF_CAP];
    uint32_t     ime_preedit_len;
    UiImeCommitQueue ime_commits;
#endif

    bool      theme_light;

    // Reusable per-shell scratch buffers for lowering IconRun entries into TextRuns.
    TextRun  *icon_runs;
    size_t    icon_runs_cap;
    uint8_t  *icon_text;
    size_t    icon_text_cap;
    ClipRect *icon_clips;
    size_t    icon_clips_cap;

    // Headless telemetry: frames by kind, and GPU submit samples (microseconds).
    uint32_t  paint_n, relayout_n, rebuild_n;
    uint64_t  gpu_us[BENCH_MAX];
    uint32_t  gpu_n;
    uint32_t  last_quads, last_runs, last_strokes, last_images;
} LinuxShell;

static inline void ui_linux_scrub(uint8_t *buf, size_t len) {
    if (!buf || len == 0u) return;
    volatile uint8_t *p = (volatile uint8_t *)buf;
    for (size_t i = 0u; i < len; i++) p[i] = 0u;
}

// Core dispatcher helpers (shell_linux.c).
UI_LINUX_INTERNAL uint64_t mono_ns(void);
#if UI_LINUX_HAS_TEXT_INPUT
UI_LINUX_INTERNAL bool     ui_linux_push_locked(LinuxShell *s, HostEvent ev);
#endif
UI_LINUX_INTERNAL void     ui_linux_push(LinuxShell *s, HostEvent ev);
UI_LINUX_INTERNAL void     ui_linux_request_repaint(LinuxShell *s);
UI_LINUX_INTERNAL int      ui_linux_poll_fds(LinuxShell *s, uint64_t host, struct pollfd *display, int timeout);
UI_LINUX_INTERNAL void     drain_wake(LinuxShell *s);
UI_LINUX_INTERNAL void     set_focus(LinuxShell *s, bool on);
UI_LINUX_INTERNAL int32_t  clamp_fp16(double v);
UI_LINUX_INTERNAL void     push_point(LinuxShell *s, uint32_t kind, uint32_t mods, double x_pt, double y_pt);
UI_LINUX_INTERNAL float    ui_scale_of(const LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_window_control(LinuxShell *s, uint32_t op, int32_t a, int32_t b);
UI_LINUX_INTERNAL uint64_t wayland_zoom(LinuxShell *s, float next);
UI_LINUX_INTERNAL void wayland_dress(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_see_through(const LinuxShell *s);
UI_LINUX_INTERNAL uint64_t x11_see_through(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_primary_read(LinuxShell *s, uint8_t *out, uint64_t cap);
UI_LINUX_INTERNAL uint64_t wayland_offered_image(LinuxShell *s, bool dropped, int32_t *fd);
UI_LINUX_INTERNAL uint64_t wayland_offered_text(LinuxShell *s, uint32_t what, uint8_t *out, uint64_t cap);
UI_LINUX_INTERNAL void     wayland_drag_answer(LinuxShell *s, uint32_t answer);
UI_LINUX_INTERNAL uint64_t wayland_drag_start(LinuxShell *s, const DragOffer *offer);
UI_LINUX_INTERNAL void     wayland_drag_end(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_card_show(LinuxShell *s, const DragOffer *look);
UI_LINUX_INTERNAL void     wayland_card_place(LinuxShell *s, float x, float y);
UI_LINUX_INTERNAL uint64_t wayland_tells_end(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_primary_write(LinuxShell *s, const uint8_t *text, size_t len);
UI_LINUX_INTERNAL uint64_t wayland_activate(LinuxShell *s, const uint8_t *token, size_t len);
UI_LINUX_INTERNAL uint64_t wayland_activation_token(LinuxShell *s, uint8_t *out, uint64_t cap);
UI_LINUX_INTERNAL float    effective_scale(const LinuxShell *s);
UI_LINUX_INTERNAL void     ui_linux_wayland_gpu_dims(LinuxShell *s, float es, uint32_t *gw_out, uint32_t *gh_out, float *es_out);
UI_LINUX_INTERNAL void     resize_gpu_for_shell(LinuxShell *s);
UI_LINUX_INTERNAL void     set_size(LinuxShell *s, uint32_t w, uint32_t h);
UI_LINUX_INTERNAL void     push_size(LinuxShell *s);
UI_LINUX_INTERNAL void     shell_die(LinuxShell *s);
UI_LINUX_INTERNAL uint32_t xkb_mods(struct xkb_state *st);
UI_LINUX_INTERNAL void     compose_reset(LinuxShell *s);
UI_LINUX_INTERNAL void     key_down(LinuxShell *s, uint32_t key);
UI_LINUX_INTERNAL void     key_down_sym_repeat(LinuxShell *s, xkb_keysym_t sym, uint32_t text_ch, bool is_repeat);
UI_LINUX_INTERNAL void     key_down_repeat(LinuxShell *s, uint32_t key, bool is_repeat);
#if UI_LINUX_HAS_TEXT_INPUT
UI_LINUX_INTERNAL void     ui_linux_ime_queue_commit_locked(LinuxShell *s, const uint8_t *bytes, uint32_t len, bool composed, uint64_t ts);
#endif

// Wayland backend (wayland_linux.c).
UI_LINUX_INTERNAL void     sync_wayland_min_size(LinuxShell *s);
UI_LINUX_INTERNAL void     teardown_wayland(LinuxShell *s);
UI_LINUX_INTERNAL bool     open_wayland(LinuxShell *s);
UI_LINUX_INTERNAL bool     wayland_wait(LinuxShell *s, uint64_t host, int timeout);
UI_LINUX_INTERNAL void     wayland_dispatch_pending(LinuxShell *s);
UI_LINUX_INTERNAL void     wayland_request_frame(LinuxShell *s);
UI_LINUX_INTERNAL void     wayland_drop_frame(LinuxShell *s);
UI_LINUX_INTERNAL bool     wayland_frame_ready(LinuxShell *s);
UI_LINUX_INTERNAL bool     wayland_resize_exact(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_set_visible(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_toggle_fullscreen(LinuxShell *s);
UI_LINUX_INTERNAL void     wayland_set_title(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t wayland_set_cursor(LinuxShell *s, uint32_t kind);
UI_LINUX_INTERNAL uint64_t fill_wayland_display(const LinuxShell *s, UiDisplayMetrics *out);
#if UI_LINUX_HAS_TEXT_INPUT
UI_LINUX_INTERNAL uint64_t wayland_sync_ime_cursor(LinuxShell *s, UiImeCursor next);
#endif

// X11/XCB backend (x11_linux.c).
UI_LINUX_INTERNAL void     configure_x11_window_size(LinuxShell *s);
UI_LINUX_INTERNAL bool     x11_panel_origin(LinuxShell *s, float *xy);
UI_LINUX_INTERNAL bool     x11_set_panel_origin(LinuxShell *s, float x, float y);
UI_LINUX_INTERNAL void     sync_x11_min_size(LinuxShell *s);
UI_LINUX_INTERNAL bool     open_x11(LinuxShell *s);
UI_LINUX_INTERNAL void     teardown_x11(LinuxShell *s);
UI_LINUX_INTERNAL void     pump_x11(LinuxShell *s);
UI_LINUX_INTERNAL void     x11_wait(LinuxShell *s, uint64_t host, int timeout);
UI_LINUX_INTERNAL void     x11_set_visible(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t x11_set_window_level(LinuxShell *s, uint64_t level);
UI_LINUX_INTERNAL uint64_t x11_toggle_fullscreen(LinuxShell *s);
UI_LINUX_INTERNAL void     x11_set_title(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t x11_set_cursor(LinuxShell *s, uint32_t kind);
UI_LINUX_INTERNAL uint64_t fill_x11_display(LinuxShell *s, bool at_pointer, UiDisplayMetrics *out);
UI_LINUX_INTERNAL uint64_t x11_primary_read(LinuxShell *s, uint8_t *out, uint64_t cap);
UI_LINUX_INTERNAL uint64_t x11_primary_write(LinuxShell *s, const uint8_t *text, size_t len);
UI_LINUX_INTERNAL uint64_t x11_offered_image(LinuxShell *s, bool dropped, int32_t *fd);
UI_LINUX_INTERNAL uint64_t x11_offered_text(LinuxShell *s, uint32_t what, uint8_t *out, uint64_t cap);
UI_LINUX_INTERNAL void     x11_drag_answer(LinuxShell *s, uint32_t answer);
UI_LINUX_INTERNAL uint64_t x11_drag_start(LinuxShell *s, const DragOffer *offer);
UI_LINUX_INTERNAL void     x11_drag_end(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t x11_card_show(LinuxShell *s, const DragOffer *look);
UI_LINUX_INTERNAL void     x11_card_place(LinuxShell *s, float x, float y);
UI_LINUX_INTERNAL uint64_t x11_activate(LinuxShell *s);
UI_LINUX_INTERNAL uint64_t x11_window_control(LinuxShell *s, uint32_t op, int32_t a, int32_t b);
UI_LINUX_INTERNAL uint64_t x11_zoom(LinuxShell *s, float next);

#endif // UI_LINUX_HAS_SHELL
