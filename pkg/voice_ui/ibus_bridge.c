// Native Linux IBus Input Method Engine D-Bus bridge for bloody-voice.
// Connects directly to ibus-daemon over its Unix D-Bus socket using GLib/GIO (no libibus-dev, no Python, no sudo!).
// Supports live underlined pre-edit text right at the cursor (UpdatePreeditText) + atomic full-UTF-8 CommitText!

#include <gio/gio.h>
#include <glib.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#define IBUS_BUS_NAME     "org.freedesktop.IBus"
#define IBUS_OBJ_PATH     "/org/freedesktop/IBus"
#define IBUS_IFACE        "org.freedesktop.IBus"
#define IBUS_FACTORY_PATH "/org/freedesktop/IBus/Factory"
#define IBUS_ENGINE_PATH  "/org/freedesktop/IBus/Engine/1"
#define IBUS_COMP_NAME    "org.freedesktop.IBus.BloodyVoice"
#define IBUS_ENGINE_NAME  "bloody-voice"

static const char *FACTORY_XML =
    "<node>"
    "  <interface name='org.freedesktop.IBus.Factory'>"
    "    <method name='CreateEngine'>"
    "      <arg type='s' name='name' direction='in'/>"
    "      <arg type='o' name='path' direction='out'/>"
    "    </method>"
    "  </interface>"
    "  <interface name='org.freedesktop.IBus.Service'>"
    "    <method name='Destroy'/>"
    "  </interface>"
    "</node>";

static const char *ENGINE_XML =
    "<node>"
    "  <interface name='org.freedesktop.IBus.Engine'>"
    "    <method name='ProcessKeyEvent'>"
    "      <arg type='u' name='keyval' direction='in'/>"
    "      <arg type='u' name='keycode' direction='in'/>"
    "      <arg type='u' name='state' direction='in'/>"
    "      <arg type='b' name='handled' direction='out'/>"
    "    </method>"
    "    <method name='FocusIn'/>"
    "    <method name='FocusInId'>"
    "      <arg type='s' name='object_path' direction='in'/>"
    "      <arg type='s' name='client' direction='in'/>"
    "    </method>"
    "    <method name='FocusOut'/>"
    "    <method name='FocusOutId'>"
    "      <arg type='s' name='object_path' direction='in'/>"
    "    </method>"
    "    <method name='Reset'/>"
    "    <method name='Enable'/>"
    "    <method name='Disable'/>"
    "    <method name='SetCapabilities'>"
    "      <arg type='u' name='caps' direction='in'/>"
    "    </method>"
    "    <method name='SetCursorLocation'>"
    "      <arg type='i' name='x' direction='in'/>"
    "      <arg type='i' name='y' direction='in'/>"
    "      <arg type='i' name='w' direction='in'/>"
    "      <arg type='i' name='h' direction='in'/>"
    "    </method>"
    "    <method name='SetSurroundingText'>"
    "      <arg type='v' name='text' direction='in'/>"
    "      <arg type='u' name='cursor_pos' direction='in'/>"
    "      <arg type='u' name='anchor_pos' direction='in'/>"
    "    </method>"
    "    <method name='SetContentType'>"
    "      <arg type='u' name='purpose' direction='in'/>"
    "      <arg type='u' name='hints' direction='in'/>"
    "    </method>"
    "    <method name='PropertyActivate'>"
    "      <arg type='s' name='name' direction='in'/>"
    "      <arg type='u' name='state' direction='in'/>"
    "    </method>"
    "    <signal name='CommitText'>"
    "      <arg type='v' name='text'/>"
    "    </signal>"
    "    <signal name='UpdatePreeditText'>"
    "      <arg type='v' name='text'/>"
    "      <arg type='u' name='cursor_pos'/>"
    "      <arg type='b' name='visible'/>"
    "      <arg type='u' name='mode'/>"
    "    </signal>"
    "    <property name='ContentType' type='(uu)' access='write'/>"
    "    <property name='FocusId' type='(b)' access='read'/>"
    "    <property name='ActiveSurroundingText' type='(b)' access='read'/>"
    "  </interface>"
    "  <interface name='org.freedesktop.IBus.Service'>"
    "    <method name='Destroy'/>"
    "  </interface>"
    "</node>";

