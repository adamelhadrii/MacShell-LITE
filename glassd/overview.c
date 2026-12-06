/* Mission Control: `glassd overview [all|<window class>]`.
 * The windows of the current desktop fly into a grid of live thumbnails; a strip of desktops along the top
 * shows each one as a mini map. Click a window to go to it, drag it onto a desktop to move it there, click a
 * desktop to switch, "+" makes a new one. With a class it is App Exposé: every window of that app.
 * Thumbnails come from grim's toplevel capture (-T), so the overlay is never in them. Exists only while open. */
#include "common.h"

#define STRIP 118.0
#define GAP 34.0
#define OPEN_US 240000.0
#define SHUT_US 170000.0

typedef struct {
    char *addr, *cls, *title, *stable;
    gint64 ws;
    double rx, ry, rw, rh;          /* real place on the monitor */
    double gx, gy, gw, gh;          /* place in the grid */
    GdkPixbuf *thumb, *icon;
} Win;

typedef struct { gint64 id; double x, y, w, h; int n; } Desk;

static GtkWidget *win, *area;
static GPtrArray *wins;
static GArray *desks;
static char *mon_name, *filter;
static double mw, mh, mscale, mx0, my0, anim, from, to;
static gint64 anim_start, active_ws;
static guint tick_id;
static int hot = -1, hot_desk = -2, closing, drag = -1, dragging;
static double px, py, press_x, press_y;
static char *pick;                  /* address to focus once closed */
static guint generation;

static void win_free(gpointer p) {
    Win *w = p;
    g_free(w->addr); g_free(w->cls); g_free(w->title); g_free(w->stable);
    g_clear_object(&w->thumb); g_clear_object(&w->icon);
    g_free(w);
}

static GdkPixbuf *icon_for(const char *cls) {
    char *id = g_strdup_printf("%s.desktop", cls), *low = g_ascii_strdown(id, -1);
    GDesktopAppInfo *a = g_desktop_app_info_new(id);
    GdkPixbuf *p = NULL;
    if (!a) a = g_desktop_app_info_new(low);
    if (a) {
        GIcon *g = g_app_info_get_icon(G_APP_INFO(a));
        GtkIconInfo *ii = g ? gtk_icon_theme_lookup_by_gicon(gtk_icon_theme_get_default(), g, 128, GTK_ICON_LOOKUP_FORCE_SIZE) : NULL;
        if (ii) { p = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
        g_object_unref(a);
    }
    if (!p) p = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), low[0] ? cls : "application-x-executable", 128, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    if (!p) p = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), "application-x-executable", 128, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    g_free(id); g_free(low);
    return p;
}

static double ease(double t) { t = CLAMP(t, 0, 1); return 1 - pow(1 - t, 3); }

/* fit n windows into the area under the strip, rows of near-equal cells, each thumbnail keeping its shape */
static void layout(void) {
    guint n = wins->len, cols, rows, best = 1, i;
    double top = STRIP + 30, W = mw - 2 * 60, H = mh - top - 70, bestsize = 0;
    if (!n) return;
    for (cols = 1; cols <= n; cols++) {
        double cw, ch, s = 1e9;
        rows = (n + cols - 1) / cols;
        cw = (W - (cols - 1) * GAP) / cols;
        ch = (H - (rows - 1) * GAP) / rows;
        for (i = 0; i < n; i++) { Win *w = wins->pdata[i]; s = MIN(s, MIN(cw / w->rw, ch / w->rh)); }
        if (s > bestsize) { bestsize = s; best = cols; }
    }
    cols = best;
    rows = (n + cols - 1) / cols;
    {
        double cw = (W - (cols - 1) * GAP) / cols, ch = (H - (rows - 1) * GAP) / rows;
        for (i = 0; i < n; i++) {
            Win *w = wins->pdata[i];
            guint r = i / cols, c = i % cols, inrow = MIN(cols, n - r * cols);
            double s = MIN(1.0, MIN(cw / w->rw, ch / w->rh)) * 0.94;
            double rowx = 60 + (W - (inrow * cw + (inrow - 1) * GAP)) / 2;
            w->gw = w->rw * s; w->gh = w->rh * s;
            w->gx = rowx + c * (cw + GAP) + (cw - w->gw) / 2;
            w->gy = top + (H - (rows * ch + (rows - 1) * GAP)) / 2 + r * (ch + GAP) + (ch - w->gh) / 2;
        }
    }
}

