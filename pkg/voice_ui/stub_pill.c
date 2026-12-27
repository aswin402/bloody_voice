// Cross-platform fallback stub for non-Linux targets (Linux uses gtk_pill.c).

#include <stdint.h>
#include <stddef.h>
#include <string.h>

int32_t bv_pill_open(void) {
    return -1;
}

void bv_pill_set_appearance(
    int32_t theme_code,
    int32_t size_code,
    int32_t opacity_pct,
    int32_t wave_style_code,
    int32_t always_on_top
) {
    (void)theme_code; (void)size_code; (void)opacity_pct; (void)wave_style_code; (void)always_on_top;
}

void bv_pill_set_state(
    int32_t phase_code,
    int32_t offline,
    int32_t cursor_ready,
    int32_t dictation_style_code,
    int32_t rms_level,
    uint64_t elapsed_ms,
    uint64_t wpm,
    const uint8_t *bars_ptr,
    int32_t bars_len,
    const char *model_cstr,
    const char *cleaner_cstr,
    const char *cursor_cstr,
    const char *preview_cstr
) {
    (void)phase_code; (void)offline; (void)cursor_ready; (void)dictation_style_code; (void)rms_level;
    (void)elapsed_ms; (void)wpm; (void)bars_ptr; (void)bars_len;
    (void)model_cstr; (void)cleaner_cstr; (void)cursor_cstr; (void)preview_cstr;
}

void bv_pill_set_models(const char *models_newline_cstr) {
    (void)models_newline_cstr;
}

void bv_pill_set_visible(int32_t visible) {
    (void)visible;
}

int32_t bv_pill_step(void) {
    return 1;
}

int32_t bv_pill_take_command(uint8_t *buf, size_t len) {
    const char *q = "quit";
    size_t n = 4;
    if (buf && len >= n) {
        memcpy(buf, q, n);
        return (int32_t)n;
    }
    return 0;
}

void bv_pill_close(void) {}

int32_t bv_portal_start_async(const char *saved_token_cstr) {
    (void)saved_token_cstr;
    return -1;
}

int32_t bv_portal_poll(void) {
    return -1;
}

int32_t bv_portal_take_token(uint8_t *buf, size_t len) {
    (void)buf; (void)len;
    return 0;
}

int32_t bv_portal_type_utf8(const char *utf8_cstr) {
    (void)utf8_cstr;
    return -1;
}

int32_t bv_portal_send_paste(int32_t is_terminal) {
    (void)is_terminal;
    return -1;
}

void bv_portal_close(void) {}

int32_t bv_ibus_connect(const char *addr_cstr) { (void)addr_cstr; return -1; }
int32_t bv_ibus_activate(void) { return -1; }
int32_t bv_ibus_is_focused(void) { return 0; }
int32_t bv_ibus_set_preedit(const char *utf8_cstr) { (void)utf8_cstr; return -1; }
int32_t bv_ibus_commit_text(const char *utf8_cstr) { (void)utf8_cstr; return -1; }
int32_t bv_ibus_deactivate(void) { return 0; }
int32_t bv_ibus_poll(void) { return -1; }
void bv_ibus_close(void) {}

int32_t bv_uinput_open(void) { return -1; }
int32_t bv_uinput_write_events(const uint8_t *bytes, size_t len) { (void)bytes; (void)len; return -1; }
void bv_uinput_close(void) {}

#ifndef _WIN32
int32_t bv_tray_open(void) { return -1; }
void bv_tray_set_state(int32_t active, int32_t phase_code, int32_t style_code, int32_t pill_visible, const char *model_cstr) {
    (void)active; (void)phase_code; (void)style_code; (void)pill_visible; (void)model_cstr;
}
int32_t bv_tray_step(void) { return 0; }
int32_t bv_tray_take_command(uint8_t *buf, size_t len) { (void)buf; (void)len; return 0; }
void bv_tray_close(void) {}
#endif
