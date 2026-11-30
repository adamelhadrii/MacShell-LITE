/* Desktop widgets (clock, picture, player) at the positions saved by MacShell. */
#include "common.h"

typedef struct { char *type, *src; double x, y, w, h; GdkPixbuf *pix; } Wid;

static Wid wid[16];
static int nwid;
static GPtrArray *areas, *windows;
static guint minute_source;
static double ox, oy, bw, bh;

static GDBusProxy *player;
static char *title, *artist, *status;
static GdkPixbuf *art;
static char *art_url;

static void redraw(void) {
    guint i;
    for (i = 0; areas && i < areas->len; i++) gtk_widget_queue_draw(areas->pdata[i]);
}

static void clock_face(cairo_t *cr, Wid *w) {
    GDateTime *t = g_date_time_new_now_local();
    char buf[16];
    int i, hour = g_date_time_get_hour(t) % 12, min = g_date_time_get_minute(t);
    double cx = w->x + w->w / 2, cy = w->y + w->h / 2, in = 9, r = 24;
    glass(cr, w->x, w->y, w->w, w->h, r, 0.27);
    /* sixty ticks following the rounded-square edge; brighter up to the current minute */
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 2);
    for (i = 0; i < 60; i++) {
        double a = i / 60.0 * 2 * G_PI - G_PI / 2, c = cos(a), s = sin(a);
        double k = pow(pow(fabs(c), 5) + pow(fabs(s), 5), -0.2), R = (w->w / 2 - in) * k;
        cairo_set_source_rgba(cr, 1, 1, 1, i <= min ? 0.92 : 0.38);
        cairo_move_to(cr, cx + c * R, cy + s * R);
        cairo_line_to(cr, cx + c * (R - 7), cy + s * (R - 7));
        cairo_stroke(cr);
    }
    g_snprintf(buf, sizeof buf, "%d:%02d", hour ? hour : 12, min);
    text(cr, cfg_str("widgets.clockLabel", "RIY"), cx, w->y + 24, 13, 600, 0.65, 0, 1);
    text(cr, buf, cx, cy - 32, 52, 500, 0.97, 0, 1);
    g_date_time_unref(t);
}

static void calendar_face(cairo_t *cr, Wid *w) {
    GDateTime *now = g_date_time_new_now_local(), *first;
    int today = g_date_time_get_day_of_month(now), start, days, d;
    int y = g_date_time_get_year(now), m = g_date_time_get_month(now);
    double cw = (w->w - 24) / 7, k = w->h / 167.0, r, g, b;
    char *month = g_date_time_format(now, "%B"), *up = g_utf8_strup(month, -1);
    static const char *const wd[] = { "M", "T", "W", "T", "F", "S", "S" };
    first = g_date_time_new_local(y, m, 1, 12, 0, 0);
    start = g_date_time_get_day_of_week(first) - 1;
    days = g_date_get_days_in_month(m, y);
    accent(&r, &g, &b);
    glass(cr, w->x, w->y, w->w, w->h, 24, 0.27);
    text(cr, up, w->x + 16, w->y + 12 * k, 12.5 * k, 700, 0.97, 0, 0);
    for (d = 0; d < 7; d++) text(cr, wd[d], w->x + 12 + cw * d + cw / 2, w->y + 34 * k, 9.5 * k, 600, 0.50, 0, 1);
    for (d = 1; d <= days; d++) {
        int cell = start + d - 1;
        double px = w->x + 12 + cw * (cell % 7) + cw / 2, py = w->y + (52 + 18.5 * (cell / 7)) * k;
        char n[4];
        g_snprintf(n, sizeof n, "%d", d);
        if (d == today) {
            cairo_arc(cr, px, py + 7 * k, 9 * k, 0, 2 * G_PI);
            cairo_set_source_rgb(cr, r, g, b);
            cairo_fill(cr);
        }
        text(cr, n, px, py, 10.5 * k, d == today ? 700 : 500, 0.94, 0, 1);
    }
    g_free(month);
    g_free(up);
    g_date_time_unref(first);
    g_date_time_unref(now);
}

