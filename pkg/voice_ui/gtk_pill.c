// Ultra-minimal native GTK3 + Cairo floating pill UI for bloody-voice.
// Matches clean capsule aesthetic: symmetrical 7-bar diamond waveform | action circle (record/stop) | dropdown chevron.
// All IPC, JSON decoding, ASR/SLM switching, realtime streaming, and config persistence live in pure Blood.

#include <gtk/gtk.h>
#include <cairo.h>
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#define NUM_BARS 14
#define SHADOW_PAD 12.0
#define CMD_RING_CAP 8

#define BV_PHASE_IDLE         0
#define BV_PHASE_LISTENING    1
#define BV_PHASE_TRANSCRIBING 2
#define BV_PHASE_DONE         3
#define BV_PHASE_OFFLINE      4

#define BV_THEME_NOIR         0
#define BV_THEME_GLASS        1
#define BV_THEME_SNOW         2
#define BV_THEME_CRIMSON      3

#define BV_SIZE_SMALL         0
#define BV_SIZE_MEDIUM        1
#define BV_SIZE_LARGE         2

#define BV_WAVE_DIAMOND       0
#define BV_WAVE_WIDE          1
#define BV_WAVE_DOTS          2

#define BV_STYLE_RECORD       0
#define BV_STYLE_REALTIME     1

#define HOVER_NONE            0
#define HOVER_LEFT            1
#define HOVER_BUTTON          2
#define HOVER_CHEVRON         3

typedef struct {
    GtkWidget *window;
    GtkWidget *canvas;
    GtkWidget *active_menu;
    GtkCssProvider *css_provider;
    GdkCursor *cur_pointer;
    GdkCursor *cur_grab;
    GdkCursor *cur_default;
    int opened;
    int alive;
    int visible;
    int dirty;
    int menu_open;
    int64_t last_tick_us;

    int hover_zone;
    int button_down;
    int dragging;
    int press_zone;
    double press_x;
    double press_y;
    double press_root_x;
    double press_root_y;
    guint32 press_time;

    // Live daemon state
    int phase;
    int offline;
    int cursor_ready;
    int dictation_style;
    int rms_level;
    uint64_t elapsed_ms;
    uint64_t wpm;
    double target_bars[NUM_BARS];
    double smooth_bars[NUM_BARS];
    double anim_t;

    // Customizable UI appearance
    int theme;
    int size_code;
    int opacity_pct;
    int wave_style;
    int always_on_top;

    // Dynamic canvas geometry (updated live on size change)
    int win_w;
    int win_h;
    double pill_w;
    double pill_h;

    char model_label[96];
    char cleaner_label[96];
    char cursor_label[64];
    char preview_text[256];
    char models_menu[2048];

    char cmd_ring[CMD_RING_CAP][160];
    int cmd_head;
    int cmd_tail;
    int cmd_count;
} PillCtx;

static PillCtx g_pill;

static void compute_geometry(int size_code, int *out_win_w, int *out_win_h, double *out_pw, double *out_ph) {
    if (size_code == BV_SIZE_SMALL) {
        *out_pw = 152.0;
        *out_ph = 44.0;
    } else if (size_code == BV_SIZE_LARGE) {
        *out_pw = 204.0;
        *out_ph = 58.0;
    } else {
        *out_pw = 174.0;
        *out_ph = 50.0;
    }
    *out_win_w = (int)(*out_pw + SHADOW_PAD * 2.0);
    *out_win_h = (int)(*out_ph + SHADOW_PAD * 2.0);
}

static void apply_menu_css(int theme) {
    if (g_pill.css_provider == NULL) {
        g_pill.css_provider = gtk_css_provider_new();
        GdkScreen *screen = gdk_screen_get_default();
        if (screen != NULL) {
            gtk_style_context_add_provider_for_screen(
                screen,
                GTK_STYLE_PROVIDER(g_pill.css_provider),
                GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
            );
        }
    }

    const char *css_dark =
        "menu, .menu, .context-menu {"
        "  background-color: #111114;"
        "  border: 1px solid rgba(255, 255, 255, 0.13);"
        "  border-radius: 12px;"
        "  padding: 6px 5px;"
        "  color: #f4f4f6;"
        "  font-family: Sans;"
        "  font-size: 12.5px;"
        "}"
        "menu menuitem {"
        "  padding: 6px 12px;"
        "  border-radius: 7px;"
        "  color: #ececf0;"
        "  background-color: transparent;"
        "}"
        "menu menuitem:hover {"
        "  background-color: rgba(255, 255, 255, 0.11);"
        "  color: #ffffff;"
        "}"
        "menu menuitem:disabled {"
        "  color: rgba(200, 205, 215, 0.55);"
        "}"
        "menu separator {"
        "  background-color: rgba(255, 255, 255, 0.10);"
        "  margin: 4px 8px;"
        "  min-height: 1px;"
        "}";

    const char *css_light =
        "menu, .menu, .context-menu {"
        "  background-color: #fbfbfc;"
        "  border: 1px solid rgba(0, 0, 0, 0.12);"
        "  border-radius: 12px;"
        "  padding: 6px 5px;"
        "  color: #141418;"
        "  font-family: Sans;"
        "  font-size: 12.5px;"
        "}"
        "menu menuitem {"
        "  padding: 6px 12px;"
        "  border-radius: 7px;"
        "  color: #18181c;"
        "  background-color: transparent;"
        "}"
        "menu menuitem:hover {"
        "  background-color: rgba(0, 0, 0, 0.07);"
        "  color: #000000;"
        "}"
        "menu menuitem:disabled {"
        "  color: rgba(24, 24, 28, 0.48);"
        "}"
        "menu separator {"
        "  background-color: rgba(0, 0, 0, 0.08);"
        "  margin: 4px 8px;"
        "  min-height: 1px;"
        "}";

    const char *css = (theme == BV_THEME_SNOW) ? css_light : css_dark;
    gtk_css_provider_load_from_data(g_pill.css_provider, css, -1, NULL);
}

