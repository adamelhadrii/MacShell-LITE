/* Magnifying dock with smart hide, running dots, labels, app grid button and trash. Event driven. */
#include "common.h"
#include <gio/gunixsocketaddress.h>

enum { IT_APP, IT_SEP, IT_GRID, IT_TRASH, IT_STACK };

typedef struct {
    int kind;
    char *id, *name, *addr;
    GDesktopAppInfo *info;
    GdkPixbuf *pix;
    int running;
    double x, w, s;           /* current layout */
    gint64 bounce;
} Item;

typedef struct {
    GtkWidget *win, *area;
    GdkMonitor *mon;
    GPtrArray *items;
    double mx, hover, hover_to, slide, slide_to;
    int inside, width, hov;
    guint tick, hide_timer;
} Dock;

static GPtrArray *docks;
static double ICON = 49, SPACING = 6, MARGIN = 5, MAG = 1.5;
static int HIDE_DELAY = 450;
#define PAD 8.5
#define PILL_H (ICON + 2 * PAD)
#define WIN_H ((int)(ICON * MAG + MARGIN + PAD + 44))

static void item_free(gpointer p) {
    Item *i = p;
    g_free(i->id); g_free(i->name); g_free(i->addr);
    g_clear_object(&i->info);
    g_clear_object(&i->pix);
    g_free(i);
}

