// Native Linux Wayland/GNOME cursor text injector using org.freedesktop.portal.RemoteDesktop (v2).
// Uses GLib/GIO GDBusConnection (already linked with GTK3) — zero root, works in ALL native Wayland
// and XWayland apps, and persists authorization via restore_token so GNOME only asks once!

#include <gio/gio.h>
#include <glib.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

#define PORTAL_BUS   "org.freedesktop.portal.Desktop"
#define PORTAL_PATH  "/org/freedesktop/portal/desktop"
#define PORTAL_IFACE "org.freedesktop.portal.RemoteDesktop"
#define REQ_IFACE    "org.freedesktop.portal.Request"
#define SESS_IFACE   "org.freedesktop.portal.Session"

#define BV_PORTAL_IDLE    0
#define BV_PORTAL_PENDING 1
#define BV_PORTAL_READY   2
#define BV_PORTAL_FAILED  -1

typedef struct {
    GDBusConnection *conn;
    int state;
    int step; // 1=create, 2=select, 3=start
    guint sub_id;
    char sender_token[128];
    char session_handle[256];
    char saved_token[256];
    char new_token[256];
    int has_new_token;
} PortalCtx;

static PortalCtx g_portal;
static guint32 g_global_seq = 0;

void bv_portal_close(void);

static void clear_subscription(void) {
    if (g_portal.conn && g_portal.sub_id != 0) {
        g_dbus_connection_signal_unsubscribe(g_portal.conn, g_portal.sub_id);
        g_portal.sub_id = 0;
    }
}

static void make_request_paths(const char *tag, char *tok_buf, size_t tok_sz, char *path_buf, size_t path_sz) {
    g_global_seq++;
    snprintf(tok_buf, tok_sz, "bv_%s_%u_%u", tag, (unsigned)getpid(), (unsigned)g_global_seq);
    snprintf(path_buf, path_sz, "/org/freedesktop/portal/desktop/request/%s/%s", g_portal.sender_token, tok_buf);
}

static void portal_call_select_devices(void);
static void portal_call_start(void);

static void on_portal_response(
    GDBusConnection *conn,
    const gchar *sender_name,
    const gchar *object_path,
    const gchar *interface_name,
    const gchar *signal_name,
    GVariant *parameters,
    gpointer user_data
) {
    (void)conn; (void)sender_name; (void)object_path; (void)interface_name; (void)signal_name; (void)user_data;
    clear_subscription();

    guint32 response = 1;
    GVariant *results = NULL;
    g_variant_get(parameters, "(u@a{sv})", &response, &results);

    if (response != 0) {
        fprintf(stderr, "[bloody_voice][portal] step %d returned response=%u\n", g_portal.step, (unsigned)response);
        if (results) g_variant_unref(results);
        g_portal.state = BV_PORTAL_FAILED;
        return;
    }

    if (g_portal.step == 1) {
        GVariant *sh = results ? g_variant_lookup_value(results, "session_handle", NULL) : NULL;
        if (sh != NULL) {
            const char *s = NULL;
            if (g_variant_is_of_type(sh, G_VARIANT_TYPE_STRING) || g_variant_is_of_type(sh, G_VARIANT_TYPE_OBJECT_PATH)) {
                s = g_variant_get_string(sh, NULL);
            }
            if (s && s[0]) {
                strncpy(g_portal.session_handle, s, sizeof(g_portal.session_handle) - 1);
                g_portal.session_handle[sizeof(g_portal.session_handle) - 1] = '\0';
            }
            g_variant_unref(sh);
        }
        if (results) g_variant_unref(results);
        if (g_portal.session_handle[0] == '\0') {
            fprintf(stderr, "[bloody_voice][portal] CreateSession returned empty session_handle\n");
            g_portal.state = BV_PORTAL_FAILED;
            return;
        }
        portal_call_select_devices();
    } else if (g_portal.step == 2) {
        if (results) g_variant_unref(results);
        portal_call_start();
    } else if (g_portal.step == 3) {
        guint32 granted_devices = 0;
        if (results) {
            GVariant *dv = g_variant_lookup_value(results, "devices", G_VARIANT_TYPE_UINT32);
            if (dv != NULL) {
                granted_devices = g_variant_get_uint32(dv);
                g_variant_unref(dv);
            }
            GVariant *rt = g_variant_lookup_value(results, "restore_token", G_VARIANT_TYPE_STRING);
            if (rt != NULL) {
                const char *tok = g_variant_get_string(rt, NULL);
                if (tok && tok[0]) {
                    strncpy(g_portal.new_token, tok, sizeof(g_portal.new_token) - 1);
                    g_portal.new_token[sizeof(g_portal.new_token) - 1] = '\0';
                    g_portal.has_new_token = 1;
                }
                g_variant_unref(rt);
            }
            g_variant_unref(results);
        }
        if ((granted_devices & 1u) == 0u) {
            fprintf(stderr, "[bloody_voice][portal] Start succeeded but keyboard device was not granted (devices=%u)\n", (unsigned)granted_devices);
            g_portal.state = BV_PORTAL_FAILED;
            return;
        }
        g_portal.state = BV_PORTAL_READY;
    } else {
        if (results) g_variant_unref(results);
    }
}