typedef struct {
    GDBusConnection *conn;
    GDBusNodeInfo *factory_info;
    GDBusNodeInfo *engine_info;
    guint factory_reg_id;
    guint factory_svc_reg_id;
    guint engine_reg_id;
    guint engine_svc_reg_id;
    int connected;
    int engine_created;
    int enabled;
    int focused;
    int preedit_visible;
    int activate_done;
    int activate_ok;
    int deactivate_done;
    char prev_engine[128];
} IbusCtx;

static IbusCtx g_ibus;

static GVariant *build_ibus_text_variant(const char *utf8, int with_underline) {
    GVariantBuilder text_props;
    g_variant_builder_init(&text_props, G_VARIANT_TYPE("a{sv}"));

    GVariantBuilder list_props;
    g_variant_builder_init(&list_props, G_VARIANT_TYPE("a{sv}"));

    GVariantBuilder attrs;
    g_variant_builder_init(&attrs, G_VARIANT_TYPE("av"));
    if (with_underline && utf8 && utf8[0]) {
        guint32 ulen = (guint32)g_utf8_strlen(utf8, -1);
        GVariantBuilder ap;
        g_variant_builder_init(&ap, G_VARIANT_TYPE("a{sv}"));
        // IBusAttrType.UNDERLINE = 1, IBusAttrUnderline.SINGLE = 1
        GVariant *attr = g_variant_new("(sa{sv}uuuu)", "IBusAttribute", &ap, 1u, 1u, 0u, ulen);
        g_variant_builder_add(&attrs, "v", attr);
    }
    GVariant *attr_list = g_variant_new("(sa{sv}av)", "IBusAttrList", &list_props, &attrs);
    return g_variant_new("(sa{sv}sv)", "IBusText", &text_props, utf8 ? utf8 : "", attr_list);
}

static GVariant *build_ibus_component_variant(void) {
    GVariantBuilder eng_props;
    g_variant_builder_init(&eng_props, G_VARIANT_TYPE("a{sv}"));
    GVariant *eng = g_variant_new(
        "(sa{sv}ssssssssussssssss)",
        "IBusEngineDesc",
        &eng_props,
        IBUS_ENGINE_NAME,
        "Bloody Voice",
        "Native Blood Voice Dictation",
        "en",
        "MIT",
        "Bloody Voice",
        "audio-input-microphone",
        "us",
        (guint32)0,
        "", "", "", "", "", "", "", ""
    );

    GVariantBuilder engines;
    g_variant_builder_init(&engines, G_VARIANT_TYPE("av"));
    g_variant_builder_add(&engines, "v", eng);

    GVariantBuilder obs_paths;
    g_variant_builder_init(&obs_paths, G_VARIANT_TYPE("av"));

    GVariantBuilder comp_props;
    g_variant_builder_init(&comp_props, G_VARIANT_TYPE("a{sv}"));

    return g_variant_new(
        "(sa{sv}ssssssssavav)",
        "IBusComponent",
        &comp_props,
        IBUS_COMP_NAME,
        "Bloody Voice",
        "0.0.1",
        "MIT",
        "Bloody Voice",
        "",
        "",
        "bloody-voice",
        &obs_paths,
        &engines
    );
}

static void on_factory_call(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *object_path,
    const gchar *interface_name,
    const gchar *method_name,
    GVariant *parameters,
    GDBusMethodInvocation *invocation,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)object_path; (void)interface_name; (void)parameters; (void)user_data;
    if (strcmp(method_name, "CreateEngine") == 0) {
        g_ibus.engine_created = 1;
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", IBUS_ENGINE_PATH));
        return;
    }
    if (strcmp(method_name, "Destroy") == 0) {
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    g_dbus_method_invocation_return_value(invocation, NULL);
}

