/* Alt+Tab, laid out like MacShell's: one icon per app, most recently used first, releasing Alt switches.
 * `glassd switcher next|prev|commit|cancel`; Hyprland's binds drive next and prev.
 * `glassd switcher key` is for a single key with no Alt to let go of: it switches after a pause. */
#include "common.h"

#define CELL_MAX 92.0
#define PAD_X 14
#define PAD_Y 9

typedef struct { char *cls, *name, *addr; int ws; GdkPixbuf *pix; } App;

static GtkWidget *win, *area;
static App apps[32];
static int napps, sel;
static double slot, alpha, cell;       /* slot: where the highlight is now, in cells */
static double px, py, pw, ph;          /* the panel inside the full-screen layer */
static double mouse_x = -1, mouse_y;
static guint tick_id, check_id;
static gulong state_id;
static int had_focus;
static int one_key;                    /* opened by the single key */
static guint pause_id;
static char *pending_window;
static int pending_ws;

static GDesktopAppInfo *info_for(const char *cls) {
    char *low = g_ascii_strdown(cls, -1), *f;
    GDesktopAppInfo *info;
    GList *all, *l;
    f = g_strconcat(cls, ".desktop", NULL);
    info = g_desktop_app_info_new(f);
    g_free(f);
    if (!info) { f = g_strconcat(low, ".desktop", NULL); info = g_desktop_app_info_new(f); g_free(f); }
    if (!info) {                                   /* some apps only name their window class inside the file */
        all = g_app_info_get_all();
        for (l = all; l && !info; l = l->next) {
            const char *wm = G_IS_DESKTOP_APP_INFO(l->data) ? g_desktop_app_info_get_startup_wm_class(l->data) : NULL;
            if (wm && !g_ascii_strcasecmp(wm, cls)) info = g_object_ref(l->data);
        }
        g_list_free_full(all, g_object_unref);
    }
    g_free(low);
    return info;
}