static void queue_cmd(const char *cmd) {
    if (!cmd || !cmd[0]) return;
    if (g_pill.cmd_count >= CMD_RING_CAP) {
        // Drop oldest queued command if ring is full.
        g_pill.cmd_head = (g_pill.cmd_head + 1) % CMD_RING_CAP;
        g_pill.cmd_count--;
    }
    strncpy(g_pill.cmd_ring[g_pill.cmd_tail], cmd, sizeof(g_pill.cmd_ring[0]) - 1);
    g_pill.cmd_ring[g_pill.cmd_tail][sizeof(g_pill.cmd_ring[0]) - 1] = '\0';
    g_pill.cmd_tail = (g_pill.cmd_tail + 1) % CMD_RING_CAP;
    g_pill.cmd_count++;
}

static void cairo_rounded_rect(cairo_t *cr, double x, double y, double w, double h, double r) {
    double pi = 3.14159265358979323846;
    if (r > h * 0.5) r = h * 0.5;
    if (r > w * 0.5) r = w * 0.5;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -pi * 0.5, 0.0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0.0, pi * 0.5);
    cairo_arc(cr, x + r, y + h - r, r, pi * 0.5, pi);
    cairo_arc(cr, x + r, y + r, r, pi, pi * 1.5);
    cairo_close_path(cr);
}