static void on_engine_call(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *object_path,
    const gchar *interface_name,
    const gchar *method_name,
    GVariant *parameters,
    GDBusMethodInvocation *invocation,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)object_path; (void)interface_name; (void)parameters; (void)user_data;
    if (strcmp(method_name, "ProcessKeyEvent") == 0) {
        // Always pass physical keyboard input straight through untouched!
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(b)", FALSE));
        return;
    }
    if (strcmp(method_name, "Enable") == 0) {
        g_ibus.enabled = 1;
    } else if (strcmp(method_name, "Disable") == 0) {
        g_ibus.enabled = 0;
        g_ibus.preedit_visible = 0;
    } else if (strcmp(method_name, "FocusIn") == 0 || strcmp(method_name, "FocusInId") == 0) {
        g_ibus.focused = 1;
    } else if (strcmp(method_name, "FocusOut") == 0 || strcmp(method_name, "FocusOutId") == 0) {
        g_ibus.focused = 0;
        g_ibus.preedit_visible = 0;
    } else if (strcmp(method_name, "Reset") == 0) {
        g_ibus.preedit_visible = 0;
    }
    g_dbus_method_invocation_return_value(invocation, NULL);
}

static GVariant *on_engine_get_prop(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *object_path,
    const gchar *interface_name,
    const gchar *property_name,
    GError **error,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)object_path; (void)interface_name; (void)error; (void)user_data;
    if (strcmp(property_name, "FocusId") == 0) {
        return g_variant_new("(b)", TRUE);
    }
    if (strcmp(property_name, "ActiveSurroundingText") == 0) {
        return g_variant_new("(b)", FALSE);
    }
    return NULL;
}

static gboolean on_engine_set_prop(
    GDBusConnection *conn,
    const gchar *sender,
    const gchar *object_path,
    const gchar *interface_name,
    const gchar *property_name,
    GVariant *value,
    GError **error,
    gpointer user_data
) {
    (void)conn; (void)sender; (void)object_path; (void)interface_name; (void)property_name; (void)value; (void)error; (void)user_data;
    return TRUE;
}

static const GDBusInterfaceVTable g_factory_vtable = { on_factory_call, NULL, NULL, {0} };
static const GDBusInterfaceVTable g_engine_vtable = { on_engine_call, on_engine_get_prop, on_engine_set_prop, {0} };

static void read_current_global_engine(char *out_buf, size_t out_sz) {
    if (!g_ibus.conn || !out_buf || out_sz == 0) return;
    out_buf[0] = '\0';
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_sync(
        g_ibus.conn,
        IBUS_BUS_NAME,
        IBUS_OBJ_PATH,
        "org.freedesktop.DBus.Properties",
        "Get",
        g_variant_new("(ss)", IBUS_IFACE, "GlobalEngine"),
        G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE,
        1000,
        NULL,
        &err
    );
    if (err != NULL) {
        g_error_free(err);
        return;
    }
    if (ret != NULL) {
        GVariant *outer_v = NULL;
        g_variant_get(ret, "(v)", &outer_v);
        if (outer_v != NULL) {
            GVariant *inner = g_variant_is_of_type(outer_v, G_VARIANT_TYPE_VARIANT)
                ? g_variant_get_variant(outer_v)
                : g_variant_ref(outer_v);
            if (inner != NULL && g_variant_is_of_type(inner, G_VARIANT_TYPE_TUPLE) && g_variant_n_children(inner) >= 3) {
                GVariant *name_v = g_variant_get_child_value(inner, 2);
                if (name_v && g_variant_is_of_type(name_v, G_VARIANT_TYPE_STRING)) {
                    const char *name = g_variant_get_string(name_v, NULL);
                    if (name && name[0]) {
                        strncpy(out_buf, name, out_sz - 1);
                        out_buf[out_sz - 1] = '\0';
                    }
                }
                if (name_v) g_variant_unref(name_v);
            }
            if (inner) g_variant_unref(inner);
            g_variant_unref(outer_v);
        }
        g_variant_unref(ret);
    }
}

static void on_set_engine_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    (void)user_data;
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
    g_ibus.activate_done = 1;
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][ibus] SetGlobalEngine failed: %s\n", err->message);
        g_error_free(err);
        g_ibus.activate_ok = 0;
        return;
    }
    if (ret) g_variant_unref(ret);
    g_ibus.activate_ok = 1;
}

void bv_ibus_close(void);