typedef struct { guint gen; Win *w; } Cap;

static void captured(GObject *src, GAsyncResult *res, gpointer data) {
    Cap *c = data;
    GBytes *out = NULL;
    if (g_subprocess_communicate_finish(G_SUBPROCESS(src), res, &out, NULL, NULL) && out && c->gen == generation && win) {
        GdkPixbufLoader *l = gdk_pixbuf_loader_new_with_type("pnm", NULL);
        gsize len;
        const guchar *d = g_bytes_get_data(out, &len);
        if (l && len > 64 && gdk_pixbuf_loader_write(l, d, len, NULL) && gdk_pixbuf_loader_close(l, NULL)) {
            GdkPixbuf *p = gdk_pixbuf_loader_get_pixbuf(l);
            guchar *px8 = gdk_pixbuf_get_pixels(p);
            int k, lit = 0, total = gdk_pixbuf_get_rowstride(p) * gdk_pixbuf_get_height(p);
            for (k = 0; k < total && !lit; k += 97) lit = px8[k] > 6;   /* an all-black capture (protected video) is useless */
            if (lit) { g_set_object(&c->w->thumb, p); gtk_widget_queue_draw(area); }
        } else if (l) gdk_pixbuf_loader_close(l, NULL);
        if (l) g_object_unref(l);
    }
    if (out) g_bytes_unref(out);
    g_object_unref(src);
    g_free(c);
}

