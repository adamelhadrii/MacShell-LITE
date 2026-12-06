/* Notification Center: `glassd nc`, or click the clock. A calendar on top (arrows move the month, click the
 * title for today), then the notifications grouped by app, newest first. Click a group to open it out, click
 * a notification to go to its app, hover for its close button, right-click a group to clear or mute that app.
 * The wheel scrolls. Exists only while open. */
#include "common.h"

#define NW 356.0
#define CAL_H 214.0
#define HEAD_H 34.0
#define CARD_H 70.0
#define STACK 7.0

#define WID 158.0
#define TOP (CAL_H + wid_h)

typedef struct { char *app; GList *notes; double y, h; } Group;
typedef struct { const char *glyph; double pct; int charging; } Bat;

static double wid_h;                /* the widget row under the calendar, or 0 */
static Bat bats[4];
static int nbats, show_weather;

static GtkWidget *win, *area, *back;
static GPtrArray *groups;
static char *open_app;              /* the expanded group */
static int month_off, hot = -1, hot_note = -1, hot_x;
static double scroll, content_h, view_h;

static void group_free(gpointer p) { Group *g = p; g_free(g->app); g_list_free(g->notes); g_free(g); }

static void regroup(void) {
    GList *l;
    double y = TOP + 12 + HEAD_H;
    guint i;
    g_ptr_array_set_size(groups, 0);
    for (l = notify_history(); l; l = l->next) {
        Note *n = l->data;
        Group *g = NULL;
        const char *app = n->app ? n->app : "Notifications";
        for (i = 0; i < groups->len; i++) if (!strcmp(((Group *)groups->pdata[i])->app, app)) g = groups->pdata[i];
        if (!g) { g = g_new0(Group, 1); g->app = g_strdup(app); g_ptr_array_add(groups, g); }
        g->notes = g_list_append(g->notes, n);
    }
    for (i = 0; i < groups->len; i++) {
        Group *g = groups->pdata[i];
        int open = open_app && !strcmp(open_app, g->app), n = g_list_length(g->notes);
        g->y = y;
        g->h = open ? n * (CARD_H + 8) - 8 + 28 : CARD_H + (n > 1 ? STACK : 0);
        y += g->h + 10;
    }
    content_h = groups->len ? y : y + 54;          /* room for the "No Notifications" card */
}

static void day_cell(cairo_t *cr, int d, double x, double y, int today, int dim) {
    char s[4];
    g_snprintf(s, sizeof s, "%d", d);
    if (today) {
        double r, gg, b;
        accent(&r, &gg, &b);
        cairo_new_path(cr);
        cairo_arc(cr, x, y + 8, 11, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, r, gg, b, 0.95);
        cairo_fill(cr);
    }
    text(cr, s, x, y, 11.5, today ? 700 : 500, dim ? 0.3 : 0.92, 0, 1);
}

static void calendar(cairo_t *cr) {
    GDateTime *now = g_date_time_new_now_local(), *first, *m;
    char *title;
    int i, start, days, prevdays, today;
    static const char *wd = "MTWTFSS";
    glass(cr, 0, 0, NW, CAL_H, 20, 0.5);
    m = g_date_time_add_months(now, month_off);
    first = g_date_time_new_local(g_date_time_get_year(m), g_date_time_get_month(m), 1, 0, 0, 0);
    title = g_date_time_format(first, "%B %Y");
    text(cr, title, 18, 14, 14, 700, 0.96, 0, 0);
    text(cr, "\xe2\x80\xb9", NW - 56, 9, 20, 500, hot == -10 ? 1 : 0.7, 0, 1);
    text(cr, "\xe2\x80\xba", NW - 24, 9, 20, 500, hot == -11 ? 1 : 0.7, 0, 1);
    for (i = 0; i < 7; i++) { char c[2] = { wd[i], 0 }; text(cr, c, 30 + i * 49, 44, 10.5, 600, 0.5, 0, 1); }
    start = g_date_time_get_day_of_week(first) - 1;                 /* Monday first */
    days = g_date_get_days_in_month(g_date_time_get_month(first), g_date_time_get_year(first));
    {
        GDateTime *p = g_date_time_add_months(first, -1);
        prevdays = g_date_get_days_in_month(g_date_time_get_month(p), g_date_time_get_year(p));
        g_date_time_unref(p);
    }
    today = month_off == 0 ? g_date_time_get_day_of_month(now) : -1;
    for (i = 0; i < (start + days + 6) / 7 * 7; i++) {
        int d = i - start + 1, row = i / 7, col = i % 7;
        double x = 30 + col * 49, y = 64 + row * 24;
        if (d < 1) day_cell(cr, prevdays + d, x, y, 0, 1);
        else if (d > days) day_cell(cr, d - days, x, y, 0, 1);
        else day_cell(cr, d, x, y, d == today, 0);
    }
    g_free(title);
    g_date_time_unref(first);
    g_date_time_unref(m);
    g_date_time_unref(now);
}