int32_t bv_ibus_connect(const char *addr_cstr) {
    bv_ibus_close();
    memset(&g_ibus, 0, sizeof(g_ibus));
    if (!addr_cstr || !addr_cstr[0]) {
        return -1;
    }

    GError *err = NULL;
    g_ibus.conn = g_dbus_connection_new_for_address_sync(
        addr_cstr,
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
        NULL,
        NULL,
        &err
    );
    if (err != NULL || g_ibus.conn == NULL) {
        if (err) {
            fprintf(stderr, "[bloody_voice][ibus] connect failed: %s\n", err->message);
            g_error_free(err);
        }
        return -1;
    }
    g_dbus_connection_set_exit_on_close(g_ibus.conn, FALSE);

    g_ibus.factory_info = g_dbus_node_info_new_for_xml(FACTORY_XML, &err);
    if (err != NULL || !g_ibus.factory_info) {
        if (err) g_error_free(err);
        bv_ibus_close();
        return -1;
    }
    g_ibus.engine_info = g_dbus_node_info_new_for_xml(ENGINE_XML, &err);
    if (err != NULL || !g_ibus.engine_info) {
        if (err) g_error_free(err);
        bv_ibus_close();
        return -1;
    }

    g_ibus.factory_reg_id = g_dbus_connection_register_object(
        g_ibus.conn,
        IBUS_FACTORY_PATH,
        g_ibus.factory_info->interfaces[0],
        &g_factory_vtable,
        NULL,
        NULL,
        &err
    );
    if (err != NULL || g_ibus.factory_reg_id == 0) {
        if (err) g_error_free(err);
        bv_ibus_close();
        return -1;
    }
    g_ibus.factory_svc_reg_id = g_dbus_connection_register_object(
        g_ibus.conn,
        IBUS_FACTORY_PATH,
        g_ibus.factory_info->interfaces[1],
        &g_factory_vtable,
        NULL,
        NULL,
        NULL
    );

    g_ibus.engine_reg_id = g_dbus_connection_register_object(
        g_ibus.conn,
        IBUS_ENGINE_PATH,
        g_ibus.engine_info->interfaces[0],
        &g_engine_vtable,
        NULL,
        NULL,
        &err
    );
    if (err != NULL || g_ibus.engine_reg_id == 0) {
        if (err) g_error_free(err);
        bv_ibus_close();
        return -1;
    }
    g_ibus.engine_svc_reg_id = g_dbus_connection_register_object(
        g_ibus.conn,
        IBUS_ENGINE_PATH,
        g_ibus.engine_info->interfaces[1],
        &g_engine_vtable,
        NULL,
        NULL,
        NULL
    );

    // Request well-known IBus component name on the IBus bus.
    GVariant *req_ret = g_dbus_connection_call_sync(
        g_ibus.conn,
        "org.freedesktop.DBus",
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
        "RequestName",
        g_variant_new("(su)", IBUS_COMP_NAME, 0u),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        1500,
        NULL,
        &err
    );
    if (req_ret) g_variant_unref(req_ret);
    if (err) {
        g_error_free(err);
        err = NULL;
    }

    // Dynamically register the Bloody Voice engine component with ibus-daemon (no sudo, no XML file needed!).
    GVariant *comp = build_ibus_component_variant();
    GVariant *reg_ret = g_dbus_connection_call_sync(
        g_ibus.conn,
        IBUS_BUS_NAME,
        IBUS_OBJ_PATH,
        IBUS_IFACE,
        "RegisterComponent",
        g_variant_new("(v)", comp),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        2000,
        NULL,
        &err
    );
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][ibus] RegisterComponent failed: %s\n", err->message);
        g_error_free(err);
        bv_ibus_close();
        return -1;
    }
    if (reg_ret) g_variant_unref(reg_ret);

    read_current_global_engine(g_ibus.prev_engine, sizeof(g_ibus.prev_engine));
    if (g_ibus.prev_engine[0] == '\0' || strcmp(g_ibus.prev_engine, IBUS_ENGINE_NAME) == 0) {
        strcpy(g_ibus.prev_engine, "xkb:us::eng");
    }

    g_ibus.connected = 1;
    return 0;
}