static void on_dbus_call_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    (void)user_data;
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][portal] D-Bus call failed at step %d: %s\n", g_portal.step, err->message);
        g_error_free(err);
        clear_subscription();
        g_portal.state = BV_PORTAL_FAILED;
        return;
    }
    if (ret != NULL) {
        g_variant_unref(ret);
    }
}

static void portal_call_select_devices(void) {
    char tok[96], req_path[256];
    make_request_paths("sel", tok, sizeof(tok), req_path, sizeof(req_path));
    g_portal.step = 2;

    g_portal.sub_id = g_dbus_connection_signal_subscribe(
        g_portal.conn,
        PORTAL_BUS,
        REQ_IFACE,
        "Response",
        req_path,
        NULL,
        G_DBUS_SIGNAL_FLAGS_NONE,
        on_portal_response,
        NULL,
        NULL
    );

    GVariantBuilder opts;
    g_variant_builder_init(&opts, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&opts, "{sv}", "handle_token", g_variant_new_string(tok));
    // types = 1 (KEYBOARD ONLY)
    g_variant_builder_add(&opts, "{sv}", "types", g_variant_new_uint32(1));
    // persist_mode = 2 (persist until explicitly revoked)
    g_variant_builder_add(&opts, "{sv}", "persist_mode", g_variant_new_uint32(2));
    if (g_portal.saved_token[0] != '\0') {
        g_variant_builder_add(&opts, "{sv}", "restore_token", g_variant_new_string(g_portal.saved_token));
    }

    g_dbus_connection_call(
        g_portal.conn,
        PORTAL_BUS,
        PORTAL_PATH,
        PORTAL_IFACE,
        "SelectDevices",
        g_variant_new("(oa{sv})", g_portal.session_handle, &opts),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        15000,
        NULL,
        on_dbus_call_done,
        NULL
    );
}

static void portal_call_start(void) {
    char tok[96], req_path[256];
    make_request_paths("start", tok, sizeof(tok), req_path, sizeof(req_path));
    g_portal.step = 3;

    g_portal.sub_id = g_dbus_connection_signal_subscribe(
        g_portal.conn,
        PORTAL_BUS,
        REQ_IFACE,
        "Response",
        req_path,
        NULL,
        G_DBUS_SIGNAL_FLAGS_NONE,
        on_portal_response,
        NULL,
        NULL
    );

    GVariantBuilder opts;
    g_variant_builder_init(&opts, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&opts, "{sv}", "handle_token", g_variant_new_string(tok));

    g_dbus_connection_call(
        g_portal.conn,
        PORTAL_BUS,
        PORTAL_PATH,
        PORTAL_IFACE,
        "Start",
        g_variant_new("(osa{sv})", g_portal.session_handle, "", &opts),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        15000,
        NULL,
        on_dbus_call_done,
        NULL
    );
}