static void capture(Win *w, const char *stable) {
    char s[32], *argv[] = { "grim", "-s", s, "-T", (char *)stable, "-t", "ppm", "-", NULL };
    GSubprocess *p;
    Cap *c;
    g_ascii_formatd(s, sizeof s, "%.3f", CLAMP(w->gw * 1.1 / w->rw, 0.08, 1.0));
    p = g_subprocess_newv((const char *const *)argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (!p) return;
    c = g_new(Cap, 1);
    c->gen = generation;
    c->w = w;
    g_subprocess_communicate_async(p, NULL, NULL, captured, c);
}

static gint by_ws_then_x(gconstpointer a, gconstpointer b) {
    const Win *x = *(Win **)a, *y = *(Win **)b;
    if (x->ws != y->ws) return x->ws < y->ws ? -1 : 1;
    if (fabs(x->ry - y->ry) > 80) return x->ry < y->ry ? -1 : 1;
    return x->rx < y->rx ? -1 : x->rx > y->rx;
}

static gint by_id(gconstpointer a, gconstpointer b) { const Desk *x = a, *y = b; return x->id < y->id ? -1 : x->id > y->id; }

/* read monitors, desktops and windows; returns the GdkMonitor to open on */
static GdkMonitor *collect(void) {
    JsonNode *mons = hypr_json("j/monitors"), *cls = hypr_json("j/clients"), *wss = hypr_json("j/workspaces");
    GdkDisplay *dpy = gdk_display_get_default();
    GdkMonitor *gm = NULL;
    guint i;
    int k;
    g_ptr_array_set_size(wins, 0);
    g_array_set_size(desks, 0);
    for (i = 0; mons && JSON_NODE_HOLDS_ARRAY(mons) && i < json_array_get_length(json_node_get_array(mons)); i++) {
        JsonObject *m = json_array_get_object_element(json_node_get_array(mons), i);
        if (!json_object_get_boolean_member_with_default(m, "focused", FALSE)) continue;
        g_free(mon_name);
        mon_name = g_strdup(json_object_get_string_member(m, "name"));
        mscale = json_object_get_double_member_with_default(m, "scale", 1);
        mx0 = json_object_get_int_member(m, "x");
        my0 = json_object_get_int_member(m, "y");
        mw = json_object_get_int_member(m, "width") / mscale;
        mh = json_object_get_int_member(m, "height") / mscale;
        if (json_object_get_int_member_with_default(m, "transform", 0) % 2) { double t = mw; mw = mh; mh = t; }
        active_ws = json_object_get_int_member(json_object_get_object_member(m, "activeWorkspace"), "id");
    }
    for (k = 0; k < gdk_display_get_n_monitors(dpy); k++) {
        GdkRectangle g;
        GdkMonitor *m = gdk_display_get_monitor(dpy, k);
        gdk_monitor_get_geometry(m, &g);
        if (g.x == mx0 && g.y == my0) gm = m;
    }
    if (!gm) gm = gdk_display_get_monitor(dpy, 0);
    for (i = 0; wss && JSON_NODE_HOLDS_ARRAY(wss) && i < json_array_get_length(json_node_get_array(wss)); i++) {
        JsonObject *w = json_array_get_object_element(json_node_get_array(wss), i);
        Desk d = { 0 };
        d.id = json_object_get_int_member(w, "id");
        if (d.id <= 0 || g_strcmp0(json_object_get_string_member_with_default(w, "monitor", ""), mon_name)) continue;
        g_array_append_val(desks, d);
    }
    {   /* the active desktop is always there, even when Hyprland has not listed it yet */
        int seen = 0;
        for (i = 0; i < desks->len; i++) seen |= g_array_index(desks, Desk, i).id == active_ws;
        if (!seen && active_ws > 0) { Desk d = { active_ws, 0, 0, 0, 0, 0 }; g_array_append_val(desks, d); }
    }
    g_array_sort(desks, by_id);
    for (i = 0; cls && JSON_NODE_HOLDS_ARRAY(cls) && i < json_array_get_length(json_node_get_array(cls)); i++) {
        JsonObject *c = json_array_get_object_element(json_node_get_array(cls), i);
        JsonObject *ws = json_object_get_object_member(c, "workspace");
        JsonArray *at = json_object_get_array_member(c, "at"), *sz = json_object_get_array_member(c, "size");
        const char *klass = json_object_get_string_member_with_default(c, "class", "");
        gint64 wid = ws ? json_object_get_int_member(ws, "id") : 0;
        Win *w;
        guint j;
        if (!json_object_get_boolean_member_with_default(c, "mapped", TRUE) || !at || !sz) continue;
        for (j = 0; j < desks->len; j++) if (g_array_index(desks, Desk, j).id == wid) g_array_index(desks, Desk, j).n++;
        if (filter && strcmp(filter, "all") ? g_ascii_strcasecmp(filter, klass) : 0) continue;
        if (!filter && wid != active_ws) continue;
        if (filter && !strcmp(filter, "all") && wid <= 0) continue;
        w = g_new0(Win, 1);
        w->addr = g_strdup(json_object_get_string_member_with_default(c, "address", ""));
        w->cls = g_strdup(klass);
        w->title = g_strdup(json_object_get_string_member_with_default(c, "title", klass));
        w->ws = wid;
        w->rx = json_array_get_int_element(at, 0) - mx0;
        w->ry = json_array_get_int_element(at, 1) - my0;
        w->rw = MAX(40, json_array_get_int_element(sz, 0));
        w->rh = MAX(40, json_array_get_int_element(sz, 1));
        if (wid != active_ws) { w->rx = (mw - w->rw) / 2; w->ry = mh + 40; }      /* windows from other desktops rise from below */
        w->icon = icon_for(klass);
        g_ptr_array_add(wins, w);
        w->stable = g_strdup(json_object_get_string_member_with_default(c, "stableId", ""));
    }
    g_ptr_array_sort(wins, by_ws_then_x);
    layout();
    generation++;
    for (i = 0; i < wins->len; i++) {
        Win *w = wins->pdata[i];
        if (*w->stable) capture(w, w->stable);
    }
    if (mons) json_node_unref(mons);
    if (cls) json_node_unref(cls);
    if (wss) json_node_unref(wss);
    {   /* the desktop strip, centred */
        double dh = 74, dw = dh * mw / mh, total = desks->len * (dw + 18) + 54;
        double x = (mw - total) / 2;
        for (i = 0; i < desks->len; i++, x += dw + 18) {
            Desk *d = &g_array_index(desks, Desk, i);
            d->x = x; d->y = 22; d->w = dw; d->h = dh;
        }
    }
    return gm;
}

static void picture(cairo_t *cr, GdkPixbuf *p, double x, double y, double w, double h, double r) {
    cairo_save(cr);
    rrect(cr, x, y, w, h, r);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, w / gdk_pixbuf_get_width(p), h / gdk_pixbuf_get_height(p));
    gdk_cairo_set_source_pixbuf(cr, p, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void icon_at(cairo_t *cr, GdkPixbuf *p, double cx, double cy, double size) {
    if (!p) return;
    cairo_save(cr);
    cairo_translate(cr, cx - size / 2, cy - size / 2);
    cairo_scale(cr, size / gdk_pixbuf_get_width(p), size / gdk_pixbuf_get_height(p));
    gdk_cairo_set_source_pixbuf(cr, p, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void place(Win *w, double t, double *x, double *y, double *ww, double *hh) {
    *x = w->rx + (w->gx - w->rx) * t;
    *y = w->ry + (w->gy - w->ry) * t;
    *ww = w->rw + (w->gw - w->rw) * t;
    *hh = w->rh + (w->gh - w->rh) * t;
}

static gboolean draw(GtkWidget *wd, cairo_t *cr, gpointer u) {
    double t = ease(anim), ar, ag, ab;
    guint i;
    char lab[32];
    (void)wd; (void)u;
    accent(&ar, &ag, &ab);
    cairo_set_source_rgba(cr, 0.02, 0.04, 0.09, 0.5 * t);
    cairo_paint(cr);

    cairo_push_group(cr);                                   /* the desktop strip slides down from the top */
    cairo_translate(cr, 0, -(1 - t) * (STRIP + 20));
    for (i = 0; i < desks->len; i++) {
        Desk *d = &g_array_index(desks, Desk, i);
        guint j;
        glass(cr, d->x, d->y, d->w, d->h, 9, (int)i == hot_desk ? 0.30 : 0.50);
        for (j = 0; j < wins->len && !filter; j++) {    /* mini map of the active desktop's windows */
            Win *w = wins->pdata[j];
            double k = d->w / mw;
            if (w->ws != d->id || d->id != active_ws) continue;
            rrect(cr, d->x + w->rx * k, d->y + w->ry * k, w->rw * k, w->rh * k, 2);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.16);
            cairo_fill(cr);
            icon_at(cr, w->icon, d->x + (w->rx + w->rw / 2) * k, d->y + (w->ry + w->rh / 2) * k, MIN(20, w->rh * k * 0.6));
        }
        if (d->id == active_ws) {
            rrect(cr, d->x - 2.5, d->y - 2.5, d->w + 5, d->h + 5, 11);
            cairo_set_source_rgba(cr, ar, ag, ab, 0.95);
            cairo_set_line_width(cr, 2.5);
            cairo_stroke(cr);
        }
        if (d->id != active_ws && d->n) { g_snprintf(lab, sizeof lab, "%d", d->n); text(cr, lab, d->x + d->w / 2, d->y + d->h / 2 - 9, 14, 600, 0.7, 0, 1); }
        g_snprintf(lab, sizeof lab, "Desktop %d", (int)d->id);
        text(cr, lab, d->x + d->w / 2, d->y + d->h + 6, 11.5, d->id == active_ws ? 700 : 500, 0.92, 0, 1);
    }
    if (desks->len) {
        Desk *d = &g_array_index(desks, Desk, desks->len - 1);
        double x = d->x + d->w + 18, y = d->y + d->h / 2 - 18;
        glass(cr, x, y, 36, 36, 18, hot_desk == -1 ? 0.25 : 0.5);
        text(cr, "+", x + 18, y + 5, 20, 500, 0.9, 0, 1);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, t);

    if (!wins->len) text(cr, filter ? "No windows" : "No windows on this desktop", mw / 2, mh / 2, 16, 600, 0.75 * t, 0, 1);
    for (i = 0; i < wins->len; i++) {
        Win *w = wins->pdata[i];
        double x, y, ww, hh, r = 10;
        if ((int)i == drag && dragging) continue;
        place(w, t, &x, &y, &ww, &hh);
        cairo_save(cr);
        rrect(cr, x + 2, y + 6, ww, hh, r);                 /* shadow */
        cairo_set_source_rgba(cr, 0, 0, 0, 0.28 * t);
        cairo_fill(cr);
        cairo_restore(cr);
        if (w->thumb) picture(cr, w->thumb, x, y, ww, hh, r);
        else {
            glass(cr, x, y, ww, hh, r, 0.55);
            icon_at(cr, w->icon, x + ww / 2, y + hh / 2, MIN(96, MIN(ww, hh) * 0.45));
        }
        if ((int)i == hot && !closing) {
            rrect(cr, x - 4, y - 4, ww + 8, hh + 8, r + 3);
            cairo_set_source_rgba(cr, ar, ag, ab, 0.95);
            cairo_set_line_width(cr, 3.5);
            cairo_stroke(cr);
            {   /* the title in a pill under the window, the close button on its corner */
                PangoLayout *l = gtk_widget_create_pango_layout(area, w->title);
                int tw, th;
                double bw;
                pango_layout_get_pixel_size(l, &tw, &th);
                g_object_unref(l);
                bw = MIN(tw + 30, MAX(ww, 220));
                glass(cr, x + ww / 2 - bw / 2, y + hh + 10, bw, 26, 13, 0.6);
                text(cr, w->title, x + ww / 2, y + hh + 15, 12.5, 600, 0.97, bw - 22, 1);
                cairo_new_path(cr);
                cairo_arc(cr, x + 2, y + 2, 11, 0, 2 * G_PI);
                cairo_set_source_rgba(cr, 0.12, 0.12, 0.14, 0.9);
                cairo_fill_preserve(cr);
                cairo_set_source_rgba(cr, 1, 1, 1, 0.5);
                cairo_set_line_width(cr, 1);
                cairo_stroke(cr);
                cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
                cairo_set_line_width(cr, 1.8);
                cairo_move_to(cr, x - 2, y - 2); cairo_line_to(cr, x + 6, y + 6);
                cairo_move_to(cr, x + 6, y - 2); cairo_line_to(cr, x - 2, y + 6);
                cairo_stroke(cr);
            }
        } else if (filter && !closing) text(cr, w->title, x + ww / 2, y + hh + 10, 11.5, 500, 0.8 * t, ww, 1);
    }
    if (drag >= 0 && dragging) {                            /* the window being carried follows the pointer at half size */
        Win *w = wins->pdata[drag];
        double k = MIN(0.5, 240 / MAX(w->gw, w->gh)), ww = w->gw * k, hh = w->gh * k;
        if (w->thumb) picture(cr, w->thumb, px - ww / 2, py - hh / 2, ww, hh, 8);
        else { glass(cr, px - ww / 2, py - hh / 2, ww, hh, 8, 0.55); icon_at(cr, w->icon, px, py, MIN(64, hh * 0.5)); }
    }
    return FALSE;
}

static gboolean tick(GtkWidget *w, GdkFrameClock *fc, gpointer u) {
    double p = (g_get_monotonic_time() - anim_start) / (closing ? SHUT_US : OPEN_US);
    (void)w; (void)fc; (void)u;
    anim = from + (to - from) * CLAMP(p, 0, 1);
    gtk_widget_queue_draw(area);
    if (p < 1) return G_SOURCE_CONTINUE;
    tick_id = 0;
    if (closing) {
        char *go = pick;
        pick = NULL;
        gtk_widget_destroy(win);
        win = area = NULL;
        g_ptr_array_set_size(wins, 0);
        closing = 0;
        if (go) {
            char *s = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", go);
            hypr_dispatch(s);
            g_free(s);
            g_free(go);
        }
        trim_later();
    }
    return G_SOURCE_REMOVE;
}

static void animate_to(double target) {
    from = anim; to = target;
    anim_start = g_get_monotonic_time();
    if (!tick_id) tick_id = gtk_widget_add_tick_callback(area, tick, NULL, NULL);
}

static void ov_close(const char *addr) {
    if (!win || closing) return;
    closing = 1;
    g_free(pick);
    pick = g_strdup(addr);
    if (addr) {                                            /* the chosen window flies home; others too */
        guint i;
        for (i = 0; i < wins->len; i++) { Win *w = wins->pdata[i]; if (!strcmp(w->addr, addr) && w->ws != active_ws) { w->rx = 0; w->ry = 0; w->rw = mw; w->rh = mh; } }
    }
    animate_to(0);
}

static int window_at(double x, double y) {
    int i;
    for (i = (int)wins->len - 1; i >= 0; i--) {
        Win *w = wins->pdata[i];
        if (x >= w->gx - 12 && x <= w->gx + w->gw + 4 && y >= w->gy - 12 && y <= w->gy + w->gh + 4) return i;
    }
    return -1;
}

static int desk_at(double x, double y) {             /* -1 is the "+" button, -2 nothing */
    guint i;
    for (i = 0; i < desks->len; i++) {
        Desk *d = &g_array_index(desks, Desk, i);
        if (x >= d->x && x <= d->x + d->w && y >= d->y && y <= d->y + d->h + 20) return i;
    }
    if (desks->len) {
        Desk *d = &g_array_index(desks, Desk, desks->len - 1);
        if (x >= d->x + d->w + 18 && x <= d->x + d->w + 54 && y >= d->y && y <= d->y + d->h) return -1;
    }
    return -2;
}

static gint64 new_desk_id(void) {
    gint64 m = 0;
    guint i;
    JsonNode *wss = hypr_json("j/workspaces");
    for (i = 0; wss && JSON_NODE_HOLDS_ARRAY(wss) && i < json_array_get_length(json_node_get_array(wss)); i++)
        m = MAX(m, json_object_get_int_member(json_array_get_object_element(json_node_get_array(wss), i), "id"));
    if (wss) json_node_unref(wss);
    return m + 1;
}

static gboolean rebuild(gpointer u) {
    (void)u;
    if (!win || closing) return G_SOURCE_REMOVE;
    collect();
    hot = -1;
    gtk_widget_queue_draw(area);
    return G_SOURCE_REMOVE;
}

static void go_desk(gint64 id) {
    char *s = g_strdup_printf("hl.dsp.focus({ workspace = %" G_GINT64_FORMAT " })", id);
    hypr_dispatch(s);
    g_free(s);
    g_timeout_add(60, rebuild, NULL);
}

static void move_to_desk(Win *w, gint64 id) {
    char *s = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", w->addr);
    hypr_dispatch(s);
    g_free(s);
    s = g_strdup_printf("hl.dsp.window.move({ workspace = %" G_GINT64_FORMAT ", follow = false })", id);
    hypr_dispatch(s);
    g_free(s);
    g_timeout_add(60, rebuild, NULL);
}

static void close_window(Win *w) {
    char *s = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", w->addr);
    hypr_dispatch(s);
    hypr_dispatch("hl.dsp.window.close()");
    g_free(s);
    g_timeout_add(250, rebuild, NULL);
}

static gboolean motion(GtkWidget *wd, GdkEventMotion *e, gpointer u) {
    int h = window_at(e->x, e->y), d = desk_at(e->x, e->y);
    (void)wd; (void)u;
    px = e->x; py = e->y;
    if (drag >= 0 && !dragging && hypot(e->x - press_x, e->y - press_y) > 8) dragging = 1;
    if (dragging) { hot_desk = d; gtk_widget_queue_draw(area); return TRUE; }
    if (h != hot || d != hot_desk) { hot = h; hot_desk = d; gtk_widget_queue_draw(area); }
    return TRUE;
}

static gboolean press(GtkWidget *wd, GdkEventButton *e, gpointer u) {
    int h = window_at(e->x, e->y);
    (void)wd; (void)u;
    if (e->type != GDK_BUTTON_PRESS || closing || anim < 0.9) return TRUE;
    press_x = e->x; press_y = e->y;
    if (h >= 0) {
        Win *w = wins->pdata[h];
        if (e->button == 2 || (e->button == 1 && hypot(e->x - w->gx - 2, e->y - w->gy - 2) < 12)) { close_window(w); return TRUE; }
        if (e->button == 1) drag = h;
    }
    return TRUE;
}

static gboolean release(GtkWidget *wd, GdkEventButton *e, gpointer u) {
    int h = window_at(e->x, e->y), d = desk_at(e->x, e->y);
    (void)wd; (void)u;
    if (closing || e->button != 1) return TRUE;
    if (dragging && drag >= 0) {
        Win *w = wins->pdata[drag];
        gint64 id = d >= 0 ? g_array_index(desks, Desk, d).id : d == -1 ? new_desk_id() : 0;
        drag = -1; dragging = 0;
        if (id && id != w->ws) move_to_desk(w, id);
        gtk_widget_queue_draw(area);
        return TRUE;
    }
    drag = -1;
    if (h >= 0) ov_close(((Win *)wins->pdata[h])->addr);
    else if (d >= 0) { if (g_array_index(desks, Desk, d).id != active_ws) go_desk(g_array_index(desks, Desk, d).id); else ov_close(NULL); }
    else if (d == -1) go_desk(new_desk_id());
    else ov_close(NULL);
    return TRUE;
}

static void step(int dx, int dy) {                     /* arrow keys: the nearest window in that direction */
    Win *c;
    int i, best = -1;
    double bd = 1e9;
    if (!wins->len) return;
    if (hot < 0) { hot = 0; gtk_widget_queue_draw(area); return; }
    c = wins->pdata[hot];
    for (i = 0; i < (int)wins->len; i++) {
        Win *w = wins->pdata[i];
        double vx = (w->gx + w->gw / 2) - (c->gx + c->gw / 2), vy = (w->gy + w->gh / 2) - (c->gy + c->gh / 2), dist;
        if (i == hot || vx * dx + vy * dy <= 0) continue;
        dist = hypot(vx, vy) + fabs(dx ? vy : vx) * 2;
        if (dist < bd) { bd = dist; best = i; }
    }
    if (best >= 0) hot = best;
    gtk_widget_queue_draw(area);
}

static gboolean key(GtkWidget *wd, GdkEventKey *e, gpointer u) {
    (void)wd; (void)u;
    if (closing) return TRUE;
    switch (e->keyval) {
    case GDK_KEY_Escape: case GDK_KEY_Super_L: case GDK_KEY_Super_R: ov_close(NULL); break;
    case GDK_KEY_Left:  step(-1, 0); break;
    case GDK_KEY_Right: step(1, 0); break;
    case GDK_KEY_Up:    step(0, -1); break;
    case GDK_KEY_Down:  step(0, 1); break;
    case GDK_KEY_Tab:   if (wins->len) { hot = (hot + 1) % wins->len; gtk_widget_queue_draw(area); } break;
    case GDK_KEY_ISO_Left_Tab: if (wins->len) { hot = hot <= 0 ? (int)wins->len - 1 : hot - 1; gtk_widget_queue_draw(area); } break;
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_space:
        ov_close(hot >= 0 ? ((Win *)wins->pdata[hot])->addr : NULL);
        break;
    case GDK_KEY_w: case GDK_KEY_q: case GDK_KEY_Delete:
        if (hot >= 0) close_window(wins->pdata[hot]);
        break;
    default:
        if (e->keyval >= GDK_KEY_1 && e->keyval <= GDK_KEY_9) go_desk(e->keyval - GDK_KEY_0);
    }
    return TRUE;
}

void overview_toggle(const char *what) {
    GdkMonitor *gm;
    int i;
    if (win) { ov_close(NULL); return; }
    if (!wins) { wins = g_ptr_array_new_with_free_func(win_free); desks = g_array_new(FALSE, TRUE, sizeof(Desk)); }
    g_free(filter);
    filter = what && *what ? g_strdup(what) : NULL;
    panel_close();
    gm = collect();
    win = layer_window("glassd-overview", gm, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    area = gtk_drawing_area_new();
    gtk_widget_add_events(area, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(area, "button-release-event", G_CALLBACK(release), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    anim = 0; hot = -1; hot_desk = -2; drag = -1; dragging = 0; closing = 0;
    gtk_widget_show_all(win);
    animate_to(1);
}
