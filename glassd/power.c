/* Battery and power, event driven over D-Bus (no polling):
 *  - low battery alerts at 20, 10 and 5 %, "fully charged", a sound when the charger goes in or out
 *  - Low Power Mode: power-profiles-daemon's power-saver profile, turned on by itself at 20 % when
 *    power.autoLow is set, and back off when the charger returns
 *  - a low battery alert for Bluetooth headphones, mice and keyboards at 20 % (power.accessories)
 *  - the shutdown/restart/log out dialog with macOS's 60 second countdown: `glassd power off|restart|logout|sleep` */
#include "common.h"

static GDBusProxy *battery, *profiles;
static int last_state = -1, warned = 100, auto_low;

static void post(const char *icon, const char *summary, const char *body, int urgent) {
    notify_post("Battery", icon, summary, body, urgent);
}

static void battery_changed(void) {
    GVariant *pv = battery ? g_dbus_proxy_get_cached_property(battery, "Percentage") : NULL;
    GVariant *sv = battery ? g_dbus_proxy_get_cached_property(battery, "State") : NULL;
    GVariant *tv = battery ? g_dbus_proxy_get_cached_property(battery, "IsPresent") : NULL;
    double pct = pv ? g_variant_get_double(pv) : 100;
    int state = sv ? (int)g_variant_get_uint32(sv) : 0, present = tv ? g_variant_get_boolean(tv) : 0;
    if (pv) g_variant_unref(pv);
    if (sv) g_variant_unref(sv);
    if (tv) g_variant_unref(tv);
    if (!present) return;
    if (last_state >= 0 && state != last_state) {
        int was_on = last_state == 1 || last_state == 4, on = state == 1 || state == 4;
        if (on != was_on && cfg_bool("power.sounds", 1))
            run(on ? "canberra-gtk-play -i power-plug 2>/dev/null" : "canberra-gtk-play -i power-unplug 2>/dev/null");
        if (on) {
            warned = 100;
            if (auto_low) { power_low_set(0); auto_low = 0; }
        }
        if (state == 4 && last_state == 1 && cfg_bool("power.fullAlert", 1)) post("battery-full-charged", "Battery Fully Charged", "You can unplug your charger.", 0);
    }
    last_state = state;
    if (state == 2) {                                   /* discharging */
        static const int levels[] = { 20, 10, 5 };
        guint i;
        for (i = 0; i < G_N_ELEMENTS(levels); i++) {
            if (pct <= levels[i] && warned > levels[i]) {
                char *b = g_strdup_printf("%d%% battery remaining.%s", (int)pct,
                                          levels[i] == 20 && cfg_bool("power.autoLow", 1) && !power_low_get() ? " Low Power Mode is now on." : levels[i] <= 10 ? " Plug in soon." : "");
                warned = levels[i];
                if (levels[i] == 20 && cfg_bool("power.autoLow", 1) && !power_low_get()) { power_low_set(1); auto_low = 1; }
                post(levels[i] <= 10 ? "battery-caution" : "battery-low", levels[i] <= 10 ? "Battery Very Low" : "Low Battery", b, levels[i] <= 5);
                g_free(b);
            }
        }
    }
}

static void props(GDBusProxy *p, GVariant *changed, GStrv inv, gpointer u) { (void)p; (void)changed; (void)inv; (void)u; battery_changed(); }

int power_low_get(void) {
    GVariant *v = profiles ? g_dbus_proxy_get_cached_property(profiles, "ActiveProfile") : NULL;
    int r = v && !strcmp(g_variant_get_string(v, NULL), "power-saver");
    if (v) g_variant_unref(v);
    return r;
}