static void cover(cairo_t *cr, GdkPixbuf *p, double x, double y, double w, double h, double r) {
    double k = MAX(w / gdk_pixbuf_get_width(p), h / gdk_pixbuf_get_height(p));
    cairo_save(cr);
    rrect(cr, x, y, w, h, r);
    cairo_clip(cr);
    cairo_translate(cr, x + (w - gdk_pixbuf_get_width(p) * k) / 2, y + (h - gdk_pixbuf_get_height(p) * k) / 2);
    cairo_scale(cr, k, k);
    gdk_cairo_set_source_pixbuf(cr, p, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void tri(cairo_t *cr, double x, double y, double s, int dir) {
    cairo_move_to(cr, x - s * 0.45 * dir, y - s / 2);
    cairo_line_to(cr, x + s * 0.55 * dir, y);
    cairo_line_to(cr, x - s * 0.45 * dir, y + s / 2);
    cairo_close_path(cr);
    cairo_fill(cr);
}

static void player_face(cairo_t *cr, Wid *w) {
    double x = w->x, y = w->y, k = w->w / 355.0, cy;
    int playing = status && !strcmp(status, "Playing");
    glass(cr, x, y, w->w, w->h, 24, 0.20);
    if (art) cover(cr, art, x + 15, y + 15, 73, 73, 11);
    else {
        rrect(cr, x + 15, y + 15, 73, 73, 11);
        cairo_set_source_rgba(cr, 0.13, 0.13, 0.15, 0.82);
        cairo_fill(cr);
        text(cr, "\xe2\x99\xab", x + 51.5, y + 27, 38, 400, 0.85, 0, 1);
    }
    text(cr, title && *title ? title : "Not Playing", x + 100, y + 33, 17, 600, 0.97, w->w - 135, 0);
    text(cr, artist && *artist ? artist : "Open a music app", x + 100, y + 56, 13.5, 500, 0.60, w->w - 120, 0);
    rrect(cr, x + 15, y + 100, w->w - 30, 4, 2);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.22);
    cairo_fill(cr);
    cy = y + 137;
    cairo_set_source_rgba(cr, 1, 1, 1, player ? 0.95 : 0.45);
    tri(cr, x + 101 * k, cy, 15, -1); tri(cr, x + 114 * k, cy, 15, -1);
    if (playing) {
        cairo_rectangle(cr, x + 177 * k - 7, cy - 10, 5, 20);
        cairo_rectangle(cr, x + 177 * k + 3, cy - 10, 5, 20);
        cairo_fill(cr);
    } else tri(cr, x + 177 * k, cy, 20, 1);
    tri(cr, x + 242 * k, cy, 15, 1); tri(cr, x + 255 * k, cy, 15, 1);
    text(cr, "\xe2\x87\x84", x + 30, cy - 11, 17, 600, 0.35, 0, 1);
    text(cr, "\xe2\x86\xbb", x + w->w - 30, cy - 12, 18, 600, 0.35, 0, 1);
}

static gboolean draw(GtkWidget *gw, cairo_t *cr, gpointer u) {
    int i;
    (void)gw; (void)u;
    cairo_translate(cr, -ox, -oy);
    for (i = 0; i < nwid; i++) {
        Wid *w = &wid[i];
        if (!strcmp(w->type, "clock")) clock_face(cr, w);
        else if (!strcmp(w->type, "calendar")) calendar_face(cr, w);
        else if (!strcmp(w->type, "player")) player_face(cr, w);
        else if (w->pix) {
            cover(cr, w->pix, w->x, w->y, w->w, w->h, 24);
            rrect(cr, w->x + 0.5, w->y + 0.5, w->w - 1, w->h - 1, 23.5);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.22);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
        } else glass(cr, w->x, w->y, w->w, w->h, 24, 0.20);
    }
    return FALSE;
}

