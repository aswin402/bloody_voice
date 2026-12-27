// Native Linux System Notification Bar / Tray toggle for bloody-voice.
// Implements org.kde.StatusNotifierItem + com.canonical.dbusmenu directly over GLib/GIO D-Bus
// with dynamic Cairo-rendered ARGB32 waveform icons (zero external libayatana-appindicator needed!).
// Works out of the box on Ubuntu GNOME (ubuntu-appindicators), KDE Plasma, XFCE, Waybar, Sway, Hyprland.

#include <gio/gio.h>
#include <glib.h>
#include <cairo.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

#define SNI_PATH      "/StatusNotifierItem"
#define MENU_PATH     "/MenuBar"
#define ICON_SIZE     24

#define BV_PHASE_IDLE         0
#define BV_PHASE_LISTENING    1
#define BV_PHASE_TRANSCRIBING 2
#define BV_PHASE_DONE         3
#define BV_PHASE_OFFLINE      4

typedef struct {
    GDBusConnection *bus;
    guint name_owner_id;
    guint watcher_id;
    guint sni_reg_id;
    guint menu_reg_id;
    GDBusNodeInfo *sni_node;
    GDBusNodeInfo *menu_node;
    char bus_name[96];

    int opened;
    int active;        // 1 = ON (daemon + pill active), 0 = OFF (standby, mic closed)
    int phase;         // 0=idle, 1=listening, 2=transcribing, 3=done, 4=offline
    int style;         // 0=record, 1=realtime
    int pill_visible;  // 1=shown, 0=hidden
    char model_label[96];
    guint32 menu_rev;

    // Pre-rendered ARGB32 big-endian icon buffer (ICON_SIZE * ICON_SIZE * 4 bytes)
    uint8_t icon_argb[ICON_SIZE * ICON_SIZE * 4];
    int icon_dirty;

    char pending_cmd[128];
} TrayCtx;

static TrayCtx g_tray;

static void tray_queue_cmd(const char *cmd) {
    if (cmd == NULL) return;
    strncpy(g_tray.pending_cmd, cmd, sizeof(g_tray.pending_cmd) - 1);
    g_tray.pending_cmd[sizeof(g_tray.pending_cmd) - 1] = '\0';
}