void power_low_set(int on) {
    const char *want = on ? "power-saver" : cfg_str("power.normalProfile", "balanced");
    if (!profiles) return;
    if (!on) {                                           /* "balanced" might not exist on every machine */
        GVariant *all = g_dbus_proxy_get_cached_property(profiles, "Profiles");
        int found = 0;
        if (all) {
            GVariantIter it;
            GVariant *d;
            g_variant_iter_init(&it, all);
            while ((d = g_variant_iter_next_value(&it))) {
                const char *name = NULL;
                if (g_variant_lookup(d, "Profile", "&s", &name) && !strcmp(name, want)) found = 1;
                g_variant_unref(d);
            }
            g_variant_unref(all);
        }
        if (!found) want = "balanced";
    } else {
        GVariant *cur = g_dbus_proxy_get_cached_property(profiles, "ActiveProfile");
        if (cur && strcmp(g_variant_get_string(cur, NULL), "power-saver")) cfg_set_str("power.normalProfile", g_variant_get_string(cur, NULL));
        if (cur) g_variant_unref(cur);
    }
    g_dbus_connection_call(g_dbus_proxy_get_connection(profiles), g_dbus_proxy_get_name(profiles), g_dbus_proxy_get_object_path(profiles),
                           "org.freedesktop.DBus.Properties", "Set",
                           g_variant_new("(ssv)", g_dbus_proxy_get_interface_name(profiles), "ActiveProfile", g_variant_new_string(want)),
                           NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

static void got_profiles(GObject *s, GAsyncResult *r, gpointer u) {
    (void)s; (void)u;
    profiles = g_dbus_proxy_new_for_bus_finish(r, NULL);
    if (profiles && !g_dbus_proxy_get_name_owner(profiles)) g_clear_object(&profiles);
    if (!profiles)                                      /* older power-profiles-daemon name */
        profiles = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, NULL, "net.hadess.PowerProfiles",
                                                 "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles", NULL, NULL);
}

static void got_battery(GObject *s, GAsyncResult *r, gpointer u) {
    (void)s; (void)u;
    battery = g_dbus_proxy_new_for_bus_finish(r, NULL);
    if (!battery) return;
    g_signal_connect(battery, "g-properties-changed", G_CALLBACK(props), NULL);
    battery_changed();
}

/* ───────────── accessories (AirPods, mice, keyboards) ───────────── */

static GHashTable *acc_warned;                 /* device path -> 1 once warned, until it charges again */

static void accessory_changed(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                              const char *signal, GVariant *params, gpointer u) {
    GVariant *changed = NULL;
    double pct;
    (void)sender; (void)iface; (void)signal; (void)u;
    if (!cfg_bool("power.accessories", 1) || strstr(path, "DisplayDevice") || strstr(path, "battery_BAT") || strstr(path, "line_power")) return;
    g_variant_get(params, "(&s@a{sv}@as)", NULL, &changed, NULL);
    if (g_variant_lookup(changed, "Percentage", "d", &pct)) {
        if (!acc_warned) acc_warned = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        if (pct > 25) g_hash_table_remove(acc_warned, path);
        else if (pct > 0 && pct <= 20 && !g_hash_table_contains(acc_warned, path)) {
            GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.UPower", path, "org.freedesktop.DBus.Properties", "Get",
                                                      g_variant_new("(ss)", "org.freedesktop.UPower.Device", "Model"),
                                                      G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
            GVariant *v = NULL;
            const char *model = "Your accessory";
            char *head, *body;
            if (r) { g_variant_get(r, "(v)", &v); if (v && *g_variant_get_string(v, NULL)) model = g_variant_get_string(v, NULL); }
            head = g_strdup_printf("%s Battery Low", model);
            body = g_strdup_printf("%.0f%% remaining", pct);
            notify_post("Bluetooth", "battery-caution-symbolic", head, body, 0);
            g_hash_table_add(acc_warned, g_strdup(path));
            g_free(head); g_free(body);
            if (v) g_variant_unref(v);
            if (r) g_variant_unref(r);
        }
    }
    g_variant_unref(changed);
}

void power_init(void) {
    static GDBusConnection *sys;                   /* kept: the subscription lives as long as the connection */
    sys = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
    if (sys) {          /* one match rule for every UPower device; nothing runs until one of them changes */
        g_dbus_connection_signal_subscribe(sys, "org.freedesktop.UPower", "org.freedesktop.DBus.Properties", "PropertiesChanged", NULL,
                                           "org.freedesktop.UPower.Device", G_DBUS_SIGNAL_FLAGS_NONE, accessory_changed, NULL, NULL);
    }
    g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, NULL, "org.freedesktop.UPower",
                             "/org/freedesktop/UPower/devices/DisplayDevice", "org.freedesktop.UPower.Device", NULL, got_battery, NULL);
    g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, NULL, "org.freedesktop.UPower.PowerProfiles",
                             "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles", NULL, got_profiles, NULL);
}