static int hit_test_zone(double x, double y) {
    double px = SHADOW_PAD;
    double py = SHADOW_PAD;
    double pw = g_pill.pill_w;
    double ph = g_pill.pill_h;
    if (x < px - 2.0 || x > px + pw + 2.0 || y < py - 2.0 || y > py + ph + 2.0) {
        return HOVER_NONE;
    }
    double div_x = px + pw * 0.51;
    double chev_split_x = px + pw * 0.79;
    if (x >= chev_split_x) {
        return HOVER_CHEVRON;
    }
    if (x >= div_x) {
        return HOVER_BUTTON;
    }
    return HOVER_LEFT;
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    (void)widget;
    (void)data;

    // 1. Clear full transparent RGBA surface.
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    cairo_restore(cr);

    double px = SHADOW_PAD;
    double py = SHADOW_PAD;
    double pw = g_pill.pill_w;
    double ph = g_pill.pill_h;
    double pr = ph * 0.5;
    double cy = py + ph * 0.5;
    double scale = ph / 50.0;
    double pi = 3.14159265358979323846;

    int is_light = (g_pill.theme == BV_THEME_SNOW);
    int is_crimson = (g_pill.theme == BV_THEME_CRIMSON);
    int is_glass = (g_pill.theme == BV_THEME_GLASS);
    double alpha_mul = (double)g_pill.opacity_pct / 100.0;
    if (alpha_mul < 0.65) alpha_mul = 0.65;
    if (alpha_mul > 1.0) alpha_mul = 1.0;

    // Foreground RGB (pure crisp white on dark pills, jet black on snow light).
    double fg_r = is_light ? 0.07 : 1.0;
    double fg_g = is_light ? 0.07 : 1.0;
    double fg_b = is_light ? 0.09 : 1.0;

    // Accent RGB for active waveform/state when crimson theme is active.
    double wf_r = (is_crimson && g_pill.phase == BV_PHASE_LISTENING) ? 0.96 : fg_r;
    double wf_g = (is_crimson && g_pill.phase == BV_PHASE_LISTENING) ? 0.25 : fg_g;
    double wf_b = (is_crimson && g_pill.phase == BV_PHASE_LISTENING) ? 0.37 : fg_b;

    // 2. Soft diffused drop shadow (matches the floating paper-card elevation in Image 2).
    for (int i = 4; i >= 1; i--) {
        double spread = (double)i * 2.0;
        double yoff = 2.0 + (double)i * 1.4;
        double sh_a = (is_light ? 0.045 : 0.055) * (double)(5 - i) * 0.68;
        cairo_rounded_rect(cr, px - spread * 0.45, py + yoff - spread * 0.25, pw + spread * 0.9, ph + spread * 0.5, pr + spread * 0.45);
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, sh_a);
        cairo_fill(cr);
    }

    // 3. Pill surface fill.
    cairo_rounded_rect(cr, px, py, pw, ph, pr);
    if (is_light) {
        cairo_pattern_t *bg = cairo_pattern_create_linear(px, py, px, py + ph);
        cairo_pattern_add_color_stop_rgba(bg, 0.0, 0.995, 0.995, 0.998, alpha_mul);
        cairo_pattern_add_color_stop_rgba(bg, 1.0, 0.960, 0.962, 0.972, alpha_mul);
        cairo_set_source(cr, bg);
        cairo_fill(cr);
        cairo_pattern_destroy(bg);
    } else if (is_glass) {
        cairo_pattern_t *bg = cairo_pattern_create_linear(px, py, px, py + ph);
        cairo_pattern_add_color_stop_rgba(bg, 0.0, 0.095, 0.115, 0.165, alpha_mul * 0.92);
        cairo_pattern_add_color_stop_rgba(bg, 1.0, 0.050, 0.062, 0.095, alpha_mul * 0.96);
        cairo_set_source(cr, bg);
        cairo_fill(cr);
        cairo_pattern_destroy(bg);
    } else {
        // Pure matte jet black (#0A0A0C) — exact match to Image 2!
        cairo_set_source_rgba(cr, 0.042, 0.042, 0.048, alpha_mul);
        cairo_fill(cr);
    }

    // Subtle crisp capsule border so the black pill reads cleanly over both dark and light windows.
    cairo_rounded_rect(cr, px + 0.5, py + 0.5, pw - 1.0, ph - 1.0, pr - 0.5);
    cairo_set_line_width(cr, 1.0);
    if (g_pill.phase == BV_PHASE_LISTENING && is_crimson) {
        cairo_set_source_rgba(cr, 0.96, 0.25, 0.37, 0.65);
    } else if (g_pill.phase == BV_PHASE_DONE) {
        cairo_set_source_rgba(cr, 0.22, 0.82, 0.45, 0.55);
    } else if (is_light) {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, g_pill.hover_zone != HOVER_NONE ? 0.18 : 0.10);
    } else {
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, g_pill.hover_zone != HOVER_NONE ? 0.16 : 0.08);
    }
    cairo_stroke(cr);

    // 4. Left Half: True Real-Time Voice-Synced Symmetrical Waveform (ZERO fake sine wave!).
    double wave_cx = px + pw * 0.255;

    if (g_pill.wave_style == BV_WAVE_DOTS) {
        // 5 clean floating dots synced 1:1 to live voice spectrum (0..100).
        int n_dots = 5;
        double spacing = 8.2 * scale;
        double start_x = wave_cx - ((double)(n_dots - 1) * spacing) * 0.5;
        for (int i = 0; i < n_dots; i++) {
            double bx = start_x + (double)i * spacing;
            double rad = 2.1 * scale;
            double dy = 0.0;
            double a = (g_pill.phase == BV_PHASE_OFFLINE) ? 0.35 : 0.94;
            if (g_pill.phase == BV_PHASE_LISTENING) {
                double norm = g_pill.smooth_bars[i + 1] / 100.0;
                rad = (1.9 + norm * 3.0) * scale;
            } else if (g_pill.phase == BV_PHASE_TRANSCRIBING) {
                dy = sin(g_pill.anim_t * 3.4 - (double)i * 0.75) * 3.6 * scale;
            }
            cairo_arc(cr, bx, cy + dy, rad, 0.0, 2.0 * pi);
            cairo_set_source_rgba(cr, wf_r, wf_g, wf_b, a);
            cairo_fill(cr);
        }
    } else if (g_pill.wave_style == BV_WAVE_WIDE) {
        // 11-bar studio symmetrical waveform synced 1:1 to live 7-band voice spectrum (0..100).
        static const double env11[11] = { 0.16, 0.28, 0.44, 0.62, 0.82, 1.00, 0.82, 0.62, 0.44, 0.28, 0.16 };
        static const int map11[11]    = { 0,    0,    1,    2,    2,    3,    4,    4,    5,    6,    6 };
        double bar_w = 2.2 * scale;
        double step = 4.6 * scale;
        double start_x = wave_cx - (5.0 * step);
        double max_h = ph * 0.66;
        for (int i = 0; i < 11; i++) {
            double bx = start_x + (double)i * step - bar_w * 0.5;
            double h;
            double a = (g_pill.phase == BV_PHASE_OFFLINE) ? 0.35 : 0.96;
            if (g_pill.phase == BV_PHASE_LISTENING) {
                double norm = g_pill.smooth_bars[map11[i]] / 100.0;
                h = bar_w + norm * env11[i] * (max_h - bar_w);
                if (h < bar_w) h = bar_w;
                if (h > ph * 0.70) h = ph * 0.70;
            } else if (g_pill.phase == BV_PHASE_TRANSCRIBING) {
                double wave = 0.45 + 0.55 * (0.5 + 0.5 * sin(g_pill.anim_t * 3.4 - (double)i * 0.55));
                h = env11[i] * ph * 0.56 * wave;
                if (h < bar_w) h = bar_w;
            } else {
                h = env11[i] * ph * 0.52;
                if (h < bar_w) h = bar_w;
                if (g_pill.phase == BV_PHASE_IDLE) a = (g_pill.hover_zone == HOVER_LEFT) ? 1.0 : 0.88;
            }
            cairo_rounded_rect(cr, bx, cy - h * 0.5, bar_w, h, bar_w * 0.5);
            cairo_set_source_rgba(cr, wf_r, wf_g, wf_b, a);
            cairo_fill(cr);
        }
    } else {
        // Default: Exact Image 2 symmetrical 7-bar diamond waveform (• | || | •).
        // While listening: 100% driven by real live voice spectrum (0..100), completely still when silent!
        static const double env7[7] = { 0.22, 0.48, 0.76, 1.00, 0.76, 0.48, 0.22 };
        static const double idle7[7] = { 0.11, 0.36, 0.68, 1.00, 0.68, 0.36, 0.11 };
        double bar_w = 2.75 * scale;
        double step = 6.2 * scale;
        double start_x = wave_cx - (3.0 * step);
        double max_h = ph * 0.66;

        for (int i = 0; i < 7; i++) {
            double bx = start_x + (double)i * step - bar_w * 0.5;
            double h;
            double a = (g_pill.phase == BV_PHASE_OFFLINE) ? 0.35 : 0.98;
            if (g_pill.phase == BV_PHASE_LISTENING) {
                double norm = g_pill.smooth_bars[i] / 100.0;
                // Minimal resting dot when silent; rises strictly in real time with your voice!
                double rest_h = (i == 0 || i == 6) ? bar_w : (bar_w + idle7[i] * 2.2 * scale);
                h = rest_h + norm * env7[i] * (max_h - rest_h);
                if (h < bar_w) h = bar_w;
                if (h > ph * 0.72) h = ph * 0.72;
            } else if (g_pill.phase == BV_PHASE_TRANSCRIBING) {
                double shimmer = 0.45 + 0.55 * (0.5 + 0.5 * sin(g_pill.anim_t * 3.6 - (double)i * 0.72));
                h = idle7[i] * ph * 0.56 * (0.50 + 0.50 * shimmer);
                if (h < bar_w) h = bar_w;
                a = 0.55 + 0.45 * shimmer;
            } else {
                // Clean static Image 2 silhouette in idle/done!
                h = idle7[i] * ph * 0.56;
                if (h < bar_w) h = bar_w;
                if (g_pill.phase == BV_PHASE_IDLE) {
                    a = (g_pill.hover_zone == HOVER_LEFT) ? 1.0 : 0.92;
                }
            }
            cairo_rounded_rect(cr, bx, cy - h * 0.5, bar_w, h, bar_w * 0.5);
            cairo_set_source_rgba(cr, wf_r, wf_g, wf_b, a);
            cairo_fill(cr);
        }
    }

    // 5. Center vertical hairline divider (exact Image 2!).
    double div_x = px + pw * 0.51;
    cairo_move_to(cr, div_x, py + ph * 0.24);
    cairo_line_to(cr, div_x, py + ph * 0.76);
    cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, is_light ? 0.18 : 0.26);
    cairo_set_line_width(cr, 1.2 * scale);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_stroke(cr);

    // 6. Action Circle Button (Record / Stop — exact Image 2 right circle!).
    double btn_cx = px + pw * 0.675;
    double btn_r = ph * 0.295;

    // Subtle circular hover fill.
    if (g_pill.hover_zone == HOVER_BUTTON) {
        cairo_arc(cr, btn_cx, cy, btn_r, 0.0, 2.0 * pi);
        cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, is_light ? 0.08 : 0.12);
        cairo_fill(cr);
    }

    // Crisp outer ring.
    cairo_arc(cr, btn_cx, cy, btn_r, 0.0, 2.0 * pi);
    if (g_pill.phase == BV_PHASE_LISTENING && is_crimson) {
        cairo_set_source_rgba(cr, 0.96, 0.25, 0.37, 0.98);
    } else if (g_pill.phase == BV_PHASE_DONE) {
        cairo_set_source_rgba(cr, 0.22, 0.84, 0.48, 0.98);
    } else if (g_pill.phase == BV_PHASE_OFFLINE) {
        cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, 0.35);
    } else {
        cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, 0.95);
    }
    cairo_set_line_width(cr, 1.6 * scale);
    cairo_stroke(cr);

    // Inner button glyph.
    if (g_pill.phase == BV_PHASE_LISTENING) {
        // Solid crisp rounded square Stop icon — EXACT match to Image 2!
        double sq = btn_r * 0.72;
        cairo_rounded_rect(cr, btn_cx - sq * 0.5, cy - sq * 0.5, sq, sq, 2.3 * scale);
        if (is_crimson) {
            cairo_set_source_rgba(cr, 0.96, 0.25, 0.37, 1.0);
        } else {
            cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, 1.0);
        }
        cairo_fill(cr);
    } else if (g_pill.phase == BV_PHASE_TRANSCRIBING) {
        // Sleek spinning inner arc.
        double ang = g_pill.anim_t * 3.0;
        cairo_arc(cr, btn_cx, cy, btn_r * 0.45, ang, ang + pi * 1.3);
        cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, 0.95);
        cairo_set_line_width(cr, 1.9 * scale);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_stroke(cr);
    } else if (g_pill.phase == BV_PHASE_DONE) {
        // Crisp emerald checkmark.
        cairo_move_to(cr, btn_cx - 4.4 * scale, cy + 0.3 * scale);
        cairo_line_to(cr, btn_cx - 1.2 * scale, cy + 3.6 * scale);
        cairo_line_to(cr, btn_cx + 4.8 * scale, cy - 3.4 * scale);
        cairo_set_source_rgba(cr, 0.22, 0.84, 0.48, 1.0);
        cairo_set_line_width(cr, 2.0 * scale);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_stroke(cr);
    } else {
        // Idle: crisp minimal solid dot inside ring (turns warm coral on hover to invite recording).
        double dot_r = btn_r * 0.36;
        cairo_arc(cr, btn_cx, cy, dot_r, 0.0, 2.0 * pi);
        if (g_pill.phase == BV_PHASE_OFFLINE) {
            cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, 0.35);
        } else if (g_pill.hover_zone == HOVER_BUTTON || is_crimson) {
            cairo_set_source_rgba(cr, 0.96, 0.28, 0.38, 0.98);
        } else {
            cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, 0.95);
        }
        cairo_fill(cr);
    }

    // 7. Down Chevron Button (∨ — flips to ∧ while dropdown is open!).
    double chev_cx = px + pw * 0.878;
    if (g_pill.hover_zone == HOVER_CHEVRON || g_pill.menu_open) {
        cairo_arc(cr, chev_cx, cy, 11.0 * scale, 0.0, 2.0 * pi);
        cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, is_light ? 0.08 : 0.12);
        cairo_fill(cr);
    }
    double cw = 4.6 * scale;
    double ch = 2.6 * scale;
    if (g_pill.menu_open) {
        cairo_move_to(cr, chev_cx - cw, cy + ch);
        cairo_line_to(cr, chev_cx, cy - ch);
        cairo_line_to(cr, chev_cx + cw, cy + ch);
    } else {
        cairo_move_to(cr, chev_cx - cw, cy - ch);
        cairo_line_to(cr, chev_cx, cy + ch);
        cairo_line_to(cr, chev_cx + cw, cy - ch);
    }
    cairo_set_source_rgba(cr, fg_r, fg_g, fg_b, g_pill.hover_zone == HOVER_CHEVRON ? 1.0 : 0.90);
    cairo_set_line_width(cr, 1.85 * scale);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke(cr);

    return FALSE;
}