int32_t bv_ibus_activate(void) {
    if (!g_ibus.connected || !g_ibus.conn || g_dbus_connection_is_closed(g_ibus.conn)) {
        return -1;
    }
    if (g_ibus.enabled) {
        return 0;
    }

    char cur[128];
    read_current_global_engine(cur, sizeof(cur));
    if (cur[0] != '\0' && strcmp(cur, IBUS_ENGINE_NAME) != 0) {
        strncpy(g_ibus.prev_engine, cur, sizeof(g_ibus.prev_engine) - 1);
        g_ibus.prev_engine[sizeof(g_ibus.prev_engine) - 1] = '\0';
    }

    g_ibus.activate_done = 0;
    g_ibus.activate_ok = 0;
    g_ibus.focused = 0;

    // Async call + GMainContext pump prevents deadlock when ibus-daemon calls back into our Factory.CreateEngine!
    g_dbus_connection_call(
        g_ibus.conn,
        IBUS_BUS_NAME,
        IBUS_OBJ_PATH,
        IBUS_IFACE,
        "SetGlobalEngine",
        g_variant_new("(s)", IBUS_ENGINE_NAME),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        2000,
        NULL,
        on_set_engine_done,
        NULL
    );

    // Pump until SetGlobalEngine completes and give FocusIn/FocusInId ~30ms to arrive if an IME field has focus.
    int post_ticks = 0;
    for (int i = 0; i < 60; i++) {
        while (g_main_context_iteration(NULL, FALSE)) {}
        if (g_ibus.focused) {
            break;
        }
        if (g_ibus.activate_done && (g_ibus.enabled || g_ibus.engine_created)) {
            post_ticks++;
            if (post_ticks >= 10) {
                break;
            }
        }
        g_usleep(3000);
    }

    return (g_ibus.activate_ok && (g_ibus.enabled || g_ibus.engine_created)) ? 0 : -1;
}

int32_t bv_ibus_is_focused(void) {
    if (!g_ibus.connected || !g_ibus.conn || g_dbus_connection_is_closed(g_ibus.conn)) {
        return 0;
    }
    while (g_main_context_iteration(NULL, FALSE)) {}
    return (g_ibus.focused && (g_ibus.enabled || g_ibus.engine_created)) ? 1 : 0;
}

int32_t bv_ibus_set_preedit(const char *utf8_cstr) {
    if (!g_ibus.connected || !g_ibus.conn || !g_ibus.focused) {
        return -1;
    }
    if (!utf8_cstr || utf8_cstr[0] == '\0') {
        if (g_ibus.preedit_visible) {
            GVariant *empty_txt = build_ibus_text_variant("", 0);
            g_dbus_connection_emit_signal(
                g_ibus.conn,
                NULL,
                IBUS_ENGINE_PATH,
                "org.freedesktop.IBus.Engine",
                "UpdatePreeditText",
                g_variant_new("(vubu)", empty_txt, 0u, FALSE, 0u),
                NULL
            );
            g_dbus_connection_flush_sync(g_ibus.conn, NULL, NULL);
            g_ibus.preedit_visible = 0;
        }
        return 0;
    }
    if (!g_utf8_validate(utf8_cstr, -1, NULL)) {
        return -1;
    }

    guint32 ulen = (guint32)g_utf8_strlen(utf8_cstr, -1);
    GVariant *txt = build_ibus_text_variant(utf8_cstr, 1);
    GError *err = NULL;
    // Exact IBus.Engine UpdatePreeditText signal signature: (vubu) where mode=0 is IBUS_ENGINE_PREEDIT_CLEAR.
    gboolean ok = g_dbus_connection_emit_signal(
        g_ibus.conn,
        NULL,
        IBUS_ENGINE_PATH,
        "org.freedesktop.IBus.Engine",
        "UpdatePreeditText",
        g_variant_new("(vubu)", txt, ulen, TRUE, 0u),
        &err
    );
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][ibus] UpdatePreeditText failed: %s\n", err->message);
        g_error_free(err);
        return -1;
    }
    g_dbus_connection_flush_sync(g_ibus.conn, NULL, NULL);
    g_ibus.preedit_visible = 1;
    return ok ? 0 : -1;
}