int32_t bv_portal_start_async(const char *saved_token_cstr) {
    // Cleanly tear down any previous session before starting or re-authorizing.
    bv_portal_close();
    memset(&g_portal, 0, sizeof(g_portal));

    GError *err = NULL;
    g_portal.conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (err != NULL || g_portal.conn == NULL) {
        if (err) {
            fprintf(stderr, "[bloody_voice][portal] session D-Bus connect failed: %s\n", err->message);
            g_error_free(err);
        }
        g_portal.state = BV_PORTAL_FAILED;
        return -1;
    }

    const char *uniq = g_dbus_connection_get_unique_name(g_portal.conn);
    if (!uniq || uniq[0] != ':') {
        g_portal.state = BV_PORTAL_FAILED;
        return -1;
    }
    size_t j = 0;
    for (size_t i = 1; uniq[i] != '\0' && j + 1 < sizeof(g_portal.sender_token); i++) {
        g_portal.sender_token[j++] = (uniq[i] == '.') ? '_' : uniq[i];
    }
    g_portal.sender_token[j] = '\0';

    if (saved_token_cstr && saved_token_cstr[0]) {
        strncpy(g_portal.saved_token, saved_token_cstr, sizeof(g_portal.saved_token) - 1);
        g_portal.saved_token[sizeof(g_portal.saved_token) - 1] = '\0';
    }

    char tok[96], sess_tok[96], req_path[256];
    make_request_paths("create", tok, sizeof(tok), req_path, sizeof(req_path));
    snprintf(sess_tok, sizeof(sess_tok), "bv_sess_%u_%u", (unsigned)getpid(), (unsigned)g_global_seq);

    g_portal.state = BV_PORTAL_PENDING;
    g_portal.step = 1;

    g_portal.sub_id = g_dbus_connection_signal_subscribe(
        g_portal.conn,
        PORTAL_BUS,
        REQ_IFACE,
        "Response",
        req_path,
        NULL,
        G_DBUS_SIGNAL_FLAGS_NONE,
        on_portal_response,
        NULL,
        NULL
    );

    GVariantBuilder opts;
    g_variant_builder_init(&opts, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&opts, "{sv}", "handle_token", g_variant_new_string(tok));
    g_variant_builder_add(&opts, "{sv}", "session_handle_token", g_variant_new_string(sess_tok));

    g_dbus_connection_call(
        g_portal.conn,
        PORTAL_BUS,
        PORTAL_PATH,
        PORTAL_IFACE,
        "CreateSession",
        g_variant_new("(a{sv})", &opts),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        15000,
        NULL,
        on_dbus_call_done,
        NULL
    );

    return 0;
}

int32_t bv_portal_poll(void) {
    while (g_main_context_iteration(NULL, FALSE)) {
        // Pump pending D-Bus async callbacks & Response signals non-blockingly.
    }
    return g_portal.state;
}

int32_t bv_portal_take_token(uint8_t *buf, size_t len) {
    if (!g_portal.has_new_token || buf == NULL || len == 0) {
        return 0;
    }
    size_t n = strlen(g_portal.new_token);
    if (n > len) n = len;
    memcpy(buf, g_portal.new_token, n);
    g_portal.has_new_token = 0;
    return (int32_t)n;
}

static int32_t codepoint_to_keysym(gunichar cp) {
    if (cp == '\n' || cp == '\r') return 0xFF0D; // XK_Return
    if (cp == '\t') return 0xFF09;               // XK_Tab
    if (cp >= 0x20 && cp <= 0x7E) return (int32_t)cp;
    if (cp >= 0xA0 && cp <= 0x10FFFF) return (int32_t)(0x01000000u | (uint32_t)cp);
    return 0;
}

static int send_keysym_event_sync(int32_t keysym, guint32 state) {
    GVariantBuilder empty;
    g_variant_builder_init(&empty, G_VARIANT_TYPE_VARDICT);
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_sync(
        g_portal.conn,
        PORTAL_BUS,
        PORTAL_PATH,
        PORTAL_IFACE,
        "NotifyKeyboardKeysym",
        g_variant_new("(oa{sv}iu)", g_portal.session_handle, &empty, keysym, state),
        NULL,
        G_DBUS_CALL_FLAGS_NO_AUTO_START,
        2000,
        NULL,
        &err
    );
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][portal] NotifyKeyboardKeysym(0x%x, %u) failed: %s\n", (unsigned)keysym, (unsigned)state, err->message);
        g_error_free(err);
        g_portal.state = BV_PORTAL_FAILED;
        return -1;
    }
    if (ret != NULL) {
        g_variant_unref(ret);
    }
    return 0;
}