static void card(cairo_t *cr, Note *n, double y, int hover, int count) {
    char *age = note_age(n->time);
    if (count > 1) {                                                /* the stack behind */
        glass(cr, 10, y + CARD_H + STACK - 14, NW - 20, 14, 10, 0.3);
    }
    glass(cr, 0, y, NW, CARD_H, 18, hover ? 0.38 : 0.5);
    note_picture(cr, n, 14, y + 16, 38);
    text(cr, n->app ? n->app : "", 62, y + 9, 10.5, 600, 0.55, NW - 150, 0);
    text(cr, age, NW - 14, y + 9, 10.5, 500, 0.5, 0, 2);
    text(cr, n->summary, 62, y + 24, 13, 650, 0.97, NW - 78, 0);
    text(cr, n->body, 62, y + 42, 12, 400, 0.78, NW - 78, 0);
    if (count > 1) {
        char c[16];
        g_snprintf(c, sizeof c, "+%d", count - 1);
        text(cr, c, NW - 14, y + 44, 10.5, 600, 0.55, 0, 2);
    }
    if (hover) {
        cairo_new_path(cr);
        cairo_arc(cr, 11, y + 11, 9, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, 0.16, 0.17, 0.2, hot_x ? 1 : 0.85);
        cairo_fill(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
        cairo_set_line_width(cr, 1.6);
        cairo_move_to(cr, 8, y + 8); cairo_line_to(cr, 14, y + 14);
        cairo_move_to(cr, 14, y + 8); cairo_line_to(cr, 8, y + 14);
        cairo_stroke(cr);
    }
    g_free(age);
}

/* ───────── widgets: Batteries (rings, as on macOS) and Weather ───────── */
static const char *bat_glyph(guint32 type) {
    switch (type) {
    case 2: return "\xef\x84\x89";                       /* laptop */
    case 5: return "\xf3\xb0\x8d\xbd";                   /* mouse */
    case 6: return "\xef\x84\x9c";                       /* keyboard */
    case 8: return "\xef\x84\x8b";                       /* phone */
    case 17: case 19: return "\xef\x80\xa5";              /* headset, headphones */
    case 12: return "\xef\x84\x9b";                      /* game controller */
    default: return "\xef\x89\x80";
    }
}

static void read_batteries(void) {
    GDBusConnection *sys = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
    GVariant *r = sys ? g_dbus_connection_call_sync(sys, "org.freedesktop.UPower", "/org/freedesktop/UPower", "org.freedesktop.UPower",
                                                    "EnumerateDevices", NULL, G_VARIANT_TYPE("(ao)"), G_DBUS_CALL_FLAGS_NONE, 800, NULL, NULL) : NULL;
    GVariantIter *it;
    const char *path;
    nbats = 0;
    if (r) {
        g_variant_get(r, "(ao)", &it);
        while (nbats < 4 && g_variant_iter_next(it, "&o", &path)) {
            GVariant *all = g_dbus_connection_call_sync(sys, "org.freedesktop.UPower", path, "org.freedesktop.DBus.Properties", "GetAll",
                                                        g_variant_new("(s)", "org.freedesktop.UPower.Device"), G_VARIANT_TYPE("(a{sv})"),
                                                        G_DBUS_CALL_FLAGS_NONE, 800, NULL, NULL);
            GVariant *d;
            guint32 type = 0, state = 0;
            double pct = 0;
            gboolean present = TRUE, power_supply = FALSE;
            if (!all) continue;
            d = g_variant_get_child_value(all, 0);
            g_variant_lookup(d, "Type", "u", &type);
            g_variant_lookup(d, "Percentage", "d", &pct);
            g_variant_lookup(d, "State", "u", &state);
            g_variant_lookup(d, "IsPresent", "b", &present);
            g_variant_lookup(d, "PowerSupply", "b", &power_supply);
            if (type != 1 && present && pct > 0 && (type != 2 || power_supply)) {
                bats[nbats].glyph = bat_glyph(type);
                bats[nbats].pct = pct;
                bats[nbats].charging = state == 1 || state == 4;
                nbats++;
            }
            g_variant_unref(d);
            g_variant_unref(all);
        }
        g_variant_iter_free(it);
        g_variant_unref(r);
    }
    if (sys) g_object_unref(sys);
}

static void batteries(cairo_t *cr, double x, double y, double w, double h) {
    int i, cols = w > 200 ? 4 : 2, rows = nbats > cols ? 2 : 1;
    glass(cr, x, y, w, h, 20, 0.5);
    if (!nbats) { text(cr, "No batteries", x + w / 2, y + h / 2 - 8, 12, 600, 0.55, 0, 1); return; }
    for (i = 0; i < nbats; i++) {
        double cw = w / cols, ch = h / rows, cx = x + cw * (i % cols) + cw / 2, cy = y + ch * (i / cols) + ch / 2 - (rows == 1 ? 8 : 6);
        double r = MIN(cw, ch) * 0.30;
        char pct[8];
        cairo_set_line_width(cr, 4.5);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.14);
        cairo_stroke(cr);
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r, -G_PI / 2, -G_PI / 2 + 2 * G_PI * CLAMP(bats[i].pct, 1, 100) / 100);
        if (bats[i].pct <= 20 && !bats[i].charging) cairo_set_source_rgb(cr, 1, 0.27, 0.23);
        else cairo_set_source_rgb(cr, 0.2, 0.84, 0.29);
        cairo_stroke(cr);
        text(cr, bats[i].glyph, cx, cy - 9, 14, 500, 0.95, 0, 1);
        g_snprintf(pct, sizeof pct, "%.0f%%", bats[i].pct);
        text(cr, pct, cx, cy + r + 4, 11, 600, 0.85, 0, 1);
        if (bats[i].charging) text(cr, "\xef\x83\xa7", cx + r * 0.72, cy - r - 4, 10, 500, 0.95, 0, 1);
    }
}