static void on_menu_cmd(GtkMenuItem *item, gpointer data) {
    (void)item;
    const char *cmd = (const char *)data;
    queue_cmd(cmd);
}

static gboolean destroy_menu_idle(gpointer data) {
    GtkWidget *menu = (GtkWidget *)data;
    if (g_pill.active_menu == menu) {
        g_pill.active_menu = NULL;
    }
    if (GTK_IS_WIDGET(menu)) {
        gtk_widget_destroy(menu);
    }
    return G_SOURCE_REMOVE;
}

static void on_menu_deactivate(GtkMenuShell *shell, gpointer data) {
    (void)data;
    g_pill.menu_open = 0;
    g_pill.dirty = 1;
    if (g_pill.canvas != NULL && g_pill.visible) {
        gtk_widget_queue_draw(g_pill.canvas);
    }
    // Destroy the popup GtkMenu on idle (after item "activate" signals fire) to prevent unbounded widget leaks!
    g_idle_add(destroy_menu_idle, shell);
}

static void append_cmd_item(GtkWidget *menu, const char *label, const char *cmd) {
    GtkWidget *mi = gtk_menu_item_new_with_label(label);
    char *owned = g_strdup(cmd);
    g_signal_connect_data(mi, "activate", G_CALLBACK(on_menu_cmd), owned, (GClosureNotify)g_free, 0);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
}

