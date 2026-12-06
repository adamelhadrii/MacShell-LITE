/* A glass context menu drawn in cairo, like MacShell's: rows highlight in the accent colour, separators,
 * greyed rows, check marks, a shortcut hint on the right. One transparent window covers the screen while it
 * is open, so a click anywhere else closes it. Keys: Up, Down, Return, Escape. */
#include "common.h"

#define ROW 24.0
#define SEP 9.0
#define PADY 5.0

typedef struct { char *label, *hint; int id, flags; } Row;

static GtkWidget *win, *area;
static GArray *rows;
static MenuDone done;
static gpointer done_data;
static GDestroyNotify done_free;
static double mx, my, mw, mh;
static int hot = -1;
static gint64 opened;          /* the release of the click that opened the menu is not a choice */

static double row_h(Row *r) { return r->flags & MENU_SEP ? SEP : ROW; }

static void menu_close(int id) {
    MenuDone cb = done;
    gpointer d = done_data;
    GDestroyNotify f = done_free;
    guint i;
    if (!win) return;
    gtk_widget_destroy(win);
    win = area = NULL;
    done = NULL; done_data = NULL; done_free = NULL;
    for (i = 0; i < rows->len; i++) { g_free(g_array_index(rows, Row, i).label); g_free(g_array_index(rows, Row, i).hint); }
    g_array_set_size(rows, 0);
    hot = -1;
    if (cb && id >= 0) cb(id, d);
    if (f) f(d);
    trim_later();
    dock_refresh();                                  /* the Dock stayed up for the menu */
}

gboolean menu_is_open(void) { return win != NULL; }

static int row_at(double x, double y) {
    double ry = my + PADY;
    guint i;
    if (x < mx || x > mx + mw) return -1;
    for (i = 0; i < rows->len; i++) {
        Row *r = &g_array_index(rows, Row, i);
        if (y >= ry && y < ry + row_h(r)) return r->flags & (MENU_SEP | MENU_OFF | MENU_HEAD) ? -1 : (int)i;
        ry += row_h(r);
    }
    return -1;
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double ry = my + PADY, ar, ag, ab;
    guint i;
    (void)w; (void)u;
    accent(&ar, &ag, &ab);
    glass(cr, mx, my, mw, mh, 11, 0.62);
    for (i = 0; i < rows->len; i++) {
        Row *r = &g_array_index(rows, Row, i);
        if (r->flags & MENU_SEP) {
            cairo_set_source_rgba(cr, 1, 1, 1, 0.16);
            cairo_rectangle(cr, mx + 10, ry + SEP / 2, mw - 20, 1);
            cairo_fill(cr);
        } else {
            double a = r->flags & MENU_OFF ? 0.38 : r->flags & MENU_HEAD ? 0.55 : 0.96;
            if ((int)i == hot) {
                rrect(cr, mx + 5, ry, mw - 10, ROW, 6);
                cairo_set_source_rgba(cr, ar, ag, ab, 0.92);
                cairo_fill(cr);
            }
            if (r->flags & MENU_CHECK) text(cr, "\xe2\x9c\x93", mx + 11, ry + 4, 12, 600, a, 0, 0);
            text(cr, r->label, mx + 24, ry + 4.5, r->flags & MENU_HEAD ? 11 : 12.5, r->flags & MENU_HEAD ? 600 : 500, a, mw - 34 - (r->hint ? 60 : 0), 0);
            if (r->hint) text(cr, r->hint, mx + mw - 14, ry + 5, 11.5, 500, 0.5, 0, 2);
        }
        ry += row_h(r);
    }
    return FALSE;
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    int h = row_at(e->x, e->y);
    (void)w; (void)u;
    if (h != hot) { hot = h; gtk_widget_queue_draw(area); }
    return TRUE;
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    if (e->x < mx || e->x > mx + mw || e->y < my || e->y > my + mh) { menu_close(-1); return TRUE; }
    return TRUE;
}

static gboolean release(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int h = row_at(e->x, e->y);
    (void)w; (void)u;
    if (h >= 0 && g_get_monotonic_time() - opened > 250000) menu_close(g_array_index(rows, Row, h).id);
    return TRUE;
}