static void read_player(void) {
    GVariant *md, *st, *v;
    g_clear_pointer(&title, g_free);
    g_clear_pointer(&artist, g_free);
    g_clear_pointer(&status, g_free);
    if (!player) { g_clear_object(&art); g_clear_pointer(&art_url, g_free); redraw(); return; }
    st = g_dbus_proxy_get_cached_property(player, "PlaybackStatus");
    if (st) { status = g_variant_dup_string(st, NULL); g_variant_unref(st); }
    md = g_dbus_proxy_get_cached_property(player, "Metadata");
    if (md) {
        const char *url = NULL;
        if ((v = g_variant_lookup_value(md, "xesam:title", G_VARIANT_TYPE_STRING))) { title = g_variant_dup_string(v, NULL); g_variant_unref(v); }
        if ((v = g_variant_lookup_value(md, "xesam:artist", G_VARIANT_TYPE_STRING_ARRAY))) {
            const char **a = g_variant_get_strv(v, NULL);
            artist = g_strjoinv(", ", (char **)a);
            g_free(a);
            g_variant_unref(v);
        }
        v = g_variant_lookup_value(md, "mpris:artUrl", G_VARIANT_TYPE_STRING);
        if (v) url = g_variant_get_string(v, NULL);
        if (g_strcmp0(url, art_url)) {
            g_free(art_url);
            art_url = g_strdup(url);
            g_clear_object(&art);
            /* local files only: nothing is downloaded */
            if (url && g_str_has_prefix(url, "file://")) {
                char *path = g_filename_from_uri(url, NULL, NULL);
                if (path) art = gdk_pixbuf_new_from_file_at_size(path, 146, 146, NULL);
                g_free(path);
            }
        }
        if (v) g_variant_unref(v);
        g_variant_unref(md);
    }
    redraw();
}

static void find_player(GDBusConnection *bus) {
    GVariant *r = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                              "ListNames", NULL, G_VARIANT_TYPE("(as)"), 0, 1000, NULL, NULL);
    char *found = NULL;
    g_clear_object(&player);
    if (r) {
        GVariantIter *it;
        const char *n;
        g_variant_get(r, "(as)", &it);
        while (g_variant_iter_loop(it, "&s", &n))
            if (g_str_has_prefix(n, "org.mpris.MediaPlayer2.") && !strstr(n, "playerctld") && (!found || strstr(n, "spotify"))) {
                g_free(found);
                found = g_strdup(n);
            }
        g_variant_iter_free(it);
        g_variant_unref(r);
    }
    if (found) {
        player = g_dbus_proxy_new_sync(bus, G_DBUS_PROXY_FLAGS_NONE, NULL, found, "/org/mpris/MediaPlayer2",
                                       "org.mpris.MediaPlayer2.Player", NULL, NULL);
        if (player) g_signal_connect(player, "g-properties-changed", G_CALLBACK(read_player), NULL);
        g_free(found);
    }
    read_player();
}

static void names_changed(GDBusConnection *bus, const char *s, const char *p, const char *i, const char *sig, GVariant *args, gpointer u) {
    const char *name;
    (void)s; (void)p; (void)i; (void)sig; (void)u;
    g_variant_get_child(args, 0, "&s", &name);
    if (g_str_has_prefix(name, "org.mpris.MediaPlayer2.")) find_player(bus);
}