/* ───────────── the shutdown dialog ───────────── */

#define DW 300.0
#define DH 222.0

static GtkWidget *dlg, *dlg_area;
static int dlg_kind, dlg_left, dlg_hot = -1;
static guint dlg_timer;
enum { K_OFF, K_RESTART, K_LOGOUT, K_SLEEP };
static const char *dlg_q[] = { "Are you sure you want to shut down your computer now?", "Are you sure you want to restart your computer now?",
                               "Are you sure you want to quit all applications and log out now?", "Put your computer to sleep now?" };
static const char *dlg_verb[] = { "shut down", "restart", "log out", "sleep" };
static const char *dlg_btn[] = { "Shut Down", "Restart", "Log Out", "Sleep" };

static void dlg_close(void) {
    if (dlg_timer) g_source_remove(dlg_timer);
    dlg_timer = 0;
    if (dlg) { gtk_widget_destroy(dlg); dlg = dlg_area = NULL; trim_later(); }
}

static void dlg_go(void) {
    int k = dlg_kind;
    dlg_close();
    switch (k) {
    case K_OFF:     run("systemctl poweroff"); break;
    case K_RESTART: run("systemctl reboot"); break;
    case K_LOGOUT:  hypr_dispatch("hl.dsp.exit()"); break;
    case K_SLEEP:   run("systemctl suspend"); break;
    }
}

static gboolean dlg_tick(gpointer u) {
    (void)u;
    if (--dlg_left <= 0) { dlg_timer = 0; dlg_go(); return G_SOURCE_REMOVE; }
    gtk_widget_queue_draw(dlg_area);
    return G_SOURCE_CONTINUE;
}

static void dlg_button(cairo_t *cr, double x, double y, double w, const char *label, int primary, int hot) {
    double r, g, b;
    accent(&r, &g, &b);
    rrect(cr, x, y, w, 28, 8);
    if (primary) cairo_set_source_rgba(cr, r, g, b, hot ? 1 : 0.9);
    else cairo_set_source_rgba(cr, 1, 1, 1, hot ? 0.26 : 0.15);
    cairo_fill(cr);
    text(cr, label, x + w / 2, y + 6, 12.5, 600, 0.97, w - 8, 1);
}