static void nc_weather_redraw(void) { if (area) gtk_widget_queue_draw(area); }

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    guint i;
    (void)w; (void)u;
    view_h = gtk_widget_get_allocated_height(area);
    cairo_translate(cr, 0, -scroll);
    calendar(cr);
    if (wid_h > 0) {
        double y = CAL_H + 10, half = (NW - 10) / 2;
        if (show_weather) { batteries(cr, 0, y, half, WID); weather_draw(cr, half + 10, y, half, WID, WID); }
        else batteries(cr, 0, y, NW, WID);
    }
    text(cr, "Notifications", 6, TOP + 18, 13, 700, 0.95, 0, 0);
    if (groups->len) text(cr, "Clear All", NW - 6, TOP + 19, 11.5, 600, hot == -20 ? 1 : 0.6, 0, 2);
    {
        const char *dl = notify_dnd_get() ? "\xe2\x97\x8f Do Not Disturb" : "Do Not Disturb";
        text(cr, dl, NW - 80, TOP + 19, 11.5, 600, notify_dnd_get() ? 0.95 : hot == -21 ? 0.9 : 0.45, 0, 2);
    }
    if (!groups->len) {
        glass(cr, 0, TOP + 12 + HEAD_H, NW, 54, 18, 0.4);
        text(cr, "No Notifications", NW / 2, TOP + 12 + HEAD_H + 18, 12.5, 600, 0.55, 0, 1);
    }
    for (i = 0; i < groups->len; i++) {
        Group *g = groups->pdata[i];
        int open = open_app && !strcmp(open_app, g->app);
        if (!open) card(cr, g->notes->data, g->y, hot == (int)i && hot_note <= 0, g_list_length(g->notes));
        else {
            GList *l;
            int k = 0;
            text(cr, g->app, 6, g->y + 4, 12, 700, 0.9, 0, 0);
            text(cr, "Show Less", NW - 6, g->y + 4, 11.5, 600, 0.6, 0, 2);
            for (l = g->notes; l; l = l->next, k++) card(cr, l->data, g->y + 28 + k * (CARD_H + 8), hot == (int)i && hot_note == k, 1);
        }
    }
    return FALSE;
}