static GdkPixbuf *icon_for(GDesktopAppInfo *info, const char *cls, int px_size) {
    GtkIconTheme *t = gtk_icon_theme_get_default();
    GIcon *g = info ? g_app_info_get_icon(G_APP_INFO(info)) : NULL;
    GdkPixbuf *p = NULL;
    if (g) {
        GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(t, g, px_size, GTK_ICON_LOOKUP_FORCE_SIZE);
        if (ii) { p = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
    }
    if (!p) p = gtk_icon_theme_load_icon(t, cls, px_size, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    if (!p) p = gtk_icon_theme_load_icon(t, "application-x-executable", px_size, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    return p;
}

static void apps_clear(void) {
    int i;
    for (i = 0; i < napps; i++) { g_free(apps[i].cls); g_free(apps[i].name); g_free(apps[i].addr); g_clear_object(&apps[i].pix); }
    napps = 0;
}

static int by_recent(gconstpointer a, gconstpointer b) {
    JsonObject *x = *(JsonObject *const *)a, *y = *(JsonObject *const *)b;
    return (int)json_object_get_int_member_with_default(x, "focusHistoryID", 999)
         - (int)json_object_get_int_member_with_default(y, "focusHistoryID", 999);
}

/* Hyprland's focus history is the order; an app stands for its most recent window */
static void apps_read(void) {
    JsonNode *n = hypr_json("j/clients");
    GPtrArray *c;
    JsonArray *a;
    guint i;
    apps_clear();
    if (!n || !JSON_NODE_HOLDS_ARRAY(n)) { if (n) json_node_unref(n); return; }
    a = json_node_get_array(n);
    c = g_ptr_array_new();
    for (i = 0; i < json_array_get_length(a); i++) g_ptr_array_add(c, json_array_get_object_element(a, i));
    g_ptr_array_sort(c, by_recent);
    for (i = 0; i < c->len && napps < (int)G_N_ELEMENTS(apps); i++) {
        JsonObject *o = c->pdata[i], *ws;
        const char *cls = json_object_get_string_member_with_default(o, "class", "");
        GDesktopAppInfo *info;
        App *p;
        int j;
        if (!*cls || !json_object_get_boolean_member_with_default(o, "mapped", TRUE) || !strcmp(cls, "glassd")) continue;
        for (j = 0; j < napps && g_ascii_strcasecmp(apps[j].cls, cls); j++) {}
        if (j < napps) continue;
        p = &apps[napps++];
        info = info_for(cls);
        p->cls = g_strdup(cls);
        p->name = g_strdup(info ? g_app_info_get_display_name(G_APP_INFO(info)) : cls);
        p->addr = g_strdup(json_object_get_string_member_with_default(o, "address", ""));
        ws = json_object_has_member(o, "workspace") ? json_object_get_object_member(o, "workspace") : NULL;
        p->ws = ws ? (int)json_object_get_int_member_with_default(ws, "id", 0) : 0;
        p->pix = icon_for(info, cls, 128);
        g_clear_object(&info);
    }
    g_ptr_array_free(c, TRUE);
    json_node_unref(n);
}

static void close_layer(void) {
    if (tick_id && area) gtk_widget_remove_tick_callback(area, tick_id);
    if (check_id) g_source_remove(check_id);
    tick_id = check_id = 0;
    if (state_id) g_signal_handler_disconnect(gdk_keymap_get_for_display(gdk_display_get_default()), state_id);
    state_id = 0;
    had_focus = 0;
    if (pause_id) g_source_remove(pause_id);
    pause_id = 0;
    one_key = 0;
    if (win) gtk_widget_destroy(win);
    win = area = NULL;
}

/* Hyprland will not move focus while a layer holds the keyboard, so this runs after the layer is gone */
static gboolean focus_pending(gpointer u) {
    char *s;
    (void)u;
    if (!pending_window) return G_SOURCE_REMOVE;
    if (pending_ws > 0) {
        s = g_strdup_printf("hl.dsp.focus({ workspace = \"%d\" })", pending_ws);
        hypr_dispatch(s);
        g_free(s);
    }
    s = g_strdup_printf("hl.dsp.focus({ window = \"address:%s\" })", pending_window);
    hypr_dispatch(s);
    g_free(s);
    hypr_dispatch("hl.dsp.window.bring_to_top()");
    g_clear_pointer(&pending_window, g_free);
    return G_SOURCE_REMOVE;
}

static void commit(void) {
    App *a;
    if (!win) return;
    a = &apps[sel];
    g_free(pending_window);
    pending_window = g_strdup(a->addr);
    pending_ws = a->ws;
    close_layer();
    g_timeout_add(60, focus_pending, NULL);
    apps_clear();
}

static void cancel(void) { close_layer(); apps_clear(); }

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double ico = round(cell * 0.7), cell_h = round(cell * 0.8), cx;
    PangoLayout *l;
    PangoFontDescription *f;
    int i, tw, th;
    (void)w; (void)u;
    if (!napps) return FALSE;
    cairo_push_group(cr);
    glass(cr, px, py, pw, ph, 26, 0.46);
    rrect(cr, px + PAD_X + slot * cell, py + PAD_Y, cell, cell_h, 17);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.20);
    cairo_fill(cr);
    for (i = 0; i < napps; i++) {
        double k;
        if (!apps[i].pix) continue;
        k = ico / gdk_pixbuf_get_width(apps[i].pix);
        cairo_save(cr);
        cairo_translate(cr, px + PAD_X + i * cell + (cell - ico) / 2, py + PAD_Y + (cell_h - ico) / 2);
        cairo_scale(cr, k, k);
        gdk_cairo_set_source_pixbuf(cr, apps[i].pix, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    /* the name sits under the highlight and glides with it, kept inside the panel */
    l = pango_cairo_create_layout(cr);
    f = pango_font_description_from_string(UI_FONT);
    pango_font_description_set_absolute_size(f, 13 * PANGO_SCALE);
    pango_font_description_set_weight(f, PANGO_WEIGHT_MEDIUM);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, apps[sel].name, -1);
    pango_layout_get_pixel_size(l, &tw, &th);
    if (tw > pw - 20) {
        pango_layout_set_width(l, (pw - 20) * PANGO_SCALE);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        tw = pw - 20;
    }
    cx = CLAMP(px + PAD_X + slot * cell + cell / 2, px + 10 + tw / 2.0, px + pw - 10 - tw / 2.0);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, cx - tw / 2.0, py + PAD_Y + cell_h + 3);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, alpha);
    return FALSE;
}