static GdkPixbuf *themed(const char *const *names, int px) {
    GtkIconTheme *t = gtk_icon_theme_get_default();
    for (; *names; names++) {
        GdkPixbuf *p = gtk_icon_theme_load_icon(t, *names, px, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        if (p) return p;
    }
    return NULL;
}

static GdkPixbuf *app_pix(GDesktopAppInfo *info, int px) {
    GIcon *g = info ? g_app_info_get_icon(G_APP_INFO(info)) : NULL;
    GdkPixbuf *p = NULL;
    if (g) {
        GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(gtk_icon_theme_get_default(), g, px, GTK_ICON_LOOKUP_FORCE_SIZE);
        if (ii) { p = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
    }
    if (!p) { const char *n[] = { "application-x-executable", NULL }; p = themed(n, px); }
    return p;
}

static GDesktopAppInfo *find_app(const char *id) {
    char *f = g_strdup_printf("%s.desktop", id);
    GDesktopAppInfo *a = g_desktop_app_info_new(f);
    g_free(f);
    return a;
}

/* does a window class belong to this desktop id? */
static int matches(Item *it, const char *cls) {
    const char *wm;
    if (!cls || !*cls || !it->id) return 0;
    if (!g_ascii_strcasecmp(it->id, cls)) return 1;
    wm = it->info ? g_desktop_app_info_get_startup_wm_class(it->info) : NULL;
    return wm && !g_ascii_strcasecmp(wm, cls);
}

static Item *add(GPtrArray *a, int kind, const char *id, GDesktopAppInfo *info) {
    Item *i = g_new0(Item, 1);
    int px = (int)ceil(ICON * MAG) * 2;
    i->kind = kind;
    i->id = g_strdup(id);
    i->info = info;
    i->s = 1;
    if (kind == IT_APP) {
        i->name = g_strdup(info ? g_app_info_get_display_name(G_APP_INFO(info)) : id);
        i->pix = app_pix(info, px);
    } else if (kind == IT_GRID) {
        char *svg = g_build_filename(g_get_home_dir(), ".config/quickshell/MacShell/assets/apps-dock.svg", NULL);
        i->name = g_strdup("Applications");
        i->pix = gdk_pixbuf_new_from_file_at_size(svg, px, px, NULL);
        if (!i->pix) { const char *n[] = { "launchpad", "view-app-grid", "applications-all", NULL }; i->pix = themed(n, px); }
        g_free(svg);
    } else if (kind == IT_STACK) {
        const char *n[] = { "folder-download", "folder-downloads", "folder", NULL };
        i->name = g_strdup("Downloads");
        i->pix = themed(n, px);
    } else if (kind == IT_TRASH) {
        char *dir = g_build_filename(g_get_user_data_dir(), "Trash/files", NULL);
        GDir *d = g_dir_open(dir, 0, NULL);
        int full = d && g_dir_read_name(d) != NULL;
        const char *a1[] = { "user-trash-full", "user-trash", NULL }, *a2[] = { "user-trash", NULL };
        i->name = g_strdup("Trash");
        i->pix = themed(full ? a1 : a2, px);
        if (d) g_dir_close(d);
        g_free(dir);
    }
    g_ptr_array_add(a, i);
    return i;
}

static void build_items(Dock *d, JsonArray *clients) {
    JsonNode *pins = load_json(".config/macdock/pinned.json");
    GPtrArray *a = g_ptr_array_new_with_free_func(item_free);
    guint i, j;
    if (pins && JSON_NODE_HOLDS_ARRAY(pins)) {
        JsonArray *p = json_node_get_array(pins);
        for (i = 0; i < json_array_get_length(p); i++) {
            JsonNode *n = json_array_get_element(p, i);
            const char *id = JSON_NODE_HOLDS_VALUE(n) ? json_node_get_string(n) : NULL;
            GDesktopAppInfo *info = id ? find_app(id) : NULL;
            if (info) add(a, IT_APP, id, info);
        }
    } else {
        const char *def[] = { "org.gnome.Nautilus", "chromium", "kitty", NULL };
        for (i = 0; def[i]; i++) { GDesktopAppInfo *in = find_app(def[i]); if (in) add(a, IT_APP, def[i], in); }
    }
    if (pins) json_node_unref(pins);

    for (i = 0; clients && i < json_array_get_length(clients); i++) {
        JsonObject *c = json_array_get_object_element(clients, i);
        const char *cls = json_object_get_string_member_with_default(c, "class", "");
        const char *addr = json_object_get_string_member_with_default(c, "address", "");
        Item *hit = NULL;
        if (!*cls) continue;
        for (j = 0; j < a->len; j++) if (matches(a->pdata[j], cls)) { hit = a->pdata[j]; break; }
        if (!hit) {
            GDesktopAppInfo *info = find_app(cls);
            if (!info) { char *low = g_ascii_strdown(cls, -1); info = find_app(low); g_free(low); }
            hit = add(a, IT_APP, cls, info);
        }
        hit->running = 1;
        if (!hit->addr || json_object_get_int_member_with_default(c, "focusHistoryID", 99) == 0) {
            g_free(hit->addr);
            hit->addr = g_strdup(addr);
        }
    }
    add(a, IT_SEP, NULL, NULL);
    add(a, IT_GRID, NULL, NULL);
    if (cfg_bool("dock.downloads", 1)) add(a, IT_STACK, NULL, NULL);
    add(a, IT_TRASH, NULL, NULL);

    for (i = 0; d->items && i < a->len; i++) {           /* keep bounce state across refreshes */
        Item *n = a->pdata[i];
        for (j = 0; j < d->items->len; j++) {
            Item *o = d->items->pdata[j];
            if (o->kind == n->kind && !g_strcmp0(o->id, n->id)) { n->bounce = o->bounce; break; }
        }
    }
    if (d->items) g_ptr_array_unref(d->items);
    d->items = a;
}

/* positions for the current pointer; returns the pill width */
static double layout(Dock *d) {
    double total = 0, base = 0, x, bx;
    double pitch = ICON + SPACING;
    guint i;
    for (i = 0; i < d->items->len; i++) { Item *it = d->items->pdata[i]; base += it->kind == IT_SEP ? 13 : pitch; }
    bx = (d->width - base) / 2;
    d->hov = -1;
    for (i = 0; i < d->items->len; i++) {
        Item *it = d->items->pdata[i];
        double bw = it->kind == IT_SEP ? 13 : pitch;
        if (it->kind == IT_SEP) { it->s = 1; it->w = bw; }
        else {
            double dist = fabs(d->mx - (bx + bw / 2)), range = pitch * 2.6, f = 0;
            if (dist < range) f = pow(cos(dist / range * G_PI / 2), 2);
            it->s = 1 + (MAG - 1) * f * d->hover;
            it->w = ICON * it->s + SPACING;
        }
        bx += bw;
        total += it->w;
    }
    x = (d->width - total) / 2;
    for (i = 0; i < d->items->len; i++) {
        Item *it = d->items->pdata[i];
        it->x = x;
        if (it->kind != IT_SEP && d->inside && d->mx >= x && d->mx < x + it->w) d->hov = i;
        x += it->w;
    }
    return total + 2 * PAD - SPACING + 6;
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer data) {
    Dock *d = data;
    int h = gtk_widget_get_allocated_height(w);
    double pw, px, py, off;
    gint64 now = g_get_monotonic_time();
    guint i;
    if (!d->items) return FALSE;
    d->width = gtk_widget_get_allocated_width(w);
    pw = layout(d);
    px = (d->width - pw) / 2;
    off = d->slide * (PILL_H + MARGIN + 4);
    py = h - MARGIN - PILL_H + off;
    if (d->slide > 0.995) return FALSE;
    glass(cr, px, py, pw, PILL_H, 32, 0.20);

    for (i = 0; i < d->items->len; i++) {
        Item *it = d->items->pdata[i];
        double size = ICON * it->s, ix = it->x + (it->w - size) / 2, iy = py + PAD + ICON - size, jump = 0;
        if (it->kind == IT_SEP) {
            cairo_set_source_rgba(cr, 1, 1, 1, 0.28);
            cairo_rectangle(cr, floor(it->x + it->w / 2), py + 13, 1, PILL_H - 26);
            cairo_fill(cr);
            continue;
        }
        if (it->bounce) {
            double t = (now - it->bounce) / 1e6;
            if (t < 1.4) jump = fabs(sin(t * G_PI / 0.7)) * 18;
            else it->bounce = 0;
        }
        if (it->pix) {
            double k = size / gdk_pixbuf_get_width(it->pix);
            cairo_save(cr);
            cairo_translate(cr, ix, iy - jump);
            cairo_scale(cr, k, k);
            gdk_cairo_set_source_pixbuf(cr, it->pix, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        if (it->kind == IT_APP) {                      /* unread notifications, as a red badge */
            int n = notify_badge(it->id, it->name, it->info ? g_desktop_app_info_get_startup_wm_class(it->info) : NULL);
            if (n > 0) {
                char num[8];
                double bx = ix + size - 6, by = iy - jump + 6, bw;
                g_snprintf(num, sizeof num, n > 99 ? "99+" : "%d", n);
                bw = MAX(18, 9 + 7 * strlen(num));
                rrect(cr, bx - bw / 2, by - 9, bw, 18, 9);
                cairo_set_source_rgb(cr, 1, 0.23, 0.19);
                cairo_fill(cr);
                text(cr, num, bx, by - 8, 11, 700, 1, 0, 1);
            }
        }
        if (it->running) {
            cairo_arc(cr, it->x + it->w / 2, py + PILL_H - 4.5, 2, 0, 2 * G_PI);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
            cairo_fill(cr);
        }
    }
    if (d->hov >= 0 && d->slide < 0.05) {
        Item *it = d->items->pdata[d->hov];
        PangoLayout *l = gtk_widget_create_pango_layout(w, it->name);
        int tw, th;
        double bw, bx, by;
        pango_layout_get_pixel_size(l, &tw, &th);
        g_object_unref(l);
        bw = tw + 26;
        bx = it->x + it->w / 2 - bw / 2;
        by = py + PAD + ICON - ICON * it->s - 32;
        glass(cr, bx, by, bw, 24, 12, 0.55);
        text(cr, it->name, bx + bw / 2, by + 4, 12, 500, 0.97, 0, 1);
    }
    return FALSE;
}

static void set_input(Dock *d) {
    int h = gtk_widget_get_allocated_height(d->win);
    double pw;
    if (!d->items) return;
    d->width = gtk_widget_get_allocated_width(d->win);
    if (d->width < 10) return;
    pw = layout(d);
    if (!d->width) return;
    if (d->slide_to > 0.5) input_rect(d->win, (d->width - pw) / 2, h - 2, pw, 2);
    else if (d->inside) input_rect(d->win, (d->width - pw) / 2 - 20, h - MARGIN - PILL_H - ICON * (MAG - 1), pw + 40, PILL_H + MARGIN + ICON * (MAG - 1));
    else input_rect(d->win, (d->width - pw) / 2, h - MARGIN - PILL_H, pw, PILL_H + MARGIN);
}

static double step(double v, double to, double rate) {
    v += (to - v) * rate;
    return fabs(to - v) < 0.004 ? to : v;
}

static gboolean tick(GtkWidget *w, GdkFrameClock *clock, gpointer data) {
    Dock *d = data;
    gint64 now = g_get_monotonic_time();
    int bouncing = 0;
    guint i;
    (void)clock;
    d->hover = step(d->hover, d->hover_to, 0.28);
    d->slide = step(d->slide, d->slide_to, 0.22);
    for (i = 0; i < d->items->len; i++) { Item *it = d->items->pdata[i]; if (it->bounce && now - it->bounce < 1500000) bouncing = 1; }
    gtk_widget_queue_draw(w);
    if (d->hover == d->hover_to && d->slide == d->slide_to && !bouncing) {
        d->tick = 0;
        set_input(d);
        return G_SOURCE_REMOVE;               /* nothing moving: no frames, no CPU */
    }
    return G_SOURCE_CONTINUE;
}

static void animate(Dock *d) {
    if (!d->tick) d->tick = gtk_widget_add_tick_callback(d->area, tick, d, NULL);
    gtk_widget_queue_draw(d->area);
}

static int covered(Dock *d, JsonArray *mons, JsonArray *clients) {
    GdkRectangle g;
    gint64 ws = -999;
    const char *special = "";
    guint i;
    double pw, left, top;
    gdk_monitor_get_geometry(d->mon, &g);
    for (i = 0; mons && i < json_array_get_length(mons); i++) {
        JsonObject *m = json_array_get_object_element(mons, i);
        if (json_object_get_int_member(m, "x") == g.x && json_object_get_int_member(m, "y") == g.y) {
            ws = json_object_get_int_member(json_object_get_object_member(m, "activeWorkspace"), "id");
            special = json_object_get_string_member_with_default(json_object_get_object_member(m, "specialWorkspace"), "name", "");
        }
    }
    d->width = g.width;
    pw = layout(d);
    left = g.x + (g.width - pw) / 2;
    top = g.y + g.height - MARGIN - PILL_H;
    for (i = 0; clients && i < json_array_get_length(clients); i++) {
        JsonObject *c = json_array_get_object_element(clients, i);
        JsonArray *at = json_object_get_array_member(c, "at"), *sz = json_object_get_array_member(c, "size");
        JsonObject *cw = json_object_get_object_member(c, "workspace");
        gint64 id = json_object_get_int_member_with_default(cw, "id", -998);
        const char *wname = json_object_get_string_member_with_default(cw, "name", "");
        double x, y, w, h;
        if ((id != ws && (!*special || strcmp(wname, special))) || json_object_get_boolean_member_with_default(c, "hidden", FALSE)
            || !json_object_get_boolean_member_with_default(c, "mapped", TRUE)) continue;
        if (json_object_get_int_member_with_default(c, "fullscreen", 0)) return 1;
        x = json_array_get_int_element(at, 0); y = json_array_get_int_element(at, 1);
        w = json_array_get_int_element(sz, 0); h = json_array_get_int_element(sz, 1);
        if (x < left + pw && x + w > left && y + h > top) return 1;
    }
    return 0;
}

static void update_hide(Dock *d, JsonArray *mons, JsonArray *clients) {
    double to = (!d->inside && !menu_is_open() && !stack_is_open() && cfg_bool("dock.autohide", 1) && covered(d, mons, clients)) ? 1 : 0;
    if (to != d->slide_to) { d->slide_to = to; animate(d); }
    set_input(d);
}

static guint pending;

static gboolean refresh_now(gpointer u) {
    JsonNode *c = hypr_json("j/clients"), *m = hypr_json("j/monitors");
    JsonArray *ca = c && JSON_NODE_HOLDS_ARRAY(c) ? json_node_get_array(c) : NULL;
    JsonArray *ma = m && JSON_NODE_HOLDS_ARRAY(m) ? json_node_get_array(m) : NULL;
    guint i;
    (void)u;
    pending = 0;
    for (i = 0; i < docks->len; i++) {
        Dock *d = docks->pdata[i];
        build_items(d, ca);
        update_hide(d, ma, ca);
        gtk_widget_queue_draw(d->area);
    }
    if (c) json_node_unref(c);
    if (m) json_node_unref(m);
    return G_SOURCE_REMOVE;
}

void dock_refresh(void) { if (docks && !pending) pending = g_timeout_add(120, refresh_now, NULL); }

static gboolean hide_later(gpointer data) {
    Dock *d = data;
    d->hide_timer = 0;
    dock_refresh();
    return G_SOURCE_REMOVE;
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer data) {
    Dock *d = data;
    (void)w;
    d->mx = e->x;
    if (!d->inside) { d->inside = 1; d->hover_to = 1; d->slide_to = 0; set_input(d); }
    if (d->hide_timer) { g_source_remove(d->hide_timer); d->hide_timer = 0; }
    animate(d);
    return TRUE;
}

static gboolean enter(GtkWidget *w, GdkEventCrossing *e, gpointer data) {
    GdkEventMotion m = { 0 };
    m.x = e->x;
    return motion(w, &m, data);
}

static gboolean leave(GtkWidget *w, GdkEventCrossing *e, gpointer data) {
    Dock *d = data;
    (void)w; (void)e;
    d->inside = 0;
    d->hover_to = 0;
    if (d->hide_timer) g_source_remove(d->hide_timer);
    d->hide_timer = g_timeout_add(HIDE_DELAY, hide_later, d);
    animate(d);
    return TRUE;
}

/* ───────── files dropped on the dock ───────── */
static gboolean drag_motion(GtkWidget *w, GdkDragContext *c, gint x, gint y, guint t, gpointer data) {
    Dock *d = data;
    GdkEventMotion m = { 0 };
    (void)y;
    m.x = x;
    motion(w, &m, data);
    layout(d);
    gdk_drag_status(c, d->hov >= 0 ? GDK_ACTION_COPY : 0, t);
    return TRUE;
}

static void drag_leave(GtkWidget *w, GdkDragContext *c, guint t, gpointer data) { (void)c; (void)t; leave(w, NULL, data); }

static void drag_received(GtkWidget *w, GdkDragContext *c, gint x, gint y, GtkSelectionData *sd, guint info, guint t, gpointer data) {
    Dock *d = data;
    char **uris = gtk_selection_data_get_uris(sd);
    int ok = 0;
    (void)w; (void)y; (void)info;
    d->mx = x;
    layout(d);
    if (uris && d->hov >= 0) {
        Item *it = d->items->pdata[d->hov];
        if (it->kind == IT_TRASH) {                    /* dropped on the Trash: throw them away */
            int i;
            for (i = 0; uris[i]; i++) { GFile *f = g_file_new_for_uri(uris[i]); ok |= g_file_trash(f, NULL, NULL); g_object_unref(f); }
            dock_refresh();
        } else if (it->info) {                         /* dropped on an app: open them with it */
            GList *l = NULL;
            int i;
            GdkAppLaunchContext *ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
            for (i = 0; uris[i]; i++) l = g_list_append(l, uris[i]);
            ok = g_app_info_launch_uris(G_APP_INFO(it->info), l, G_APP_LAUNCH_CONTEXT(ctx), NULL);
            g_list_free(l);
            g_object_unref(ctx);
            it->bounce = g_get_monotonic_time();
            animate(d);
        }
    }
    g_strfreev(uris);
    gtk_drag_finish(c, ok, FALSE, t);
}

/* ───────── right-click menu ───────── */
enum { M_NEW = 1, M_KEEP, M_QUIT, M_SHOWALL, M_TRASH_OPEN, M_TRASH_EMPTY, M_HIDE, M_GRID, M_STACK_OPEN, M_STACK_REMOVE, M_WIN = 100, M_ACT = 300 };
typedef struct { char *id, *cls; GDesktopAppInfo *info; GPtrArray *addrs; char **actions; } Pick;

static void pick_free(gpointer p) {
    Pick *k = p;
    g_free(k->id); g_free(k->cls);
    g_clear_object(&k->info);
    g_ptr_array_unref(k->addrs);
    g_free(k);
}

static void pins_toggle(const char *id) {
    JsonNode *n = load_json(".config/macdock/pinned.json");
    JsonArray *a = json_array_new(), *old = n && JSON_NODE_HOLDS_ARRAY(n) ? json_node_get_array(n) : NULL;
    JsonNode *out = json_node_new(JSON_NODE_ARRAY);
    char *path = g_build_filename(g_get_home_dir(), ".config/macdock/pinned.json", NULL), *dir = g_path_get_dirname(path), *s;
    guint i;
    int found = 0;
    if (old) {
        for (i = 0; i < json_array_get_length(old); i++) {
            const char *x = json_array_get_string_element(old, i);
            if (x && !g_strcmp0(x, id)) { found = 1; continue; }
            if (x) json_array_add_string_element(a, x);
        }
    } else {
        const char *def[] = { "org.gnome.Nautilus", "chromium", "kitty", NULL };
        for (i = 0; def[i]; i++) if (g_strcmp0(def[i], id)) json_array_add_string_element(a, def[i]); else found = 1;
    }
    if (!found) json_array_add_string_element(a, id);
    json_node_take_array(out, a);
    s = json_to_string(out, TRUE);
    g_mkdir_with_parents(dir, 0755);
    g_file_set_contents(path, s, -1, NULL);
    g_free(s); g_free(path); g_free(dir);
    json_node_unref(out);
    if (n) json_node_unref(n);
    dock_refresh();
}

static int pinned(const char *id) {
    JsonNode *n = load_json(".config/macdock/pinned.json");
    int r = 0;
    guint i;
    if (n && JSON_NODE_HOLDS_ARRAY(n)) {
        JsonArray *a = json_node_get_array(n);
        for (i = 0; i < json_array_get_length(a); i++) if (!g_strcmp0(json_array_get_string_element(a, i), id)) r = 1;
    } else r = !g_strcmp0(id, "org.gnome.Nautilus") || !g_strcmp0(id, "chromium") || !g_strcmp0(id, "kitty");
    if (n) json_node_unref(n);
    return r;
}

static void focus_addr(const char *addr) { hy_focus_window(addr); }

static void launch(GDesktopAppInfo *info, const char *action) {
    GdkAppLaunchContext *ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
    if (action) g_desktop_app_info_launch_action(info, action, G_APP_LAUNCH_CONTEXT(ctx));
    else g_app_info_launch(G_APP_INFO(info), NULL, G_APP_LAUNCH_CONTEXT(ctx), NULL);
    g_object_unref(ctx);
}

static void picked(int id, gpointer data) {
    Pick *k = data;
    guint i;
    if (id >= M_ACT && k->info && k->actions) launch(k->info, k->actions[id - M_ACT]);
    else if (id >= M_WIN && id - M_WIN < (int)k->addrs->len) focus_addr(k->addrs->pdata[id - M_WIN]);
    else switch (id) {
    case M_NEW:  if (k->info) launch(k->info, NULL); break;
    case M_KEEP: pins_toggle(k->id); break;
    case M_QUIT:                                 /* every window of the app, the way Cmd+Q does it */
        for (i = 0; i < k->addrs->len; i++) { focus_addr(k->addrs->pdata[i]); hy_close(); }
        break;
    case M_HIDE:                                 /* to the special "minimized" workspace */
        for (i = 0; i < k->addrs->len; i++) minfx_hide(k->addrs->pdata[i]);
        break;
    case M_SHOWALL: overview_toggle(k->cls ? k->cls : k->id); break;
    case M_TRASH_OPEN: run("nautilus trash:/// 2>/dev/null || xdg-open trash:///"); break;
    case M_TRASH_EMPTY:
        run("gio trash --empty && notify-send -a Trash -i user-trash 'Trash emptied'");
        g_timeout_add(600, (GSourceFunc)(void (*)(void))dock_refresh, NULL);
        break;
    case M_GRID: spot_toggle("apps"); break;
    case M_STACK_OPEN: { char *q = g_shell_quote(stack_folder()), *c = g_strdup_printf("xdg-open %s", q); run(c); g_free(c); g_free(q); break; }
    case M_STACK_REMOVE: cfg_set_bool("dock.downloads", 0); dock_refresh(); break;
    }
}

/* where the minimise animation lands: the centre of the app's icon, in the coordinates of its monitor */
int dock_icon_target(const char *cls, GdkMonitor *mon, double *x, double *y) {
    guint k, i;
    GdkRectangle g;
    for (k = 0; docks && k < docks->len; k++) {
        Dock *d = docks->pdata[k];
        if (d->mon != mon || !d->items) continue;
        for (i = 0; i < d->items->len; i++) {
            Item *it = d->items->pdata[i];
            if (it->kind == IT_APP && matches(it, cls)) {
                gdk_monitor_get_geometry(mon, &g);
                *x = it->x + it->w / 2;
                *y = g.height - MARGIN - PILL_H / 2;
                return 1;
            }
        }
    }
    return 0;
}

/* windows hidden from the menu wait on special:minimized; clicking the icon brings them all back */
static int unhide(Item *it) {
    JsonNode *cl = hypr_json("j/clients"), *aw = hypr_json("j/activeworkspace");
    gint64 ws = aw && JSON_NODE_HOLDS_OBJECT(aw) ? json_object_get_int_member(json_node_get_object(aw), "id") : 1;
    int n = 0;
    guint i;
    for (i = 0; cl && JSON_NODE_HOLDS_ARRAY(cl) && i < json_array_get_length(json_node_get_array(cl)); i++) {
        JsonObject *c = json_array_get_object_element(json_node_get_array(cl), i);
        JsonObject *w = json_object_get_object_member(c, "workspace");
        if (!matches(it, json_object_get_string_member_with_default(c, "class", "")) || !w ||
            g_strcmp0(json_object_get_string_member_with_default(w, "name", ""), "special:minimized")) continue;
        minfx_show(json_object_get_string_member_with_default(c, "address", ""), ws);
        n++;
    }
    if (cl) json_node_unref(cl);
    if (aw) json_node_unref(aw);
    return n;
}

static void context_menu(Dock *d, Item *it, double top) {
    MenuItem m[64];
    int n = 0;
    Pick *k = g_new0(Pick, 1);
    JsonNode *cl = hypr_json("j/clients");
    guint i;
    k->addrs = g_ptr_array_new_with_free_func(g_free);
    if (it->kind == IT_TRASH) {
        m[n++] = (MenuItem){ "Open", M_TRASH_OPEN, 0, NULL };
        m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
        m[n++] = (MenuItem){ "Empty Trash", M_TRASH_EMPTY, 0, NULL };
    } else if (it->kind == IT_GRID) {
        m[n++] = (MenuItem){ "Open Applications", M_GRID, 0, NULL };
    } else if (it->kind == IT_STACK) {
        m[n++] = (MenuItem){ "Open \"Downloads\"", M_STACK_OPEN, 0, NULL };
        m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
        m[n++] = (MenuItem){ "Remove from Dock", M_STACK_REMOVE, 0, NULL };
    } else {
        static char titles[24][96];
        int w = 0;
        k->id = g_strdup(it->id);
        k->info = it->info ? g_object_ref(it->info) : NULL;
        for (i = 0; cl && JSON_NODE_HOLDS_ARRAY(cl) && i < json_array_get_length(json_node_get_array(cl)) && w < 24; i++) {
            JsonObject *c = json_array_get_object_element(json_node_get_array(cl), i);
            const char *cls = json_object_get_string_member_with_default(c, "class", "");
            if (!matches(it, cls)) continue;
            if (!k->cls) k->cls = g_strdup(cls);
            g_strlcpy(titles[w], json_object_get_string_member_with_default(c, "title", cls), sizeof titles[w]);
            if (!*titles[w]) g_strlcpy(titles[w], it->name, sizeof titles[w]);
            g_ptr_array_add(k->addrs, g_strdup(json_object_get_string_member_with_default(c, "address", "")));
            m[n++] = (MenuItem){ titles[w], M_WIN + w, json_object_get_int_member_with_default(c, "focusHistoryID", 9) == 0 ? MENU_CHECK : 0, NULL };
            w++;
        }
        if (w) m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
        if (it->info) {
            k->actions = (char **)g_desktop_app_info_list_actions(it->info);
            for (i = 0; k->actions && k->actions[i] && n < 50; i++) {
                static char names[16][96];
                char *nm = g_desktop_app_info_get_action_name(it->info, k->actions[i]);
                if (i >= 16) break;
                g_strlcpy(names[i], nm ? nm : k->actions[i], sizeof names[i]);
                g_free(nm);
                m[n++] = (MenuItem){ names[i], M_ACT + i, 0, NULL };
            }
            if (!k->actions || !k->actions[0]) m[n++] = (MenuItem){ w ? "New Window" : "Open", M_NEW, 0, NULL };
            m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
            m[n++] = (MenuItem){ "Keep in Dock", M_KEEP, pinned(it->id) ? MENU_CHECK : 0, NULL };
        }
        if (w) {
            m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
            m[n++] = (MenuItem){ w > 1 ? "Hide All Windows" : "Hide", M_HIDE, 0, NULL };
            m[n++] = (MenuItem){ "Show All Windows", M_SHOWALL, 0, NULL };
            m[n++] = (MenuItem){ "Quit", M_QUIT, 0, NULL };
        }
    }
    if (cl) json_node_unref(cl);
    menu_popup(d->mon, it->x + it->w / 2 - 85, top - 8, 1, m, n, picked, k, pick_free);
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer data) {
    Dock *d = data;
    Item *it;
    (void)w;
    d->mx = e->x;
    layout(d);
    if (e->type != GDK_BUTTON_PRESS || d->hov < 0) return TRUE;
    it = d->items->pdata[d->hov];
    if (e->button == 3) {
        GdkRectangle g;
        gdk_monitor_get_geometry(d->mon, &g);
        context_menu(d, it, g.height - MARGIN - PILL_H - ICON * (MAG - 1));
        return TRUE;
    }
    if (e->button == 2 && it->kind == IT_APP && it->info) {     /* middle click: another window */
        launch(it->info, NULL);
        it->bounce = g_get_monotonic_time();
        animate(d);
        return TRUE;
    }
    if (it->kind == IT_GRID) spot_toggle("apps");
    else if (it->kind == IT_STACK) {
        GdkRectangle g;
        gdk_monitor_get_geometry(d->mon, &g);
        stack_toggle(d->mon, it->x + it->w / 2, g.height - MARGIN - PILL_H);
    }
    else if (it->kind == IT_TRASH) run("nautilus trash:/// 2>/dev/null || xdg-open trash:///");
    else if (it->running && e->button == 1 && it->addr) {
        if (!unhide(it)) focus_addr(it->addr);
    } else if (it->info) {
        GdkAppLaunchContext *ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
        g_app_info_launch(G_APP_INFO(it->info), NULL, G_APP_LAUNCH_CONTEXT(ctx), NULL);
        g_object_unref(ctx);
        it->bounce = g_get_monotonic_time();
        animate(d);
    }
    return TRUE;
}

static void event_line(GObject *src, GAsyncResult *res, gpointer data) {
    GDataInputStream *in = G_DATA_INPUT_STREAM(src);
    char *line = g_data_input_stream_read_line_finish(in, res, NULL, NULL);
    const char *want[] = { "openwindow", "closewindow", "movewindow", "workspace", "focusedmon", "activewindowv2",
                           "fullscreen", "changefloatingmode", "activespecial", "configreloaded", NULL };
    int i;
    if (!line) return;
    if (g_str_has_prefix(line, "activelayout>>")) input_event(line + 14);
    if (g_str_has_prefix(line, "activewindow>>")) {     /* "activewindow>>class,title": that app's notifications are seen */
        char *cls = g_strdup(line + 14), *comma = strchr(cls, ',');
        if (comma) *comma = 0;
        notify_app_seen(cls);
        screentime_focus(cls);
        g_free(cls);
    }
    for (i = 0; want[i]; i++)
        if (g_str_has_prefix(line, want[i])) {
            dock_refresh();
            wall_event();
            if (i == 3 || i == 5 || i == 6) focus_event();   /* workspace, focus, full screen: quiet while full screen? */
            break;
        }
    g_free(line);
    g_data_input_stream_read_line_async(in, G_PRIORITY_DEFAULT, NULL, event_line, data);
}

static void listen_events(void) {
    const char *sig = g_getenv("HYPRLAND_INSTANCE_SIGNATURE");
    char *path;
    GSocketClient *client;
    GSocketAddress *addr;
    static GSocketConnection *conn;
    if (!sig) return;
    path = g_strdup_printf("%s/hypr/%s/.socket2.sock", g_get_user_runtime_dir(), sig);
    client = g_socket_client_new();
    addr = g_unix_socket_address_new(path);
    conn = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, NULL);
    if (conn) {
        GDataInputStream *in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(conn)));
        g_data_input_stream_read_line_async(in, G_PRIORITY_DEFAULT, NULL, event_line, NULL);
    }
    g_object_unref(addr);
    g_object_unref(client);
    g_free(path);
}

static void make_docks(void) {
    GdkDisplay *dpy = gdk_display_get_default();
    int i, n = gdk_display_get_n_monitors(dpy);
    for (i = 0; i < (int)docks->len; i++) {
        Dock *d = docks->pdata[i];
        if (d->tick) gtk_widget_remove_tick_callback(d->area, d->tick);
        if (d->hide_timer) g_source_remove(d->hide_timer);
        gtk_widget_destroy(d->win);
        if (d->items) g_ptr_array_unref(d->items);
        g_free(d);
    }
    g_ptr_array_set_size(docks, 0);
    if (!cfg_bool("dock.enabled", 1)) return;
    for (i = 0; i < n; i++) {
        Dock *d = g_new0(Dock, 1);
        d->mon = gdk_display_get_monitor(dpy, i);
        d->mx = -1000;
        d->win = layer_window("glassd-dock", d->mon, GTK_LAYER_SHELL_LAYER_TOP);
        gtk_layer_set_anchor(GTK_WINDOW(d->win), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(d->win), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(d->win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
        gtk_layer_set_exclusive_zone(GTK_WINDOW(d->win), cfg_bool("dock.autohide", 1) ? -1 : (int)(PILL_H + 2 * MARGIN));
        d->area = gtk_drawing_area_new();
        gtk_widget_set_size_request(d->area, -1, WIN_H);
        gtk_widget_add_events(d->area, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK | GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
        g_signal_connect(d->area, "draw", G_CALLBACK(draw), d);
        g_signal_connect(d->area, "motion-notify-event", G_CALLBACK(motion), d);
        g_signal_connect(d->area, "enter-notify-event", G_CALLBACK(enter), d);
        g_signal_connect(d->area, "leave-notify-event", G_CALLBACK(leave), d);
        g_signal_connect(d->area, "button-press-event", G_CALLBACK(press), d);
        {
            static const GtkTargetEntry uri = { "text/uri-list", 0, 0 };
            gtk_drag_dest_set(d->area, GTK_DEST_DEFAULT_DROP, &uri, 1, GDK_ACTION_COPY | GDK_ACTION_MOVE);
            g_signal_connect(d->area, "drag-motion", G_CALLBACK(drag_motion), d);
            g_signal_connect(d->area, "drag-leave", G_CALLBACK(drag_leave), d);
            g_signal_connect(d->area, "drag-data-received", G_CALLBACK(drag_received), d);
        }
        gtk_container_add(GTK_CONTAINER(d->win), d->area);
        gtk_widget_show_all(d->win);
        input_rect(d->win, 0, 0, 1, 1);
        g_ptr_array_add(docks, d);
    }
    dock_refresh();
}

static void monitors_changed(GdkDisplay *dpy, GdkMonitor *m, gpointer u) {
    (void)dpy; (void)m; (void)u;
    make_docks();
}

/* our own settings win; MacShell's are the starting point */
static void read_settings(void) {
    JsonNode *s = load_json(".config/macdock/settings.json");
    double mag = 1.5, size = 49, spacing = 6, margin = 5;
    if (s && JSON_NODE_HOLDS_OBJECT(s)) {
        JsonObject *o = json_node_get_object(s);
        size = json_object_get_double_member_with_default(o, "iconSize", size);
        spacing = json_object_get_double_member_with_default(o, "spacing", spacing);
        margin = json_object_get_double_member_with_default(o, "margin", margin);
        mag = json_object_get_double_member_with_default(o, "magnification", mag);
        HIDE_DELAY = json_object_get_int_member_with_default(o, "hideDelay", HIDE_DELAY);
    }
    if (s) json_node_unref(s);
    ICON = cfg_num("dock.iconSize", size);
    SPACING = cfg_num("dock.spacing", spacing);
    MARGIN = cfg_num("dock.margin", margin);
    MAG = cfg_bool("dock.magnify", 1) ? cfg_num("dock.magnification", mag) : 1.0;
}

void dock_reload(void) {
    read_settings();
    make_docks();
}

void dock_init(void) {
    char *ws = g_build_filename(g_get_user_data_dir(), "icons/WhiteSur-dark", NULL);
    if (g_file_test(ws, G_FILE_TEST_IS_DIR))          /* MacShell uses WhiteSur when it is installed */
        g_object_set(gtk_settings_get_default(), "gtk-icon-theme-name", "WhiteSur-dark", NULL);
    g_free(ws);
    read_settings();
    docks = g_ptr_array_new();
    make_docks();
    listen_events();
    g_signal_connect(gdk_display_get_default(), "monitor-added", G_CALLBACK(monitors_changed), NULL);
    g_signal_connect(gdk_display_get_default(), "monitor-removed", G_CALLBACK(monitors_changed), NULL);
}