/* what is under the pointer: hot is a group index, or -10/-11 month arrows, -12 month title, -20 clear all, -21 DND */
static void locate(double x, double y, int *g_out, int *n_out, int *x_out) {
    guint i;
    *g_out = -1; *n_out = -1; *x_out = 0;
    y += scroll;
    if (y < 40) {
        if (x > NW - 70 && x < NW - 42) *g_out = -10;
        else if (x > NW - 40) *g_out = -11;
        else if (x < 180) *g_out = -12;
        return;
    }
    if (y > TOP + 10 && y < TOP + 12 + HEAD_H) {
        if (x > NW - 70) *g_out = -20;
        else if (x > NW - 190 && x < NW - 76) *g_out = -21;
        return;
    }
    for (i = 0; i < groups->len; i++) {
        Group *g = groups->pdata[i];
        int open = open_app && !strcmp(open_app, g->app);
        if (y < g->y || y > g->y + g->h) continue;
        *g_out = i;
        if (open) {
            if (y < g->y + 24) { *n_out = -2; return; }        /* "Show Less" */
            *n_out = (int)((y - g->y - 28) / (CARD_H + 8));
            *x_out = hypot(x - 11, y - (g->y + 28 + *n_out * (CARD_H + 8)) - 11) < 11;
        } else {
            *n_out = 0;
            *x_out = hypot(x - 11, y - g->y - 11) < 11;
        }
        return;
    }
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    int g, n, x;
    (void)w; (void)u;
    locate(e->x, e->y, &g, &n, &x);
    if (g != hot || n != hot_note || x != hot_x) { hot = g; hot_note = n; hot_x = x; gtk_widget_queue_draw(area); }
    return TRUE;
}

static double max_h;
static void fit(void) { gtk_widget_set_size_request(area, NW, (int)MIN(content_h + 4, max_h)); scroll = CLAMP(scroll, 0, MAX(0, content_h - max_h)); }
static void refresh(void) { if (win) { regroup(); fit(); gtk_widget_queue_draw(area); } }

static void nc_close(void) {
    if (!win) return;
    notify_listen(NULL);
    weather_nc(0, NULL);
    gtk_widget_destroy(win);
    gtk_widget_destroy(back);
    win = back = area = NULL;
    g_clear_pointer(&open_app, g_free);
    g_ptr_array_set_size(groups, 0);
    trim_later();
}