// Render a crisp 24x24 network-byte-order ARGB32 StatusNotifierItem icon using Cairo.
static void render_tray_icon(void) {
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ICON_SIZE, ICON_SIZE);
    cairo_t *cr = cairo_create(surf);

    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    double w = (double)ICON_SIZE;
    double h = (double)ICON_SIZE;
    double cx = w * 0.5;
    double cy = h * 0.5;

    // Draw rounded capsule badge background when ON (or subtle ring when OFF).
    double pad = 2.0;
    double rw = w - pad * 2.0;
    double rh = 16.0;
    double rx = pad;
    double ry = (h - rh) * 0.5;
    double r = rh * 0.5;

    cairo_new_sub_path(cr);
    cairo_arc(cr, rx + rw - r, ry + r, r, -G_PI / 2.0, G_PI / 2.0);
    cairo_arc(cr, rx + r, ry + r, r, G_PI / 2.0, 3.0 * G_PI / 2.0);
    cairo_close_path(cr);

    if (!g_tray.active) {
        // OFF / Standby: subtle translucent dark badge with muted border
        cairo_set_source_rgba(cr, 0.16, 0.16, 0.20, 0.55);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 0.62, 0.64, 0.70, 0.65);
        cairo_set_line_width(cr, 1.3);
        cairo_stroke(cr);
    } else if (g_tray.phase == BV_PHASE_LISTENING) {
        // Listening: vivid crimson capsule
        cairo_set_source_rgba(cr, 0.94, 0.22, 0.30, 1.0);
        cairo_fill(cr);
    } else if (g_tray.phase == BV_PHASE_TRANSCRIBING) {
        // Transcribing: warm amber capsule
        cairo_set_source_rgba(cr, 0.92, 0.62, 0.12, 1.0);
        cairo_fill(cr);
    } else {
        // ON / Ready: solid high-contrast matte black capsule with crisp white rim
        cairo_set_source_rgba(cr, 0.08, 0.08, 0.10, 0.96);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.85);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
    }

    // Symmetrical 5-bar diamond waveform inside the capsule (matches our floating pill & logo!)
    const double bar_h_on[5]  = { 3.5, 7.0, 10.5, 7.0, 3.5 };
    const double bar_h_off[5] = { 2.5, 4.0, 5.5, 4.0, 2.5 };
    double spacing = 3.2;
    double start_x = cx - 2.0 * spacing;

    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 1.75);
    if (!g_tray.active) {
        cairo_set_source_rgba(cr, 0.68, 0.70, 0.76, 0.82);
    } else {
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.98);
    }
    for (int i = 0; i < 5; i++) {
        double bx = start_x + i * spacing;
        double bh = g_tray.active ? bar_h_on[i] : bar_h_off[i];
        cairo_move_to(cr, bx, cy - bh * 0.5);
        cairo_line_to(cr, bx, cy + bh * 0.5);
        cairo_stroke(cr);
    }

    cairo_surface_flush(surf);

    // Convert Cairo host-endian premultiplied ARGB32 -> SNI network-byte-order straight (non-premultiplied) ARGB32.
    const uint8_t *src = cairo_image_surface_get_data(surf);
    int stride = cairo_image_surface_get_stride(surf);
    for (int y = 0; y < ICON_SIZE; y++) {
        const uint32_t *row = (const uint32_t *)(src + y * stride);
        uint8_t *dst = g_tray.icon_argb + (y * ICON_SIZE * 4);
        for (int x = 0; x < ICON_SIZE; x++) {
            uint32_t px = row[x];
            uint32_t a = (px >> 24) & 0xFF;
            uint32_t r = (px >> 16) & 0xFF;
            uint32_t g = (px >>  8) & 0xFF;
            uint32_t b =  px        & 0xFF;
            if (a > 0 && a < 255) {
                r = (r * 255u + (a >> 1)) / a; if (r > 255u) r = 255u;
                g = (g * 255u + (a >> 1)) / a; if (g > 255u) g = 255u;
                b = (b * 255u + (a >> 1)) / a; if (b > 255u) b = 255u;
            }
            dst[x * 4 + 0] = (uint8_t)a;
            dst[x * 4 + 1] = (uint8_t)r;
            dst[x * 4 + 2] = (uint8_t)g;
            dst[x * 4 + 3] = (uint8_t)b;
        }
    }

    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    g_tray.icon_dirty = 0;
}

static GVariant *build_icon_pixmap_variant(void) {
    if (g_tray.icon_dirty) {
        render_tray_icon();
    }
    GVariantBuilder arr;
    g_variant_builder_init(&arr, G_VARIANT_TYPE("a(iiay)"));
    GVariant *bytes = g_variant_new_fixed_array(
        G_VARIANT_TYPE_BYTE,
        g_tray.icon_argb,
        sizeof(g_tray.icon_argb),
        1
    );
    g_variant_builder_add(&arr, "(ii@ay)", ICON_SIZE, ICON_SIZE, bytes);
    return g_variant_builder_end(&arr);
}