static void step_hot(int dir) {
    int n = rows->len, i, k = hot;
    for (i = 0; i < n; i++) {
        k = k < 0 ? (dir > 0 ? 0 : n - 1) : (k + dir + n) % n;
        if (!(g_array_index(rows, Row, k).flags & (MENU_SEP | MENU_OFF | MENU_HEAD))) { hot = k; break; }
    }
    gtk_widget_queue_draw(area);
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    switch (e->keyval) {
    case GDK_KEY_Escape: menu_close(-1); break;
    case GDK_KEY_Down: case GDK_KEY_Tab: step_hot(1); break;
    case GDK_KEY_Up: case GDK_KEY_ISO_Left_Tab: step_hot(-1); break;
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_space:
        if (hot >= 0) menu_close(g_array_index(rows, Row, hot).id);
        break;
    }
    return TRUE;
}

/* at the mouse pointer, wherever it is: Hyprland knows where that is in global coordinates */
void menu_popup_at_pointer(const MenuItem *items, int n, MenuDone cb, gpointer data, GDestroyNotify free_data) {
    JsonNode *c = hypr_json("j/cursorpos"), *m = hypr_json("j/monitors");
    double x = 200, y = 200;
    gint64 mx = 0, my = 0;
    GdkMonitor *mon = NULL;
    GdkDisplay *dpy = gdk_display_get_default();
    guint i;
    int k;
    if (c && JSON_NODE_HOLDS_OBJECT(c)) { x = json_object_get_int_member(json_node_get_object(c), "x"); y = json_object_get_int_member(json_node_get_object(c), "y"); }
    for (i = 0; m && JSON_NODE_HOLDS_ARRAY(m) && i < json_array_get_length(json_node_get_array(m)); i++) {
        JsonObject *o = json_array_get_object_element(json_node_get_array(m), i);
        double s = json_object_get_double_member_with_default(o, "scale", 1);
        gint64 ox = json_object_get_int_member(o, "x"), oy = json_object_get_int_member(o, "y");
        if (x >= ox && y >= oy && x < ox + json_object_get_int_member(o, "width") / s && y < oy + json_object_get_int_member(o, "height") / s) { mx = ox; my = oy; }
    }
    for (k = 0; k < gdk_display_get_n_monitors(dpy); k++) {
        GdkRectangle g;
        gdk_monitor_get_geometry(gdk_display_get_monitor(dpy, k), &g);
        if (g.x == mx && g.y == my) mon = gdk_display_get_monitor(dpy, k);
    }
    if (c) json_node_unref(c);
    if (m) json_node_unref(m);
    menu_popup(mon, x - mx - 12, y - my + 10, 0, items, n, cb, data, free_data);
}

/* x, y are in the monitor's coordinates; with up set the menu grows upwards from y */
void menu_popup(GdkMonitor *mon, double x, double y, int up, const MenuItem *items, int n, MenuDone cb, gpointer data, GDestroyNotify free_data) {
    GdkRectangle g;
    PangoLayout *l;
    PangoFontDescription *f;
    int i, tw, th;
    double widest = 0;
    if (win) menu_close(-1);
    if (!rows) rows = g_array_new(FALSE, TRUE, sizeof(Row));
    if (!mon) mon = gdk_display_get_monitor(gdk_display_get_default(), 0);
    gdk_monitor_get_geometry(mon, &g);
    done = cb; done_data = data; done_free = free_data;

    win = layer_window("glassd-menu", mon, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    area = gtk_drawing_area_new();

    l = gtk_widget_create_pango_layout(area, NULL);
    f = pango_font_description_from_string(UI_FONT);
    pango_font_description_set_absolute_size(f, 12.5 * PANGO_SCALE);
    pango_font_description_set_weight(f, 500);
    pango_layout_set_font_description(l, f);
    mh = 2 * PADY;
    for (i = 0; i < n; i++) {
        Row r = { g_strdup(items[i].label ? items[i].label : ""), g_strdup(items[i].hint), items[i].id, items[i].flags };
        g_array_append_val(rows, r);
        mh += row_h(&r);
        if (r.flags & MENU_SEP) continue;
        pango_layout_set_text(l, r.label, -1);
        pango_layout_get_pixel_size(l, &tw, &th);
        widest = MAX(widest, tw + (r.hint ? 60 : 0));
    }
    pango_font_description_free(f);
    g_object_unref(l);
    mw = CLAMP(widest + 44, 170, 380);
    mx = CLAMP(x, 6, g.width - mw - 6);
    my = up ? y - mh : y;
    my = CLAMP(my, 26, g.height - mh - 6);

    gtk_widget_add_events(area, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(area, "button-release-event", G_CALLBACK(release), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    opened = g_get_monotonic_time();
    gtk_widget_show_all(win);
}