enum { G_CLEAR = 1, G_MUTE, G_UNMUTE };
static void group_menu_done(int id, gpointer d) {
    char *app = d;
    if (id == G_CLEAR) notify_forget_app(app);
    else if (id == G_MUTE || id == G_UNMUTE) notify_mute_app(app, id == G_MUTE);
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int g, n, x;
    (void)w; (void)u;
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    locate(e->x, e->y, &g, &n, &x);
    if (g == -10) month_off--;
    else if (g == -11) month_off++;
    else if (g == -12) month_off = 0;
    else if (g == -20) { notify_clear(); scroll = 0; return TRUE; }
    else if (g == -21) { notify_dnd_set(!notify_dnd_get()); }
    else if (g >= 0) {
        Group *gr = groups->pdata[g];
        int open = open_app && !strcmp(open_app, gr->app);
        if (e->button == 3) {
            int muted = notify_app_muted(gr->app);
            char *l1 = g_strdup_printf("Clear %s", gr->app), *l2 = g_strdup_printf(muted ? "Show Banners from %s" : "Mute %s", gr->app);
            MenuItem m[] = { { l1, G_CLEAR, 0, NULL }, { l2, muted ? G_UNMUTE : G_MUTE, 0, NULL } };
            GdkMonitor *mon = gdk_display_get_monitor_at_window(gdk_display_get_default(), gtk_widget_get_window(win));
            GdkRectangle geo;
            gdk_monitor_get_geometry(mon, &geo);
            menu_popup(mon, geo.width - NW - 10 + e->x, 2 + e->y, 0, m, 2, group_menu_done, g_strdup(gr->app), g_free);
            g_free(l1); g_free(l2);
            return TRUE;
        }
        if (open && n == -2) { g_clear_pointer(&open_app, g_free); }
        else if (x) {                                                /* close: one note, or the whole stack */
            if (open) notify_forget(g_list_nth_data(gr->notes, n));
            else notify_forget_app(gr->app);
            return TRUE;
        } else if (!open && g_list_length(gr->notes) > 1) { g_free(open_app); open_app = g_strdup(gr->app); }
        else { char *app = g_strdup(gr->app); nc_close(); notify_focus_app(app); g_free(app); return TRUE; }
    }
    regroup();
    fit();
    gtk_widget_queue_draw(area);
    return TRUE;
}

static gboolean wheel(GtkWidget *w, GdkEventScroll *e, gpointer u) {
    double dy = 0;
    (void)w; (void)u;
    if (e->direction == GDK_SCROLL_UP) dy = -60;
    else if (e->direction == GDK_SCROLL_DOWN) dy = 60;
    else if (e->direction == GDK_SCROLL_SMOOTH) dy = e->delta_y * 30;
    scroll = CLAMP(scroll + dy, 0, MAX(0, content_h - view_h));
    gtk_widget_queue_draw(area);
    return TRUE;
}

static gboolean dismiss(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; nc_close(); return TRUE; }
static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Escape) nc_close();
    else if (e->keyval == GDK_KEY_Left) { month_off--; gtk_widget_queue_draw(area); }
    else if (e->keyval == GDK_KEY_Right) { month_off++; gtk_widget_queue_draw(area); }
    return TRUE;
}

void nc_toggle(void) {
    int i;
    GdkRectangle geo;
    if (win) { nc_close(); return; }
    panel_close();
    if (!groups) groups = g_ptr_array_new_with_free_func(group_free);
    month_off = 0; scroll = 0; hot = -1;
    show_weather = cfg_bool("nc.widgets", 1) && cfg_num("location.lat", 999) < 900;   /* only a place the weather already knows */
    if (cfg_bool("nc.widgets", 1)) read_batteries(); else nbats = 0;
    wid_h = cfg_bool("nc.widgets", 1) && (nbats || show_weather) ? WID + 10 : 0;
    if (show_weather) weather_nc(1, nc_weather_redraw);
    regroup();
    notify_hide_banners();
    notify_seen();
    notify_listen(refresh);
    back = layer_window("glassd-back", NULL, GTK_LAYER_SHELL_LAYER_TOP);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(back), i, TRUE);
    gtk_widget_add_events(back, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(back, "button-press-event", G_CALLBACK(dismiss), NULL);
    gtk_widget_show_all(back);

    win = layer_window("glassd-nc", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, 10);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, 6);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    area = gtk_drawing_area_new();
    gdk_monitor_get_geometry(gdk_display_get_primary_monitor(gdk_display_get_default()) ? gdk_display_get_primary_monitor(gdk_display_get_default())
                                                                                        : gdk_display_get_monitor(gdk_display_get_default(), 0), &geo);
    max_h = geo.height - 40;
    fit();
    gtk_widget_add_events(area, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(area, "scroll-event", G_CALLBACK(wheel), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
}
