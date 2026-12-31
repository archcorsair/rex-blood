// The optional WaylandHost extension remains callable on other desktop hosts
// and on Linux builds without the desktop development headers.
#include <stdint.h>
#ifdef __linux__
#include "ui_linux.h"
#endif

#ifndef __linux__
uint64_t blood_linux_draws_in_software(void) { return 0; }
uint64_t blood_linux_fixed_fonts(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
#endif

#if !defined(UI_LINUX_HAS_SHELL) || !UI_LINUX_HAS_SHELL
void blood_linux_stage_layer(const void *request, uint64_t count) {
    (void)request; (void)count;
}
uint64_t blood_linux_layer_active(uint64_t handle) {
    (void)handle;
    return 0;
}
void blood_linux_window_defaults(const uint8_t *app_id, uint64_t len, uint64_t flags) {
    (void)app_id; (void)len; (void)flags;
}
uint64_t blood_linux_window_control(uint64_t host, uint32_t op, int32_t a, int32_t b) {
    (void)host; (void)op; (void)a; (void)b;
    return 0;
}
uint64_t blood_linux_window_activate(uint64_t host, const uint8_t *token, uint64_t len) {
    (void)host; (void)token; (void)len;
    return 0;
}
uint64_t blood_linux_window_activation_token(uint64_t host, uint8_t *out, uint64_t cap) {
    (void)host; (void)out; (void)cap;
    return 0;
}
uint64_t blood_linux_primary_read(uint64_t host, uint8_t *out, uint64_t cap) {
    (void)host; (void)out; (void)cap;
    return 0;
}
uint64_t blood_linux_offered_image(uint64_t host, uint32_t dropped, int32_t *fd, uint64_t count) {
    (void)host; (void)dropped; (void)fd; (void)count;
    return 0;
}
uint64_t blood_linux_offered_text(uint64_t host, uint32_t what, uint8_t *out, uint64_t cap) {
    (void)host; (void)what; (void)out; (void)cap;
    return 0;
}
void blood_linux_drag_answer(uint64_t host, uint32_t answer) {
    (void)host; (void)answer;
}
uint64_t blood_linux_drag_start(uint64_t host, const uint8_t *files, uint64_t files_len, const uint8_t *text, uint64_t text_len,
                                const uint8_t *label, uint64_t label_len, uint32_t face, uint32_t paper, uint32_t edge, uint32_t ink, uint32_t own) {
    (void)host; (void)files; (void)files_len; (void)text; (void)text_len; (void)label; (void)label_len;
    (void)face; (void)paper; (void)edge; (void)ink; (void)own;
    return 0;
}
uint64_t blood_linux_card_show(uint64_t host, const uint8_t *label, uint64_t label_len, const uint8_t *note, uint64_t note_len,
                               uint32_t face, uint32_t paper, uint32_t edge, uint32_t ink, uint32_t faint) {
    (void)host; (void)label; (void)label_len; (void)note; (void)note_len;
    (void)face; (void)paper; (void)edge; (void)ink; (void)faint;
    return 0;
}
void blood_linux_drag_end(uint64_t host) {
    (void)host;
}
uint64_t blood_linux_primary_write(uint64_t host, const uint8_t *text, uint64_t len) {
    (void)host; (void)text; (void)len;
    return 0;
}
#endif