int32_t bv_portal_type_utf8(const char *utf8_cstr) {
    if (g_portal.state != BV_PORTAL_READY || g_portal.conn == NULL || g_portal.session_handle[0] == '\0') {
        return -1;
    }
    if (utf8_cstr == NULL || utf8_cstr[0] == '\0') {
        return 0;
    }
    if (!g_utf8_validate(utf8_cstr, -1, NULL)) {
        return -1;
    }

    const char *p = utf8_cstr;
    while (*p != '\0') {
        gunichar cp = g_utf8_get_char(p);
        p = g_utf8_next_char(p);
        int32_t ks = codepoint_to_keysym(cp);
        if (ks == 0) continue;
        if (send_keysym_event_sync(ks, 1u) != 0) return -1;
        if (send_keysym_event_sync(ks, 0u) != 0) return -1;
        g_usleep(2000);
    }
    return 0;
}

static int send_keycode_event_sync(int32_t keycode, guint32 state) {
    GVariantBuilder empty;
    g_variant_builder_init(&empty, G_VARIANT_TYPE_VARDICT);
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_sync(
        g_portal.conn,
        PORTAL_BUS,
        PORTAL_PATH,
        PORTAL_IFACE,
        "NotifyKeyboardKeycode",
        g_variant_new("(oa{sv}iu)", g_portal.session_handle, &empty, keycode, state),
        NULL,
        G_DBUS_CALL_FLAGS_NO_AUTO_START,
        2000,
        NULL,
        &err
    );
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][portal] NotifyKeyboardKeycode(%d, %u) failed: %s\n", keycode, (unsigned)state, err->message);
        g_error_free(err);
        g_portal.state = BV_PORTAL_FAILED;
        return -1;
    }
    if (ret != NULL) {
        g_variant_unref(ret);
    }
    return 0;
}

int32_t bv_portal_send_paste(int32_t is_terminal) {
    if (g_portal.state != BV_PORTAL_READY || g_portal.conn == NULL || g_portal.session_handle[0] == '\0') {
        return -1;
    }
    // Linux evdev keycodes: KEY_LEFTCTRL=29, KEY_LEFTSHIFT=42, KEY_V=47
    // Always release pressed modifier keys on any failure so Ctrl/Shift can NEVER get stuck!
    int rc = 0;
    int ctrl_down = 0;
    int shift_down = 0;

    if (send_keycode_event_sync(29, 1u) != 0) return -1;
    ctrl_down = 1;
    if (is_terminal) {
        if (send_keycode_event_sync(42, 1u) != 0) {
            rc = -1;
            goto cleanup;
        }
        shift_down = 1;
    }
    g_usleep(6000);
    if (send_keycode_event_sync(47, 1u) != 0) {
        rc = -1;
        goto cleanup;
    }
    g_usleep(6000);
    if (send_keycode_event_sync(47, 0u) != 0) {
        rc = -1;
    }

cleanup:
    if (shift_down) {
        (void)send_keycode_event_sync(42, 0u);
    }
    if (ctrl_down) {
        (void)send_keycode_event_sync(29, 0u);
    }
    return rc;
}

void bv_portal_close(void) {
    clear_subscription();
    if (g_portal.conn != NULL && g_portal.session_handle[0] != '\0') {
        GError *err = NULL;
        GVariant *ret = g_dbus_connection_call_sync(
            g_portal.conn,
            PORTAL_BUS,
            g_portal.session_handle,
            SESS_IFACE,
            "Close",
            NULL,
            NULL,
            G_DBUS_CALL_FLAGS_NONE,
            1000,
            NULL,
            &err
        );
        if (ret) g_variant_unref(ret);
        if (err) g_error_free(err);
    }
    if (g_portal.conn != NULL) {
        g_object_unref(g_portal.conn);
        g_portal.conn = NULL;
    }
    g_portal.state = BV_PORTAL_IDLE;
    g_portal.session_handle[0] = '\0';
}