static GVariant *build_tooltip_variant(void) {
    char title[128];
    char desc[160];
    const char *mode_s = (g_tray.style == 1) ? "Realtime Cursor" : "Record & Text";
    const char *mdl = g_tray.model_label[0] ? g_tray.model_label : "moonshine-tiny";
    if (!g_tray.active) {
        snprintf(title, sizeof(title), "Bloody Voice — OFF");
        snprintf(desc, sizeof(desc), "Microphone closed. Click to activate voice dictation.");
    } else if (g_tray.phase == BV_PHASE_LISTENING) {
        snprintf(title, sizeof(title), "Bloody Voice — Listening…");
        snprintf(desc, sizeof(desc), "%s · %s", mdl, mode_s);
    } else if (g_tray.phase == BV_PHASE_TRANSCRIBING) {
        snprintf(title, sizeof(title), "Bloody Voice — Transcribing…");
        snprintf(desc, sizeof(desc), "%s · %s", mdl, mode_s);
    } else {
        snprintf(title, sizeof(title), "Bloody Voice — ON (%s)", mode_s);
        snprintf(desc, sizeof(desc), "Model: %s · Click to toggle or dictate", mdl);
    }

    GVariantBuilder empty_pix;
    g_variant_builder_init(&empty_pix, G_VARIANT_TYPE("a(iiay)"));
    return g_variant_new("(sa(iiay)ss)", "", &empty_pix, title, desc);
}

// ---------- com.canonical.dbusmenu implementation ----------

static GVariant *make_menu_props(int32_t id) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    const char *mdl = g_tray.model_label[0] ? g_tray.model_label : "moonshine-tiny";

    switch (id) {
        case 0:
            g_variant_builder_add(&b, "{sv}", "children-display", g_variant_new_string("submenu"));
            break;
        case 1:
            g_variant_builder_add(&b, "{sv}", "label",
                g_variant_new_string(g_tray.active ? "Bloody Voice: ON" : "Bloody Voice: OFF"));
            g_variant_builder_add(&b, "{sv}", "toggle-type", g_variant_new_string("checkmark"));
            g_variant_builder_add(&b, "{sv}", "toggle-state", g_variant_new_int32(g_tray.active ? 1 : 0));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(TRUE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        case 2:
        case 5:
        case 8:
            g_variant_builder_add(&b, "{sv}", "type", g_variant_new_string("separator"));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        case 3:
            g_variant_builder_add(&b, "{sv}", "label",
                g_variant_new_string(g_tray.phase == BV_PHASE_LISTENING ? "Stop Dictating" : "Start Dictating"));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(g_tray.active ? TRUE : FALSE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        case 4:
            g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string("Floating Pill"));
            g_variant_builder_add(&b, "{sv}", "toggle-type", g_variant_new_string("checkmark"));
            g_variant_builder_add(&b, "{sv}", "toggle-state", g_variant_new_int32(g_tray.pill_visible ? 1 : 0));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(g_tray.active ? TRUE : FALSE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        case 6:
            g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string("Realtime Cursor (Wispr Flow)"));
            g_variant_builder_add(&b, "{sv}", "toggle-type", g_variant_new_string("radio"));
            g_variant_builder_add(&b, "{sv}", "toggle-state", g_variant_new_int32(g_tray.style == 1 ? 1 : 0));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(TRUE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        case 7:
            g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string("Record & Text"));
            g_variant_builder_add(&b, "{sv}", "toggle-type", g_variant_new_string("radio"));
            g_variant_builder_add(&b, "{sv}", "toggle-state", g_variant_new_int32(g_tray.style == 0 ? 1 : 0));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(TRUE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        case 9: {
            char lbl[128];
            snprintf(lbl, sizeof(lbl), "Model: %s", mdl);
            g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string(lbl));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(FALSE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        }
        case 10:
            g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string("Quit Bloody Voice"));
            g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(TRUE));
            g_variant_builder_add(&b, "{sv}", "visible", g_variant_new_boolean(TRUE));
            break;
        default:
            break;
    }
    return g_variant_builder_end(&b);
}

static GVariant *make_menu_node(int32_t id) {
    GVariantBuilder kids;
    g_variant_builder_init(&kids, G_VARIANT_TYPE("av"));
    if (id == 0) {
        const int32_t ids[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
        for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
            g_variant_builder_add(&kids, "v", make_menu_node(ids[i]));
        }
    }
    return g_variant_new("(i@a{sv}@av)", id, make_menu_props(id), g_variant_builder_end(&kids));
}