static gboolean press(GtkWidget *gw, GdkEventButton *e, gpointer u) {
    int i;
    (void)gw; (void)u;
    for (i = 0; i < nwid; i++) {
        Wid *w = &wid[i];
        double x = e->x + ox - w->x, y = e->y + oy - w->y, k = w->w / 355.0;
        const char *m = NULL;
        if (strcmp(w->type, "player") || !player || y < 115 || y > 160 || x < 0 || x > w->w) continue;
        if (fabs(x - 107 * k) < 28) m = "Previous";
        else if (fabs(x - 177 * k) < 28) m = "PlayPause";
        else if (fabs(x - 249 * k) < 28) m = "Next";
        if (m) g_dbus_proxy_call(player, m, NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
    }
    return TRUE;
}

static gboolean minute(gpointer u) {
    GDateTime *t = g_date_time_new_now_local();
    guint wait = 60 - g_date_time_get_second(t);
    g_date_time_unref(t);
    redraw();
    if (u) minute_source = g_timeout_add_seconds(wait ? wait : 60, minute, u);   /* once a minute, on the minute */
    return G_SOURCE_REMOVE;
}

static void load(void) {
    JsonNode *s = load_json(".config/macwidgets/settings.json");
    JsonArray *a;
    double scale, x2 = 0, y2 = 0;
    guint i;
    if (!s || !JSON_NODE_HOLDS_OBJECT(s)) return;
    scale = json_object_get_double_member_with_default(json_node_get_object(s), "widgetScale", 1.0);
    a = json_object_get_array_member(json_node_get_object(s), "widgets");
    for (i = 0; a && i < json_array_get_length(a) && nwid < 16; i++) {
        JsonObject *o = json_array_get_object_element(a, i);
        Wid *w = &wid[nwid];
        const char *size = json_object_get_string_member_with_default(o, "size", "small");
        double small = 186 * scale;
        w->type = g_strdup(json_object_get_string_member_with_default(o, "type", ""));
        {
            char key[32];
            if (strcmp(w->type, "clock") && strcmp(w->type, "player") && strcmp(w->type, "image") && strcmp(w->type, "calendar")) continue;
            g_snprintf(key, sizeof key, "widgets.%s", w->type);
            if (!cfg_bool(key, 1)) continue;
        }
        w->src = g_strdup(json_object_get_string_member_with_default(o, "src", ""));
        w->x = json_object_get_double_member_with_default(o, "x", 0);
        w->y = json_object_get_double_member_with_default(o, "y", 0);
        w->w = strcmp(size, "small") ? small * 2 + 21 * scale : small;
        w->h = strcmp(size, "large") ? small : w->w;
        if (!strcmp(w->type, "image") && *w->src) w->pix = gdk_pixbuf_new_from_file_at_size(w->src, 400, 400, NULL);
        if (!nwid || w->x < ox) ox = w->x;
        if (!nwid || w->y < oy) oy = w->y;
        x2 = MAX(x2, w->x + w->w);
        y2 = MAX(y2, w->y + w->h);
        nwid++;
    }
    bw = x2 - ox;
    bh = y2 - oy;
    json_node_unref(s);
}

static void create(void) {
    GdkDisplay *dpy = gdk_display_get_default();
    int i;
    nwid = 0;
    ox = oy = bw = bh = 0;
    if (!cfg_bool("widgets.enabled", 1)) return;
    load();
    if (!nwid) return;
    for (i = 0; i < gdk_display_get_n_monitors(dpy); i++) {
        GtkWidget *win = layer_window("glassd-widgets", gdk_display_get_monitor(dpy, i), GTK_LAYER_SHELL_LAYER_BOTTOM);
        GtkWidget *area = gtk_drawing_area_new();
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
        gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_LEFT, ox);
        gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, oy);
        gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
        gtk_widget_set_size_request(area, bw, bh);       /* only as big as the widgets */
        gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
        g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
        g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
        gtk_container_add(GTK_CONTAINER(win), area);
        gtk_widget_show_all(win);
        g_ptr_array_add(areas, area);
        g_ptr_array_add(windows, win);
    }
}

void widgets_reload(void) {
    guint i;
    int n;
    if (!areas) return;
    for (i = 0; i < windows->len; i++) gtk_widget_destroy(windows->pdata[i]);
    g_ptr_array_set_size(windows, 0);
    g_ptr_array_set_size(areas, 0);
    for (n = 0; n < nwid; n++) { g_clear_pointer(&wid[n].type, g_free); g_clear_pointer(&wid[n].src, g_free); g_clear_object(&wid[n].pix); }
    create();
}

void widgets_init(void) {
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    areas = g_ptr_array_new();
    windows = g_ptr_array_new();
    create();
    if (bus) {
        g_dbus_connection_signal_subscribe(bus, "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged",
                                           "/org/freedesktop/DBus", NULL, 0, names_changed, NULL, NULL);
        find_player(bus);
    }
    minute(GINT_TO_POINTER(1));
}