static void show_dropdown_menu(GdkEventButton *ev) {
    if (g_pill.active_menu != NULL && GTK_IS_WIDGET(g_pill.active_menu)) {
        gtk_widget_destroy(g_pill.active_menu);
        g_pill.active_menu = NULL;
    }
    GtkWidget *menu = gtk_menu_new();
    g_pill.active_menu = menu;
    g_signal_connect(menu, "deactivate", G_CALLBACK(on_menu_deactivate), NULL);

    // 1. Compact live status header.
    char hdr[160];
    const char *mode_txt = (g_pill.dictation_style == BV_STYLE_REALTIME) ? "Realtime Cursor" : "Record & Text";
    const char *mdl_txt = g_pill.model_label[0] ? g_pill.model_label : "moonshine-tiny";
    snprintf(hdr, sizeof(hdr), "%s  ·  %s", mdl_txt, mode_txt);
    GtkWidget *it_hdr = gtk_menu_item_new_with_label(hdr);
    gtk_widget_set_sensitive(it_hdr, FALSE);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it_hdr);

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    // 2. Dictation Delivery Mode: Record & Text vs Realtime Cursor (Wispr Flow style).
    append_cmd_item(
        menu,
        g_pill.dictation_style == BV_STYLE_RECORD ? "●  Record & Text" : "    Record & Text",
        "mode:record"
    );
    append_cmd_item(
        menu,
        g_pill.dictation_style == BV_STYLE_REALTIME ? "●  Realtime Cursor (Wispr Flow)" : "    Realtime Cursor (Wispr Flow)",
        "mode:realtime"
    );
    if (g_pill.cursor_ready) {
        char cur_hdr[96];
        const char *cb = g_pill.cursor_label[0] ? g_pill.cursor_label : "live";
        if (strcmp(cb, "ibus") == 0) {
            snprintf(cur_hdr, sizeof(cur_hdr), "✓  Cursor: Native IBus (Pre-edit)");
        } else if (strcmp(cb, "uinput") == 0) {
            snprintf(cur_hdr, sizeof(cur_hdr), "✓  Cursor: Native /dev/uinput");
        } else if (strcmp(cb, "portal") == 0) {
            snprintf(cur_hdr, sizeof(cur_hdr), "✓  Cursor: Ephemeral Portal");
        } else {
            snprintf(cur_hdr, sizeof(cur_hdr), "✓  Cursor: %s", cb);
        }
        GtkWidget *it_ok = gtk_menu_item_new_with_label(cur_hdr);
        gtk_widget_set_sensitive(it_ok, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), it_ok);
    } else {
        append_cmd_item(menu, "⚡  Enable Live Cursor Typing…", "auth_portal");
    }

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    // 3. Model Selection submenu (installed local ASR/SLM + online + quick download).
    GtkWidget *it_models = gtk_menu_item_new_with_label("Model Selection");
    GtkWidget *sub_models = gtk_menu_new();

    char copy[2048];
    strncpy(copy, g_pill.models_menu, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    char *saveptr = NULL;
    char *line = strtok_r(copy, "\n", &saveptr);
    int added = 0;
    while (line) {
        if (line[0] != '\0') {
            if (strcmp(line, "---") == 0) {
                gtk_menu_shell_append(GTK_MENU_SHELL(sub_models), gtk_separator_menu_item_new());
            } else {
                int is_active = (line[0] == '*');
                const char *raw_name = is_active ? (line + 1) : line;
                char disp[160];
                char cmd[160];
                snprintf(disp, sizeof(disp), "%s  %s", is_active ? "●" : "  ", raw_name);
                snprintf(cmd, sizeof(cmd), "model:%s", raw_name);
                append_cmd_item(sub_models, disp, cmd);
                added++;
            }
        }
        line = strtok_r(NULL, "\n", &saveptr);
    }
    if (added == 0) {
        append_cmd_item(sub_models, "●  moonshine-tiny", "model:moonshine-tiny");
    }

    gtk_menu_shell_append(GTK_MENU_SHELL(sub_models), gtk_separator_menu_item_new());

    // Download new local models right from the dropdown!
    GtkWidget *it_dl = gtk_menu_item_new_with_label("Download Local Model");
    GtkWidget *sub_dl = gtk_menu_new();
    append_cmd_item(sub_dl, "Moonshine Tiny (27M Fast ASR)", "pull:moonshine-tiny");
    append_cmd_item(sub_dl, "Moonshine Base (61M ASR)", "pull:moonshine-base");
    append_cmd_item(sub_dl, "SmolLM2 135M (Fast SLM)", "pull:smollm2-135m");
    append_cmd_item(sub_dl, "SmolLM2 360M (Balanced SLM)", "pull:smollm2-360m");
    append_cmd_item(sub_dl, "Qwen2.5 0.5B (Pro SLM)", "pull:qwen2.5-0.5b");
    append_cmd_item(sub_dl, "Qwen2.5 1.5B (Studio SLM)", "pull:qwen2.5-1.5b");
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_dl), sub_dl);
    gtk_menu_shell_append(GTK_MENU_SHELL(sub_models), it_dl);

    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_models), sub_models);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it_models);

    // 4. UI Customization submenu (Theme, Size, Opacity, Waveform, Always on Top).
    GtkWidget *it_ui = gtk_menu_item_new_with_label("UI Customization");
    GtkWidget *sub_ui = gtk_menu_new();

    GtkWidget *it_theme = gtk_menu_item_new_with_label("Theme");
    GtkWidget *sub_theme = gtk_menu_new();
    append_cmd_item(sub_theme, g_pill.theme == BV_THEME_NOIR    ? "●  Noir Black"     : "    Noir Black",     "ui:theme:noir");
    append_cmd_item(sub_theme, g_pill.theme == BV_THEME_GLASS   ? "●  Midnight Glass" : "    Midnight Glass", "ui:theme:glass");
    append_cmd_item(sub_theme, g_pill.theme == BV_THEME_SNOW    ? "●  Snow Light"     : "    Snow Light",     "ui:theme:snow");
    append_cmd_item(sub_theme, g_pill.theme == BV_THEME_CRIMSON ? "●  Crimson Noir"   : "    Crimson Noir",   "ui:theme:crimson");
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_theme), sub_theme);
    gtk_menu_shell_append(GTK_MENU_SHELL(sub_ui), it_theme);

    GtkWidget *it_size = gtk_menu_item_new_with_label("Pill Size");
    GtkWidget *sub_size = gtk_menu_new();
    append_cmd_item(sub_size, g_pill.size_code == BV_SIZE_SMALL  ? "●  Compact"  : "    Compact",  "ui:size:small");
    append_cmd_item(sub_size, g_pill.size_code == BV_SIZE_MEDIUM ? "●  Balanced" : "    Balanced", "ui:size:medium");
    append_cmd_item(sub_size, g_pill.size_code == BV_SIZE_LARGE  ? "●  Large"    : "    Large",    "ui:size:large");
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_size), sub_size);
    gtk_menu_shell_append(GTK_MENU_SHELL(sub_ui), it_size);

    GtkWidget *it_op = gtk_menu_item_new_with_label("Opacity");
    GtkWidget *sub_op = gtk_menu_new();
    append_cmd_item(sub_op, g_pill.opacity_pct >= 99 ? "●  Solid (100%)"      : "    Solid (100%)",      "ui:opacity:100");
    append_cmd_item(sub_op, (g_pill.opacity_pct >= 90 && g_pill.opacity_pct < 99) ? "●  Sleek (96%)" : "    Sleek (96%)", "ui:opacity:96");
    append_cmd_item(sub_op, g_pill.opacity_pct < 90  ? "●  Translucent (82%)" : "    Translucent (82%)", "ui:opacity:82");
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_op), sub_op);
    gtk_menu_shell_append(GTK_MENU_SHELL(sub_ui), it_op);

    GtkWidget *it_wf = gtk_menu_item_new_with_label("Waveform Style");
    GtkWidget *sub_wf = gtk_menu_new();
    append_cmd_item(sub_wf, g_pill.wave_style == BV_WAVE_DIAMOND ? "●  Diamond (7 bars)" : "    Diamond (7 bars)", "ui:wave:diamond");
    append_cmd_item(sub_wf, g_pill.wave_style == BV_WAVE_WIDE    ? "●  Studio (11 bars)" : "    Studio (11 bars)", "ui:wave:wide");
    append_cmd_item(sub_wf, g_pill.wave_style == BV_WAVE_DOTS    ? "●  Minimal Dots"     : "    Minimal Dots",     "ui:wave:dots");
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_wf), sub_wf);
    gtk_menu_shell_append(GTK_MENU_SHELL(sub_ui), it_wf);

    gtk_menu_shell_append(GTK_MENU_SHELL(sub_ui), gtk_separator_menu_item_new());
    append_cmd_item(sub_ui, g_pill.always_on_top ? "✓  Always on Top" : "    Always on Top", "ui:ontop:toggle");

    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it_ui), sub_ui);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it_ui);

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    if (g_pill.phase == BV_PHASE_LISTENING) {
        append_cmd_item(menu, "Cancel Recording", "cancel");
    }
    append_cmd_item(menu, "Replay Last Transcript", "replay");
    append_cmd_item(menu, "Close Floating Bar", "quit");

    g_pill.menu_open = 1;
    gtk_widget_queue_draw(g_pill.canvas);
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), (const GdkEvent *)ev);
}