static void dispatch_menu_click(int32_t id) {
    switch (id) {
        case 1:  tray_queue_cmd("power_toggle"); break;
        case 3:  tray_queue_cmd("toggle"); break;
        case 4:  tray_queue_cmd("pill_toggle"); break;
        case 6:  tray_queue_cmd("mode:realtime"); break;
        case 7:  tray_queue_cmd("mode:record"); break;
        case 10: tray_queue_cmd("quit"); break;
        default: break;
    }
}

static void on_menu_method(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *obj_path,
    const gchar *iface,
    const gchar *method,
    GVariant *params,
    GDBusMethodInvocation *inv,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)obj_path; (void)iface; (void)user_data;

    if (g_strcmp0(method, "GetLayout") == 0) {
        gint32 parent_id = 0, depth = -1;
        GVariantIter *props = NULL;
        g_variant_get(params, "(iias)", &parent_id, &depth, &props);
        if (props) g_variant_iter_free(props);
        (void)depth;
        GVariant *layout = make_menu_node(parent_id);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(u@(ia{sv}av))", g_tray.menu_rev, layout));
        return;
    }
    if (g_strcmp0(method, "GetGroupProperties") == 0) {
        GVariantIter *ids = NULL;
        GVariantIter *props = NULL;
        g_variant_get(params, "(aias)", &ids, &props);
        GVariantBuilder out;
        g_variant_builder_init(&out, G_VARIANT_TYPE("a(ia{sv})"));
        gint32 id = 0;
        while (ids && g_variant_iter_next(ids, "i", &id)) {
            g_variant_builder_add(&out, "(i@a{sv})", id, make_menu_props(id));
        }
        if (ids) g_variant_iter_free(ids);
        if (props) g_variant_iter_free(props);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(@a(ia{sv}))", g_variant_builder_end(&out)));
        return;
    }
    if (g_strcmp0(method, "GetProperty") == 0) {
        gint32 id = 0;
        const gchar *name = NULL;
        g_variant_get(params, "(i&s)", &id, &name);
        GVariant *pm = make_menu_props(id);
        GVariant *val = g_variant_lookup_value(pm, name, NULL);
        g_variant_unref(pm);
        if (val != NULL) {
            g_dbus_method_invocation_return_value(inv, g_variant_new("(v)", val));
            g_variant_unref(val);
        } else {
            g_dbus_method_invocation_return_value(inv, g_variant_new("(v)", g_variant_new_string("")));
        }
        return;
    }
    if (g_strcmp0(method, "Event") == 0) {
        gint32 id = 0;
        const gchar *ev_id = NULL;
        GVariant *data = NULL;
        guint32 ts = 0;
        g_variant_get(params, "(i&svu)", &id, &ev_id, &data, &ts);
        if (data) g_variant_unref(data);
        (void)ts;
        if (g_strcmp0(ev_id, "clicked") == 0) {
            dispatch_menu_click(id);
        }
        g_dbus_method_invocation_return_value(inv, NULL);
        return;
    }
    if (g_strcmp0(method, "EventGroup") == 0) {
        GVariantIter *iter = NULL;
        g_variant_get(params, "(a(isvu))", &iter);
        gint32 id = 0;
        const gchar *ev_id = NULL;
        GVariant *data = NULL;
        guint32 ts = 0;
        while (iter && g_variant_iter_next(iter, "(i&svu)", &id, &ev_id, &data, &ts)) {
            if (g_strcmp0(ev_id, "clicked") == 0) {
                dispatch_menu_click(id);
            }
            if (data) g_variant_unref(data);
        }
        if (iter) g_variant_iter_free(iter);
        GVariantBuilder empty_err;
        g_variant_builder_init(&empty_err, G_VARIANT_TYPE("ai"));
        g_dbus_method_invocation_return_value(inv, g_variant_new("(@ai)", g_variant_builder_end(&empty_err)));
        return;
    }
    if (g_strcmp0(method, "AboutToShow") == 0) {
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", FALSE));
        return;
    }
    if (g_strcmp0(method, "AboutToShowGroup") == 0) {
        GVariantBuilder a, b;
        g_variant_builder_init(&a, G_VARIANT_TYPE("ai"));
        g_variant_builder_init(&b, G_VARIANT_TYPE("ai"));
        g_dbus_method_invocation_return_value(inv, g_variant_new("(@ai@ai)", g_variant_builder_end(&a), g_variant_builder_end(&b)));
        return;
    }
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *on_menu_get_prop(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *obj_path,
    const gchar *iface,
    const gchar *prop,
    GError **err,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)obj_path; (void)iface; (void)err; (void)user_data;
    if (g_strcmp0(prop, "Version") == 0) return g_variant_new_uint32(3);
    if (g_strcmp0(prop, "TextDirection") == 0) return g_variant_new_string("ltr");
    if (g_strcmp0(prop, "Status") == 0) return g_variant_new_string("normal");
    if (g_strcmp0(prop, "IconThemePath") == 0) {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("as"));
        return g_variant_builder_end(&b);
    }
    return NULL;
}