static gboolean dlg_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    GdkPixbuf *logo;
    char *sub;
    (void)u;
    double x = (gtk_widget_get_allocated_width(w) - DW) / 2, y = (gtk_widget_get_allocated_height(w) - DH) / 2.4;
    cairo_set_source_rgba(cr, 0, 0, 0, 0.25);
    cairo_paint(cr);
    glass(cr, x, y, DW, DH, 18, 0.7);
    logo = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), dlg_kind == K_SLEEP ? "system-suspend" : dlg_kind == K_LOGOUT ? "system-log-out" : "system-shutdown",
                                    96, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    if (logo) {
        cairo_save(cr);
        cairo_translate(cr, x + DW / 2 - 24, y + 18);
        cairo_scale(cr, 0.5, 0.5);
        gdk_cairo_set_source_pixbuf(cr, logo, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        g_object_unref(logo);
    }
    {
        PangoLayout *l = gtk_widget_create_pango_layout(w, dlg_q[dlg_kind]);
        PangoFontDescription *f = pango_font_description_from_string(UI_FONT " Bold 10");
        int tw, th;
        pango_font_description_set_absolute_size(f, 13 * PANGO_SCALE);
        pango_layout_set_font_description(l, f);
        pango_layout_set_width(l, (DW - 40) * PANGO_SCALE);
        pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        pango_layout_get_pixel_size(l, &tw, &th);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.97);
        cairo_move_to(cr, x + 20, y + 76);
        pango_cairo_show_layout(cr, l);
        pango_font_description_free(f);
        g_object_unref(l);
    }
    sub = g_strdup_printf("If you do nothing, the computer will %s automatically in %d second%s.", dlg_verb[dlg_kind], dlg_left, dlg_left == 1 ? "" : "s");
    {
        PangoLayout *l = gtk_widget_create_pango_layout(w, sub);
        PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
        pango_font_description_set_absolute_size(f, 11 * PANGO_SCALE);
        pango_layout_set_font_description(l, f);
        pango_layout_set_width(l, (DW - 40) * PANGO_SCALE);
        pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.65);
        cairo_move_to(cr, x + 20, y + 120);
        pango_cairo_show_layout(cr, l);
        pango_font_description_free(f);
        g_object_unref(l);
    }
    g_free(sub);
    dlg_button(cr, x + 16, y + DH - 46, (DW - 40) / 2, "Cancel", 0, dlg_hot == 0);
    dlg_button(cr, x + 24 + (DW - 40) / 2, y + DH - 46, (DW - 40) / 2, dlg_btn[dlg_kind], 1, dlg_hot == 1);
    return FALSE;
}

static int dlg_hit(double ex, double ey) {
    double x = (gtk_widget_get_allocated_width(dlg_area) - DW) / 2, y = (gtk_widget_get_allocated_height(dlg_area) - DH) / 2.4;
    if (ey < y + DH - 46 || ey > y + DH - 18) return -1;
    if (ex >= x + 16 && ex <= x + 16 + (DW - 40) / 2) return 0;
    if (ex >= x + 24 + (DW - 40) / 2 && ex <= x + DW - 16) return 1;
    return -1;
}

static gboolean dlg_motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    int h = dlg_hit(e->x, e->y);
    (void)w; (void)u;
    if (h != dlg_hot) { dlg_hot = h; gtk_widget_queue_draw(dlg_area); }
    return TRUE;
}

static gboolean dlg_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int h = dlg_hit(e->x, e->y);
    (void)w; (void)u;
    if (h == 0) dlg_close();
    else if (h == 1) dlg_go();
    return TRUE;
}

static gboolean dlg_key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Escape) dlg_close();
    else if (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) dlg_go();
    return TRUE;
}

void power_command(const char *what) {
    int i;
    if (!what) return;
    dlg_close();
    if (!strcmp(what, "off")) dlg_kind = K_OFF;
    else if (!strcmp(what, "restart")) dlg_kind = K_RESTART;
    else if (!strcmp(what, "logout")) dlg_kind = K_LOGOUT;
    else if (!strcmp(what, "sleep")) dlg_kind = K_SLEEP;
    else if (!strcmp(what, "low")) { power_low_set(!power_low_get()); return; }
    else return;
    panel_close();
    dlg_left = 60;
    dlg_hot = -1;
    dlg = layer_window("glassd-dialog", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(dlg), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(dlg), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(dlg), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    dlg_area = gtk_drawing_area_new();
    gtk_widget_add_events(dlg_area, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK);
    g_signal_connect(dlg_area, "draw", G_CALLBACK(dlg_draw), NULL);
    g_signal_connect(dlg_area, "motion-notify-event", G_CALLBACK(dlg_motion), NULL);
    g_signal_connect(dlg_area, "button-press-event", G_CALLBACK(dlg_press), NULL);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(dlg_key), NULL);
    gtk_container_add(GTK_CONTAINER(dlg), dlg_area);
    gtk_widget_show_all(dlg);
    dlg_timer = g_timeout_add_seconds(1, dlg_tick, NULL);
}