static gboolean on_button_press(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w; (void)data;
    int zone = hit_test_zone(ev->x, ev->y);
    if (ev->button == 3 && ev->type == GDK_BUTTON_PRESS) {
        show_dropdown_menu(ev);
        return TRUE;
    }
    if (ev->button == 1 && ev->type == GDK_BUTTON_PRESS) {
        if (zone == HOVER_CHEVRON) {
            show_dropdown_menu(ev);
            return TRUE;
        }
        g_pill.button_down = 1;
        g_pill.dragging = 0;
        g_pill.press_zone = zone;
        g_pill.press_x = ev->x;
        g_pill.press_y = ev->y;
        g_pill.press_root_x = ev->x_root;
        g_pill.press_root_y = ev->y_root;
        g_pill.press_time = ev->time;
        return TRUE;
    }
    return FALSE;
}

static gboolean on_motion(GtkWidget *w, GdkEventMotion *ev, gpointer data) {
    (void)data;
    int new_zone = hit_test_zone(ev->x, ev->y);
    if (new_zone != g_pill.hover_zone) {
        g_pill.hover_zone = new_zone;
        g_pill.dirty = 1;
        GdkWindow *gw = gtk_widget_get_window(w);
        if (gw) {
            GdkCursor *cur = (new_zone == HOVER_BUTTON || new_zone == HOVER_CHEVRON)
                ? g_pill.cur_pointer
                : (new_zone == HOVER_LEFT ? g_pill.cur_grab : g_pill.cur_default);
            gdk_window_set_cursor(gw, cur);
        }
        if (g_pill.visible) {
            gtk_widget_queue_draw(g_pill.canvas);
        }
    }

    if (g_pill.button_down && !g_pill.dragging) {
        double dx = ev->x - g_pill.press_x;
        double dy = ev->y - g_pill.press_y;
        if (dx * dx + dy * dy > 25.0) {
            g_pill.dragging = 1;
            g_pill.button_down = 0;
            gtk_window_begin_move_drag(
                GTK_WINDOW(g_pill.window),
                1,
                (gint)g_pill.press_root_x,
                (gint)g_pill.press_root_y,
                ev->time
            );
        }
    }
    return FALSE;
}

static gboolean on_button_release(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w; (void)data;
    if (ev->button == 1) {
        if (g_pill.button_down && !g_pill.dragging) {
            if (g_pill.press_zone == HOVER_BUTTON || g_pill.press_zone == HOVER_LEFT) {
                queue_cmd("toggle");
            }
        }
        g_pill.button_down = 0;
        g_pill.dragging = 0;
        return TRUE;
    }
    return FALSE;
}

static gboolean on_leave(GtkWidget *w, GdkEventCrossing *ev, gpointer data) {
    (void)w; (void)ev; (void)data;
    g_pill.hover_zone = HOVER_NONE;
    gtk_widget_queue_draw(g_pill.canvas);
    return FALSE;
}