// ---------- org.kde.StatusNotifierItem implementation ----------

static void on_sni_method(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *obj_path,
    const gchar *iface,
    const gchar *method,
    GVariant *params,
    GDBusMethodInvocation *inv,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)obj_path; (void)iface; (void)params; (void)user_data;
    if (g_strcmp0(method, "Activate") == 0) {
        tray_queue_cmd("power_toggle");
    } else if (g_strcmp0(method, "SecondaryActivate") == 0) {
        tray_queue_cmd("toggle");
    }
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *on_sni_get_prop(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *obj_path,
    const gchar *iface,
    const gchar *prop,
    GError **err,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)obj_path; (void)iface; (void)err; (void)user_data;
    if (g_strcmp0(prop, "Category") == 0) return g_variant_new_string("ApplicationStatus");
    if (g_strcmp0(prop, "Id") == 0) return g_variant_new_string("bloody-voice");
    if (g_strcmp0(prop, "Title") == 0) return g_variant_new_string("Bloody Voice");
    if (g_strcmp0(prop, "Status") == 0) return g_variant_new_string("Active");
    if (g_strcmp0(prop, "WindowId") == 0) return g_variant_new_uint32(0);
    if (g_strcmp0(prop, "IconName") == 0) return g_variant_new_string("");
    if (g_strcmp0(prop, "IconThemePath") == 0) return g_variant_new_string("");
    if (g_strcmp0(prop, "IconPixmap") == 0) return build_icon_pixmap_variant();
    if (g_strcmp0(prop, "OverlayIconName") == 0) return g_variant_new_string("");
    if (g_strcmp0(prop, "OverlayIconPixmap") == 0) {
        GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiay)"));
        return g_variant_builder_end(&b);
    }
    if (g_strcmp0(prop, "AttentionIconName") == 0) return g_variant_new_string("");
    if (g_strcmp0(prop, "AttentionIconPixmap") == 0) {
        GVariantBuilder b; g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiay)"));
        return g_variant_builder_end(&b);
    }
    if (g_strcmp0(prop, "AttentionMovieName") == 0) return g_variant_new_string("");
    if (g_strcmp0(prop, "ToolTip") == 0) return build_tooltip_variant();
    if (g_strcmp0(prop, "ItemIsMenu") == 0) return g_variant_new_boolean(FALSE);
    if (g_strcmp0(prop, "Menu") == 0) return g_variant_new_object_path(MENU_PATH);
    return NULL;
}