int32_t bv_ibus_commit_text(const char *utf8_cstr) {
    // Only claim success when an IBus InputContext is actually focused (GTK/Firefox/Terminal).
    // Non-IME Wayland apps (Obsidian/Electron/VS Code) leave focused==0 -> return -1 so Cascade uses uinput/Portal!
    if (!g_ibus.connected || !g_ibus.conn || !g_ibus.focused) {
        return -1;
    }
    if (!utf8_cstr || utf8_cstr[0] == '\0') {
        return 0;
    }
    if (!g_utf8_validate(utf8_cstr, -1, NULL)) {
        return -1;
    }

    if (g_ibus.preedit_visible) {
        bv_ibus_set_preedit("");
    }

    GVariant *txt = build_ibus_text_variant(utf8_cstr, 0);
    GError *err = NULL;
    gboolean ok = g_dbus_connection_emit_signal(
        g_ibus.conn,
        NULL,
        IBUS_ENGINE_PATH,
        "org.freedesktop.IBus.Engine",
        "CommitText",
        g_variant_new("(v)", txt),
        &err
    );
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][ibus] CommitText failed: %s\n", err->message);
        g_error_free(err);
        return -1;
    }
    g_dbus_connection_flush_sync(g_ibus.conn, NULL, NULL);
    return ok ? 0 : -1;
}

static void on_deactivate_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    (void)user_data;
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
    g_ibus.deactivate_done = 1;
    if (err != NULL) {
        fprintf(stderr, "[bloody_voice][ibus] restore SetGlobalEngine failed: %s\n", err->message);
        g_error_free(err);
        return;
    }
    if (ret) g_variant_unref(ret);
}

int32_t bv_ibus_deactivate(void) {
    if (!g_ibus.connected || !g_ibus.conn || g_dbus_connection_is_closed(g_ibus.conn)) {
        return 0;
    }
    if (g_ibus.preedit_visible) {
        bv_ibus_set_preedit("");
    }
    if (g_ibus.prev_engine[0] != '\0') {
        g_ibus.deactivate_done = 0;
        g_dbus_connection_call(
            g_ibus.conn,
            IBUS_BUS_NAME,
            IBUS_OBJ_PATH,
            IBUS_IFACE,
            "SetGlobalEngine",
            g_variant_new("(s)", g_ibus.prev_engine),
            NULL,
            G_DBUS_CALL_FLAGS_NONE,
            2000,
            NULL,
            on_deactivate_done,
            NULL
        );
        for (int i = 0; i < 40; i++) {
            while (g_main_context_iteration(NULL, FALSE)) {}
            if (g_ibus.deactivate_done) {
                break;
            }
            g_usleep(2500);
        }
    }
    g_ibus.enabled = 0;
    g_ibus.engine_created = 0;
    return 0;
}

int32_t bv_ibus_poll(void) {
    if (!g_ibus.connected || !g_ibus.conn) {
        return -1;
    }
    if (g_dbus_connection_is_closed(g_ibus.conn)) {
        g_ibus.connected = 0;
        g_ibus.enabled = 0;
        return -1;
    }
    while (g_main_context_iteration(NULL, FALSE)) {}
    return g_ibus.enabled ? 1 : 0;
}

void bv_ibus_close(void) {
    if (g_ibus.connected && g_ibus.conn) {
        bv_ibus_deactivate();
        if (g_ibus.engine_svc_reg_id) {
            g_dbus_connection_unregister_object(g_ibus.conn, g_ibus.engine_svc_reg_id);
            g_ibus.engine_svc_reg_id = 0;
        }
        if (g_ibus.engine_reg_id) {
            g_dbus_connection_unregister_object(g_ibus.conn, g_ibus.engine_reg_id);
            g_ibus.engine_reg_id = 0;
        }
        if (g_ibus.factory_svc_reg_id) {
            g_dbus_connection_unregister_object(g_ibus.conn, g_ibus.factory_svc_reg_id);
            g_ibus.factory_svc_reg_id = 0;
        }
        if (g_ibus.factory_reg_id) {
            g_dbus_connection_unregister_object(g_ibus.conn, g_ibus.factory_reg_id);
            g_ibus.factory_reg_id = 0;
        }
        g_object_unref(g_ibus.conn);
        g_ibus.conn = NULL;
    }
    if (g_ibus.factory_info) {
        g_dbus_node_info_unref(g_ibus.factory_info);
        g_ibus.factory_info = NULL;
    }
    if (g_ibus.engine_info) {
        g_dbus_node_info_unref(g_ibus.engine_info);
        g_ibus.engine_info = NULL;
    }
    g_ibus.connected = 0;
    g_ibus.enabled = 0;
    g_ibus.engine_created = 0;
}