/* fade in and slide the highlight; stops by itself once both have arrived */
static gboolean animate(GtkWidget *w, GdkFrameClock *clock, gpointer u) {
    (void)clock; (void)u;
    alpha = MIN(1, alpha + 0.12);
    slot += (sel - slot) * 0.28;
    if (fabs(sel - slot) < 0.004) slot = sel;
    gtk_widget_queue_draw(w);
    if (alpha >= 1 && slot == sel) { tick_id = 0; return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

static void moved(void) { if (area && !tick_id) tick_id = gtk_widget_add_tick_callback(area, animate, NULL, NULL); }

static gboolean paused(gpointer u) {
    (void)u;
    pause_id = 0;
    commit();
    return G_SOURCE_REMOVE;
}

/* every press, arrow or pointer choice starts the wait again */
static void wait_again(void) {
    if (!one_key) return;
    if (pause_id) g_source_remove(pause_id);
    pause_id = g_timeout_add(900, paused, NULL);
}

static void step(int dir) { sel = (sel + dir + napps) % napps; moved(); wait_again(); }

static int over(double x, double y) {
    int i;
    if (x < px + PAD_X || y < py || y > py + ph) return -1;
    i = (int)((x - px - PAD_X) / cell);
    return i < napps ? i : -1;
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    int i;
    (void)w; (void)u;
    if (mouse_x < 0) { mouse_x = e->x; mouse_y = e->y; return TRUE; }     /* a pointer already there selects nothing */
    if (fabs(e->x - mouse_x) < 2 && fabs(e->y - mouse_y) < 2) return TRUE;
    mouse_x = e->x; mouse_y = e->y;
    if ((i = over(e->x, e->y)) >= 0 && i != sel) { sel = i; moved(); wait_again(); }
    return TRUE;
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int i = over(e->x, e->y);
    (void)w; (void)u;
    if (i >= 0) { sel = i; commit(); }
    else if (e->x < px || e->x > px + pw || e->y < py || e->y > py + ph) cancel();    /* click outside */
    return TRUE;
}

static gboolean key_down(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Tab || e->keyval == GDK_KEY_Right) step(1);
    else if (e->keyval == GDK_KEY_ISO_Left_Tab || e->keyval == GDK_KEY_Left) step(-1);
    else if (e->keyval == GDK_KEY_Escape) cancel();
    else if (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) commit();
    return TRUE;
}

static gboolean key_up(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Alt_L || e->keyval == GDK_KEY_Alt_R || e->keyval == GDK_KEY_Meta_L || e->keyval == GDK_KEY_Meta_R) commit();
    return TRUE;
}

/* a quick tap lets go of Alt before the layer has the keyboard, so no release ever arrives: look once */
static int alt_held(void) {
    return gdk_keymap_get_modifier_state(gdk_keymap_get_for_display(gdk_display_get_default())) & GDK_MOD1_MASK;
}

static gboolean alt_check(gpointer u) {
    (void)u;
    check_id = 0;
    if (one_key) return G_SOURCE_REMOVE;
    had_focus = 1;
    if (!alt_held()) commit();
    return G_SOURCE_REMOVE;
}

/* Alt can also be let go without a key event reaching us */
static void state_changed(GdkKeymap *map, gpointer u) {
    (void)map; (void)u;
    if (had_focus && !alt_held()) commit();
}

static gboolean focused(GtkWidget *w, GdkEventFocus *e, gpointer u) {
    (void)w; (void)e; (void)u;
    if (!check_id) check_id = g_timeout_add(40, alt_check, NULL);
    return FALSE;
}

static void layout(double sw, double sh) {
    cell = MIN(CELL_MAX, (sw - 160) / MAX(napps, 1));
    pw = napps * cell + 2 * PAD_X;
    ph = PAD_Y + round(cell * 0.8) + 25;
    px = round((sw - pw) / 2);
    py = round(sh * 0.42 - ph / 2);
}

static void allocated(GtkWidget *w, GdkRectangle *r, gpointer u) { (void)w; (void)u; layout(r->width, r->height); }

static void open_switcher(int dir) {
    int i;
    apps_read();
    if (!napps) return;
    sel = napps > 1 ? (dir > 0 ? 1 : napps - 1) : 0;     /* 0 is the app you are in */
    slot = 0;
    alpha = 0;
    mouse_x = -1;
    pw = 0;
    win = layer_window("glassd-switch", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    area = gtk_drawing_area_new();
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "size-allocate", G_CALLBACK(allocated), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key_down), NULL);
    g_signal_connect(win, "key-release-event", G_CALLBACK(key_up), NULL);
    g_signal_connect(win, "focus-in-event", G_CALLBACK(focused), NULL);
    state_id = g_signal_connect(gdk_keymap_get_for_display(gdk_display_get_default()), "state-changed", G_CALLBACK(state_changed), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
    moved();
}

void switcher_command(const char *how) {
    int dir = how && !strcmp(how, "prev") ? -1 : 1;
    if (how && !strcmp(how, "commit")) commit();
    else if (how && !strcmp(how, "cancel")) cancel();
    else if (win) step(dir);
    else {
        open_switcher(dir);
        if (win && how && !strcmp(how, "key")) { one_key = 1; wait_again(); }
    }
}