static const gchar *SNI_XML =
    "<node>"
    "  <interface name='org.kde.StatusNotifierItem'>"
    "    <property name='Category' type='s' access='read'/>"
    "    <property name='Id' type='s' access='read'/>"
    "    <property name='Title' type='s' access='read'/>"
    "    <property name='Status' type='s' access='read'/>"
    "    <property name='WindowId' type='u' access='read'/>"
    "    <property name='IconName' type='s' access='read'/>"
    "    <property name='IconThemePath' type='s' access='read'/>"
    "    <property name='IconPixmap' type='a(iiay)' access='read'/>"
    "    <property name='OverlayIconName' type='s' access='read'/>"
    "    <property name='OverlayIconPixmap' type='a(iiay)' access='read'/>"
    "    <property name='AttentionIconName' type='s' access='read'/>"
    "    <property name='AttentionIconPixmap' type='a(iiay)' access='read'/>"
    "    <property name='AttentionMovieName' type='s' access='read'/>"
    "    <property name='ToolTip' type='(sa(iiay)ss)' access='read'/>"
    "    <property name='ItemIsMenu' type='b' access='read'/>"
    "    <property name='Menu' type='o' access='read'/>"
    "    <method name='ContextMenu'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "    <method name='Activate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "    <method name='SecondaryActivate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "    <method name='Scroll'><arg name='delta' type='i' direction='in'/><arg name='orientation' type='s' direction='in'/></method>"
    "    <signal name='NewTitle'/>"
    "    <signal name='NewIcon'/>"
    "    <signal name='NewAttentionIcon'/>"
    "    <signal name='NewOverlayIcon'/>"
    "    <signal name='NewToolTip'/>"
    "    <signal name='NewStatus'><arg name='status' type='s'/></signal>"
    "  </interface>"
    "</node>";

static const gchar *MENU_XML =
    "<node>"
    "  <interface name='com.canonical.dbusmenu'>"
    "    <property name='Version' type='u' access='read'/>"
    "    <property name='TextDirection' type='s' access='read'/>"
    "    <property name='Status' type='s' access='read'/>"
    "    <property name='IconThemePath' type='as' access='read'/>"
    "    <method name='GetLayout'>"
    "      <arg name='parentId' type='i' direction='in'/>"
    "      <arg name='recursionDepth' type='i' direction='in'/>"
    "      <arg name='propertyNames' type='as' direction='in'/>"
    "      <arg name='revision' type='u' direction='out'/>"
    "      <arg name='layout' type='(ia{sv}av)' direction='out'/>"
    "    </method>"
    "    <method name='GetGroupProperties'>"
    "      <arg name='ids' type='ai' direction='in'/>"
    "      <arg name='propertyNames' type='as' direction='in'/>"
    "      <arg name='properties' type='a(ia{sv})' direction='out'/>"
    "    </method>"
    "    <method name='GetProperty'>"
    "      <arg name='id' type='i' direction='in'/>"
    "      <arg name='name' type='s' direction='in'/>"
    "      <arg name='value' type='v' direction='out'/>"
    "    </method>"
    "    <method name='Event'>"
    "      <arg name='id' type='i' direction='in'/>"
    "      <arg name='eventId' type='s' direction='in'/>"
    "      <arg name='data' type='v' direction='in'/>"
    "      <arg name='timestamp' type='u' direction='in'/>"
    "    </method>"
    "    <method name='EventGroup'>"
    "      <arg name='events' type='a(isvu)' direction='in'/>"
    "      <arg name='idErrors' type='ai' direction='out'/>"
    "    </method>"
    "    <method name='AboutToShow'>"
    "      <arg name='id' type='i' direction='in'/>"
    "      <arg name='needUpdate' type='b' direction='out'/>"
    "    </method>"
    "    <method name='AboutToShowGroup'>"
    "      <arg name='ids' type='ai' direction='in'/>"
    "      <arg name='updatesNeeded' type='ai' direction='out'/>"
    "      <arg name='idErrors' type='ai' direction='out'/>"
    "    </method>"
    "    <signal name='ItemsPropertiesUpdated'>"
    "      <arg name='updatedProps' type='a(ia{sv})'/>"
    "      <arg name='removedProps' type='a(ias)'/>"
    "    </signal>"
    "    <signal name='LayoutUpdated'>"
    "      <arg name='revision' type='u'/>"
    "      <arg name='parent' type='i'/>"
    "    </signal>"
    "  </interface>"
    "</node>";