static gboolean on_delete(GtkWidget *w, GdkEvent *ev, gpointer data) {
    (void)w; (void)ev; (void)data;
    g_pill.alive = 0;
    queue_cmd("quit");
    return TRUE;
}

int32_t bv_pill_open(void) {
    memset(&g_pill, 0, sizeof(g_pill));
    int argc = 0;
    char **argv = NULL;
    if (!gtk_init_check(&argc, &argv)) {
        return -1;
    }

    g_pill.theme = BV_THEME_NOIR;
    g_pill.size_code = BV_SIZE_MEDIUM;
    g_pill.opacity_pct = 96;
    g_pill.wave_style = BV_WAVE_DIAMOND;
    g_pill.always_on_top = 1;
    compute_geometry(g_pill.size_code, &g_pill.win_w, &g_pill.win_h, &g_pill.pill_w, &g_pill.pill_h);
    apply_menu_css(g_pill.theme);

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Bloody Voice");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
    gtk_window_set_keep_above(GTK_WINDOW(win), TRUE);
    gtk_window_stick(GTK_WINDOW(win));
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_accept_focus(GTK_WINDOW(win), FALSE);
    gtk_window_set_type_hint(GTK_WINDOW(win), GDK_WINDOW_TYPE_HINT_UTILITY);
    gtk_widget_set_size_request(win, g_pill.win_w, g_pill.win_h);
    gtk_widget_set_app_paintable(win, TRUE);

    GdkScreen *screen = gtk_widget_get_screen(win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual != NULL) {
        gtk_widget_set_visual(win, visual);
    }

    GtkWidget *canvas = gtk_drawing_area_new();
    gtk_widget_set_size_request(canvas, g_pill.win_w, g_pill.win_h);
    gtk_widget_add_events(
        canvas,
        GDK_BUTTON_PRESS_MASK |
        GDK_BUTTON_RELEASE_MASK |
        GDK_POINTER_MOTION_MASK |
        GDK_ENTER_NOTIFY_MASK |
        GDK_LEAVE_NOTIFY_MASK
    );
    gtk_container_add(GTK_CONTAINER(win), canvas);

    g_signal_connect(canvas, "draw", G_CALLBACK(on_draw), NULL);
    g_signal_connect(canvas, "button-press-event", G_CALLBACK(on_button_press), NULL);
    g_signal_connect(canvas, "button-release-event", G_CALLBACK(on_button_release), NULL);
    g_signal_connect(canvas, "motion-notify-event", G_CALLBACK(on_motion), NULL);
    g_signal_connect(canvas, "leave-notify-event", G_CALLBACK(on_leave), NULL);
    g_signal_connect(win, "delete-event", G_CALLBACK(on_delete), NULL);

    GdkDisplay *disp = gdk_display_get_default();
    if (disp != NULL) {
        GdkMonitor *mon = gdk_display_get_primary_monitor(disp);
        if (mon == NULL) {
            mon = gdk_display_get_monitor(disp, 0);
        }
        if (mon != NULL) {
            GdkRectangle geom;
            gdk_monitor_get_geometry(mon, &geom);
            int mx = geom.x + (geom.width - g_pill.win_w) / 2;
            int my = geom.y + geom.height - g_pill.win_h - 56;
            gtk_window_move(GTK_WINDOW(win), mx, my);
        }
    }

    g_pill.window = win;
    g_pill.canvas = canvas;
    g_pill.opened = 1;
    g_pill.alive = 1;
    g_pill.visible = 1;
    g_pill.dirty = 1;
    g_pill.last_tick_us = g_get_monotonic_time();
    if (disp != NULL) {
        g_pill.cur_pointer = gdk_cursor_new_from_name(disp, "pointer");
        g_pill.cur_grab = gdk_cursor_new_from_name(disp, "grab");
        g_pill.cur_default = gdk_cursor_new_from_name(disp, "default");
    }
    strncpy(g_pill.model_label, "moonshine-tiny", sizeof(g_pill.model_label) - 1);

    gtk_widget_show_all(win);
    return 0;
}

void bv_pill_set_appearance(
    int32_t theme_code,
    int32_t size_code,
    int32_t opacity_pct,
    int32_t wave_style_code,
    int32_t always_on_top
) {
    int theme_changed = (g_pill.theme != theme_code);
    int size_changed = (g_pill.size_code != size_code);

    g_pill.theme = theme_code;
    g_pill.size_code = size_code;
    g_pill.opacity_pct = opacity_pct;
    g_pill.wave_style = wave_style_code;
    g_pill.always_on_top = always_on_top ? 1 : 0;

    if (theme_changed) {
        apply_menu_css(theme_code);
    }
    if (size_changed && g_pill.window != NULL && g_pill.canvas != NULL) {
        compute_geometry(size_code, &g_pill.win_w, &g_pill.win_h, &g_pill.pill_w, &g_pill.pill_h);
        gtk_widget_set_size_request(g_pill.canvas, g_pill.win_w, g_pill.win_h);
        gtk_widget_set_size_request(g_pill.window, g_pill.win_w, g_pill.win_h);
        gtk_window_resize(GTK_WINDOW(g_pill.window), g_pill.win_w, g_pill.win_h);
    }
    if (g_pill.window != NULL) {
        gtk_window_set_keep_above(GTK_WINDOW(g_pill.window), g_pill.always_on_top ? TRUE : FALSE);
    }
    if (g_pill.canvas != NULL) {
        gtk_widget_queue_draw(g_pill.canvas);
    }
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
    if (g_pill.phase != phase_code || g_pill.dictation_style != dictation_style_code || g_pill.cursor_ready != (cursor_ready ? 1 : 0)) {
        g_pill.dirty = 1;
    }
    g_pill.phase = phase_code;
    g_pill.offline = offline;
    g_pill.cursor_ready = cursor_ready ? 1 : 0;
    g_pill.dictation_style = dictation_style_code;
    g_pill.rms_level = rms_level;
    g_pill.elapsed_ms = elapsed_ms;
    g_pill.wpm = wpm;

    for (int i = 0; i < NUM_BARS; i++) {
        double nv = (bars_ptr != NULL && i < bars_len) ? (double)bars_ptr[i] : 0.0;
        if (fabs(nv - g_pill.target_bars[i]) > 0.1) {
            g_pill.dirty = 1;
        }
        g_pill.target_bars[i] = nv;
    }
    if (model_cstr != NULL) {
        strncpy(g_pill.model_label, model_cstr, sizeof(g_pill.model_label) - 1);
        g_pill.model_label[sizeof(g_pill.model_label) - 1] = '\0';
    }
    if (cleaner_cstr != NULL) {
        strncpy(g_pill.cleaner_label, cleaner_cstr, sizeof(g_pill.cleaner_label) - 1);
        g_pill.cleaner_label[sizeof(g_pill.cleaner_label) - 1] = '\0';
    }
    if (cursor_cstr != NULL) {
        strncpy(g_pill.cursor_label, cursor_cstr, sizeof(g_pill.cursor_label) - 1);
        g_pill.cursor_label[sizeof(g_pill.cursor_label) - 1] = '\0';
    }
    if (preview_cstr != NULL) {
        strncpy(g_pill.preview_text, preview_cstr, sizeof(g_pill.preview_text) - 1);
        g_pill.preview_text[sizeof(g_pill.preview_text) - 1] = '\0';
    }
}

