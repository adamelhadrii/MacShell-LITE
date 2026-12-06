/* Hot corners and Show Desktop.
 * A 2x2 px window in each screen corner; resting the pointer there for a moment runs that corner's action
 * (corners.tl / tr / bl / br in glassd.json: none, overview, desktop, nc, cc, spotlight, apps, lock, sleep,
 * screensaver). `glassd desktop` moves every window on the visible desktops out of the way and back. */
#include "common.h"

static const char *names[4] = { "corners.tl", "corners.tr", "corners.bl", "corners.br" };
static const char *defaults[4] = { "none", "none", "overview", "desktop" };
static GPtrArray *wins;
static guint dwell;

static void act(const char *a) {
    if (!strcmp(a, "overview")) overview_toggle(NULL);
    else if (!strcmp(a, "desktop")) desktop_toggle();
    else if (!strcmp(a, "nc")) nc_toggle();
    else if (!strcmp(a, "cc")) cc_toggle();
    else if (!strcmp(a, "spotlight")) spot_toggle(NULL);
    else if (!strcmp(a, "apps")) spot_toggle("apps");
    else if (!strcmp(a, "lock")) run("~/.config/macshell/hypr/shell.sh lock");
    else if (!strcmp(a, "sleep")) run("systemctl suspend");
    else if (!strcmp(a, "screensaver")) run("sleep 0.5; hyprctl dispatch 'hl.dsp.dpms({ action = \"off\" })'");
}

static gboolean fire(gpointer d) {
    dwell = 0;
    act(cfg_str(names[GPOINTER_TO_INT(d)], defaults[GPOINTER_TO_INT(d)]));
    return G_SOURCE_REMOVE;
}

static gboolean enter(GtkWidget *w, GdkEventCrossing *e, gpointer d) {
    (void)w;
    if (e->state & (GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK)) return FALSE;   /* dragging something: leave it be */
    if (dwell) g_source_remove(dwell);
    dwell = g_timeout_add((guint)cfg_num("corners.delay", 180), fire, d);
    return FALSE;
}

static gboolean leave(GtkWidget *w, GdkEventCrossing *e, gpointer d) {
    (void)w; (void)e; (void)d;
    if (dwell) { g_source_remove(dwell); dwell = 0; }
    return FALSE;
}

void corners_reload(void) {
    GdkDisplay *dpy = gdk_display_get_default();
    int m, c;
    if (!wins) wins = g_ptr_array_new_with_free_func((GDestroyNotify)gtk_widget_destroy);
    g_ptr_array_set_size(wins, 0);
    for (m = 0; m < gdk_display_get_n_monitors(dpy); m++)
        for (c = 0; c < 4; c++) {
            GtkWidget *w;
            if (!strcmp(cfg_str(names[c], defaults[c]), "none")) continue;
            w = layer_window("glassd-corner", gdk_display_get_monitor(dpy, m), GTK_LAYER_SHELL_LAYER_OVERLAY);
            gtk_layer_set_anchor(GTK_WINDOW(w), c < 2 ? GTK_LAYER_SHELL_EDGE_TOP : GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
            gtk_layer_set_anchor(GTK_WINDOW(w), c % 2 ? GTK_LAYER_SHELL_EDGE_RIGHT : GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
            gtk_layer_set_exclusive_zone(GTK_WINDOW(w), -1);
            gtk_widget_set_size_request(w, 2, 2);
            gtk_widget_add_events(w, GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
            g_signal_connect(w, "enter-notify-event", G_CALLBACK(enter), GINT_TO_POINTER(c));
            g_signal_connect(w, "leave-notify-event", G_CALLBACK(leave), GINT_TO_POINTER(c));
            gtk_widget_show_all(w);
            g_ptr_array_add(wins, w);
        }
}

static void monitors_changed(GdkDisplay *d, GdkMonitor *m, gpointer u) { (void)d; (void)m; (void)u; corners_reload(); }

void corners_init(void) {
    corners_reload();
    g_signal_connect(gdk_display_get_default(), "monitor-added", G_CALLBACK(monitors_changed), NULL);
    g_signal_connect(gdk_display_get_default(), "monitor-removed", G_CALLBACK(monitors_changed), NULL);
}

/* ───────────── Show Desktop ───────────── */

typedef struct { char *addr; gint64 ws; } Moved;
static GArray *moved;
static char *was_focused;

static void focus(const char *addr) {
    char *s = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", addr);
    hypr_dispatch(s);
    g_free(s);
}

void desktop_toggle(void) {
    guint i, j;
    if (!moved) moved = g_array_new(FALSE, FALSE, sizeof(Moved));
    if (moved->len) {                                   /* bring them back where they were */
        int pass;
        for (pass = 0; pass < 2; pass++)                /* the window that had focus goes back last, on top */
            for (i = 0; i < moved->len; i++) {
                Moved *m = &g_array_index(moved, Moved, i);
                char *s;
                if ((g_strcmp0(m->addr, was_focused) == 0) != pass) continue;
                s = g_strdup_printf("hl.dsp.window.move({ workspace = %" G_GINT64_FORMAT ", follow = false })", m->ws);
                focus(m->addr);
                hypr_dispatch(s);
                g_free(s);
            }
        if (was_focused) focus(was_focused);
        for (i = 0; i < moved->len; i++) g_free(g_array_index(moved, Moved, i).addr);
        g_array_set_size(moved, 0);
        g_clear_pointer(&was_focused, g_free);
        return;
    }
    {
        JsonNode *c = hypr_json("j/clients"), *m = hypr_json("j/monitors"), *aw = hypr_json("j/activewindow");
        const char *keep = aw && JSON_NODE_HOLDS_OBJECT(aw) ? json_object_get_string_member_with_default(json_node_get_object(aw), "address", "") : "";
        GPtrArray *order = g_ptr_array_new();
        g_free(was_focused);
        was_focused = g_strdup(keep);
        for (i = 0; c && JSON_NODE_HOLDS_ARRAY(c) && i < json_array_get_length(json_node_get_array(c)); i++) {
            JsonObject *o = json_array_get_object_element(json_node_get_array(c), i);
            gint64 ws = json_object_get_int_member(json_object_get_object_member(o, "workspace"), "id");
            int shown = 0;
            for (j = 0; m && JSON_NODE_HOLDS_ARRAY(m) && j < json_array_get_length(json_node_get_array(m)); j++)
                if (json_object_get_int_member(json_object_get_object_member(json_array_get_object_element(json_node_get_array(m), j), "activeWorkspace"), "id") == ws) shown = 1;
            if (!shown || ws <= 0) continue;
            {
                Moved mv = { g_strdup(json_object_get_string_member_with_default(o, "address", "")), ws };
                g_array_append_val(moved, mv);
            }
        }
        for (i = 0; i < moved->len; i++) {               /* the focused window last, so it comes back on top */
            Moved *mv = &g_array_index(moved, Moved, i);
            if (strcmp(mv->addr, keep)) g_ptr_array_add(order, mv->addr);
        }
        for (i = 0; i < moved->len; i++) if (!strcmp(g_array_index(moved, Moved, i).addr, keep)) g_ptr_array_add(order, g_array_index(moved, Moved, i).addr);
        for (i = 0; i < order->len; i++) {
            focus(order->pdata[i]);
            hypr_dispatch("hl.dsp.window.move({ workspace = 'special:desktop', follow = false })");
        }
        g_ptr_array_free(order, TRUE);
        if (c) json_node_unref(c);
        if (m) json_node_unref(m);
        if (aw) json_node_unref(aw);
    }
}