static void register_with_watcher(void) {
    if (!g_tray.bus || !g_tray.bus_name[0]) return;
    g_dbus_connection_call(
        g_tray.bus,
        "org.kde.StatusNotifierWatcher",
        "/StatusNotifierWatcher",
        "org.kde.StatusNotifierWatcher",
        "RegisterStatusNotifierItem",
        g_variant_new("(s)", g_tray.bus_name),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        3000,
        NULL,
        NULL,
        NULL
    );
}

static void on_watcher_appeared(GDBusConnection *conn, const gchar *name, const gchar *owner, gpointer data) {
    (void)conn; (void)name; (void)owner; (void)data;
    register_with_watcher();
}

static void on_name_acquired(GDBusConnection *conn, const gchar *name, gpointer data) {
    (void)conn; (void)name; (void)data;
    register_with_watcher();
}

int32_t bv_tray_open(void) {
    if (g_tray.opened) return 0;
    memset(&g_tray, 0, sizeof(g_tray));
    g_tray.active = 1;
    g_tray.pill_visible = 1;
    g_tray.menu_rev = 1;
    g_tray.icon_dirty = 1;
    strncpy(g_tray.model_label, "moonshine-tiny", sizeof(g_tray.model_label) - 1);

    GError *err = NULL;
    g_tray.bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (err != NULL || g_tray.bus == NULL) {
        if (err) g_error_free(err);
        return -1;
    }

    g_tray.sni_node = g_dbus_node_info_new_for_xml(SNI_XML, NULL);
    g_tray.menu_node = g_dbus_node_info_new_for_xml(MENU_XML, NULL);
    if (!g_tray.sni_node || !g_tray.menu_node) {
        if (g_tray.sni_node) { g_dbus_node_info_unref(g_tray.sni_node); g_tray.sni_node = NULL; }
        if (g_tray.menu_node) { g_dbus_node_info_unref(g_tray.menu_node); g_tray.menu_node = NULL; }
        g_object_unref(g_tray.bus); g_tray.bus = NULL;
        return -1;
    }

    static const GDBusInterfaceVTable sni_vtable = { on_sni_method, on_sni_get_prop, NULL, {0} };
    static const GDBusInterfaceVTable menu_vtable = { on_menu_method, on_menu_get_prop, NULL, {0} };

    g_tray.sni_reg_id = g_dbus_connection_register_object(
        g_tray.bus, SNI_PATH, g_tray.sni_node->interfaces[0], &sni_vtable, NULL, NULL, NULL
    );
    g_tray.menu_reg_id = g_dbus_connection_register_object(
        g_tray.bus, MENU_PATH, g_tray.menu_node->interfaces[0], &menu_vtable, NULL, NULL, NULL
    );
    if (g_tray.sni_reg_id == 0 || g_tray.menu_reg_id == 0) {
        if (g_tray.sni_reg_id) { g_dbus_connection_unregister_object(g_tray.bus, g_tray.sni_reg_id); g_tray.sni_reg_id = 0; }
        if (g_tray.menu_reg_id) { g_dbus_connection_unregister_object(g_tray.bus, g_tray.menu_reg_id); g_tray.menu_reg_id = 0; }
        g_dbus_node_info_unref(g_tray.sni_node); g_tray.sni_node = NULL;
        g_dbus_node_info_unref(g_tray.menu_node); g_tray.menu_node = NULL;
        g_object_unref(g_tray.bus); g_tray.bus = NULL;
        return -1;
    }

    snprintf(g_tray.bus_name, sizeof(g_tray.bus_name), "org.kde.StatusNotifierItem-%d-1", (int)getpid());
    g_tray.name_owner_id = g_bus_own_name_on_connection(
        g_tray.bus,
        g_tray.bus_name,
        G_BUS_NAME_OWNER_FLAGS_NONE,
        on_name_acquired,
        NULL,
        NULL,
        NULL
    );
    g_tray.watcher_id = g_bus_watch_name_on_connection(
        g_tray.bus,
        "org.kde.StatusNotifierWatcher",
        G_BUS_NAME_WATCHER_FLAGS_NONE,
        on_watcher_appeared,
        NULL,
        NULL,
        NULL
    );

    render_tray_icon();
    g_tray.opened = 1;
    return 0;
}