void bv_pill_set_models(const char *models_newline_cstr) {
    if (models_newline_cstr != NULL) {
        strncpy(g_pill.models_menu, models_newline_cstr, sizeof(g_pill.models_menu) - 1);
        g_pill.models_menu[sizeof(g_pill.models_menu) - 1] = '\0';
    }
}

void bv_pill_set_visible(int32_t visible) {
    if (!g_pill.opened || g_pill.window == NULL) return;
    int vis = visible ? 1 : 0;
    if (g_pill.visible == vis) return;
    g_pill.visible = vis;
    if (vis) {
        g_pill.dirty = 1;
        gtk_widget_show_all(g_pill.window);
        if (g_pill.always_on_top) {
            gtk_window_set_keep_above(GTK_WINDOW(g_pill.window), TRUE);
        }
    } else {
        gtk_widget_hide(g_pill.window);
    }
}

int32_t bv_pill_step(void) {
    if (!g_pill.opened || !g_pill.alive) {
        return 1;
    }

    int64_t now_us = g_get_monotonic_time();
    double dt_s = (g_pill.last_tick_us > 0) ? ((double)(now_us - g_pill.last_tick_us) / 1000000.0) : 0.016;
    if (dt_s < 0.001) dt_s = 0.001;
    if (dt_s > 0.15) dt_s = 0.15;
    g_pill.last_tick_us = now_us;

    // Only animate & redraw when visible and either active/transitioning or explicitly dirtied (0% GPU/CPU when idle or hidden!).
    int needs_draw = g_pill.dirty;
    if (g_pill.visible) {
        if (g_pill.phase == BV_PHASE_LISTENING || g_pill.phase == BV_PHASE_TRANSCRIBING) {
            g_pill.anim_t += dt_s * 6.8;
            needs_draw = 1;
        }
        // Frame-rate-independent exponential VU meter ballistics.
        double k_att = 1.0 - exp(-dt_s / 0.012);
        double k_rel = 1.0 - exp(-dt_s / 0.045);
        for (int i = 0; i < NUM_BARS; i++) {
            double diff = g_pill.target_bars[i] - g_pill.smooth_bars[i];
            if (fabs(diff) > 0.05 || g_pill.smooth_bars[i] > 0.0) {
                double k = (diff > 0.0) ? k_att : k_rel;
                g_pill.smooth_bars[i] += diff * k;
                if (g_pill.smooth_bars[i] < 0.4 && g_pill.target_bars[i] < 0.4) {
                    g_pill.smooth_bars[i] = 0.0;
                }
                needs_draw = 1;
            }
        }
        if (needs_draw && g_pill.canvas != NULL) {
            gtk_widget_queue_draw(g_pill.canvas);
        }
    }
    g_pill.dirty = 0;

    while (gtk_events_pending()) {
        gtk_main_iteration_do(FALSE);
    }

    return g_pill.cmd_count > 0 ? 1 : 0;
}

int32_t bv_pill_take_command(uint8_t *buf, size_t len) {
    if (!g_pill.alive && g_pill.cmd_count == 0) {
        const char *q = "quit";
        size_t n = strlen(q);
        if (buf && len >= n) {
            memcpy(buf, q, n);
            return (int32_t)n;
        }
        return 0;
    }
    if (buf == NULL || len == 0 || g_pill.cmd_count == 0) {
        return 0;
    }
    const char *src = g_pill.cmd_ring[g_pill.cmd_head];
    size_t n = strlen(src);
    if (n > len) n = len;
    memcpy(buf, src, n);
    g_pill.cmd_head = (g_pill.cmd_head + 1) % CMD_RING_CAP;
    g_pill.cmd_count--;
    return (int32_t)n;
}

void bv_pill_close(void) {
    if (g_pill.active_menu != NULL && GTK_IS_WIDGET(g_pill.active_menu)) {
        gtk_widget_destroy(g_pill.active_menu);
        g_pill.active_menu = NULL;
    }
    if (g_pill.opened && g_pill.window != NULL) {
        gtk_widget_destroy(g_pill.window);
        while (gtk_events_pending()) {
            gtk_main_iteration_do(FALSE);
        }
    }
    if (g_pill.cur_pointer) { g_object_unref(g_pill.cur_pointer); g_pill.cur_pointer = NULL; }
    if (g_pill.cur_grab) { g_object_unref(g_pill.cur_grab); g_pill.cur_grab = NULL; }
    if (g_pill.cur_default) { g_object_unref(g_pill.cur_default); g_pill.cur_default = NULL; }
    if (g_pill.css_provider) { g_object_unref(g_pill.css_provider); g_pill.css_provider = NULL; }
    g_pill.window = NULL;
    g_pill.canvas = NULL;
    g_pill.opened = 0;
    g_pill.alive = 0;
    g_pill.visible = 0;
}