void bv_tray_set_state(
    int32_t active,
    int32_t phase_code,
    int32_t style_code,
    int32_t pill_visible,
    const char *model_cstr
) {
    if (!g_tray.opened) return;
    int act = active ? 1 : 0;
    int pv = pill_visible ? 1 : 0;
    const char *mdl = (model_cstr && model_cstr[0]) ? model_cstr : "moonshine-tiny";

    int icon_changed = (g_tray.active != act || g_tray.phase != phase_code);
    int menu_changed = (icon_changed || g_tray.style != style_code || g_tray.pill_visible != pv || strcmp(g_tray.model_label, mdl) != 0);

    g_tray.active = act;
    g_tray.phase = phase_code;
    g_tray.style = style_code;
    g_tray.pill_visible = pv;
    strncpy(g_tray.model_label, mdl, sizeof(g_tray.model_label) - 1);
    g_tray.model_label[sizeof(g_tray.model_label) - 1] = '\0';

    if (icon_changed) {
        g_tray.icon_dirty = 1;
        render_tray_icon();
        if (g_tray.bus) {
            g_dbus_connection_emit_signal(g_tray.bus, NULL, SNI_PATH, "org.kde.StatusNotifierItem", "NewIcon", NULL, NULL);
        }
    }
    if (menu_changed && g_tray.bus) {
        g_tray.menu_rev++;
        g_dbus_connection_emit_signal(g_tray.bus, NULL, SNI_PATH, "org.kde.StatusNotifierItem", "NewToolTip", NULL, NULL);
        g_dbus_connection_emit_signal(
            g_tray.bus, NULL, MENU_PATH, "com.canonical.dbusmenu", "LayoutUpdated",
            g_variant_new("(ui)", g_tray.menu_rev, (gint32)0), NULL
        );
    }
}

int32_t bv_tray_step(void) {
    if (!g_tray.opened) return 0;
    while (g_main_context_pending(NULL)) {
        g_main_context_iteration(NULL, FALSE);
    }
    return g_tray.pending_cmd[0] != '\0' ? 1 : 0;
}

int32_t bv_tray_take_command(uint8_t *buf, size_t len) {
    if (!g_tray.opened || !buf || len == 0 || g_tray.pending_cmd[0] == '\0') {
        return 0;
    }
    size_t n = strlen(g_tray.pending_cmd);
    if (n > len) n = len;
    memcpy(buf, g_tray.pending_cmd, n);
    g_tray.pending_cmd[0] = '\0';
    return (int32_t)n;
}

void bv_tray_close(void) {
    if (!g_tray.opened) return;
    if (g_tray.watcher_id) {
        g_bus_unwatch_name(g_tray.watcher_id);
        g_tray.watcher_id = 0;
    }
    if (g_tray.name_owner_id) {
        g_bus_unown_name(g_tray.name_owner_id);
        g_tray.name_owner_id = 0;
    }
    if (g_tray.bus) {
        if (g_tray.sni_reg_id) g_dbus_connection_unregister_object(g_tray.bus, g_tray.sni_reg_id);
        if (g_tray.menu_reg_id) g_dbus_connection_unregister_object(g_tray.bus, g_tray.menu_reg_id);
        g_object_unref(g_tray.bus);
        g_tray.bus = NULL;
    }
    if (g_tray.sni_node) { g_dbus_node_info_unref(g_tray.sni_node); g_tray.sni_node = NULL; }
    if (g_tray.menu_node) { g_dbus_node_info_unref(g_tray.menu_node); g_tray.menu_node = NULL; }
    g_tray.opened = 0;
}
