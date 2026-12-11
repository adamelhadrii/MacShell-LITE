/* Minimise animation: a snapshot of the window (grim -T) is pulled into its Dock icon like macOS's genie effect,
 * and flows back out when the window is brought back. The window itself goes to special:minimized, as before.
 * Toggle: minimize.anim (default on). With it off the window just disappears, the way it always did.
 * The overlay exists only for the ~0.4 s the animation takes. */
#include "common.h"

#define STRIP 3.0
#define DURATION 440000.0          /* microseconds */

typedef struct {
    GtkWidget *win, *area;
    cairo_surface_t *img;
    double pw, ph;                 /* snapshot size in pixels */
    double x, y, w, h;             /* window, in this monitor's coordinates */
    double tx, ty;                 /* Dock icon */
    int dir;                       /* 1: into the Dock, -1: out of it */
    gint64 start;
    int moved;
    char *addr;
    gint64 ws;
} Fx;

static GHashTable *snaps;          /* address -> cairo surface of the last snapshot, with its geometry */
typedef struct { cairo_surface_t *img; double pw, ph, x, y, w, h; GdkMonitor *mon; char *cls; } Snap;

static void snap_free(gpointer p) {
    Snap *s = p;
    if (s->img) cairo_surface_destroy(s->img);
    g_free(s->cls);
    g_free(s);
}

static double ease(double t) { t = CLAMP(t, 0, 1); return t * t * (3 - 2 * t); }

static void fx_free(Fx *f) {
    if (f->win) gtk_widget_destroy(f->win);
    if (f->img) cairo_surface_destroy(f->img);
    g_free(f->addr);
    g_free(f);
    trim_later();
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    Fx *f = u;
    double t = CLAMP((g_get_monotonic_time() - f->start) / DURATION, 0, 1), tt = f->dir > 0 ? t : 1 - t;
    double cx0 = f->x + f->w / 2, n = ceil(f->h / STRIP), prev_y = 0, prev_cx = 0, prev_wi = 0, k;
    (void)w;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    for (k = 0; k <= n; k++) {
        double fr = MIN(1.0, k * STRIP / f->h);              /* 0 at the top of the window, 1 at the bottom */
        double p = ease((tt - 0.38 * (1 - fr)) / 0.62);       /* the bottom reaches the Dock first, the top follows */
        double neck = ease(p);
        double y = f->y + k * STRIP, cy = MIN(y, f->y + f->h);
        double yy = cy + (f->ty - cy) * p;
        double cx = cx0 + (f->tx - cx0) * neck;
        double wi = f->w + (16 - f->w) * ease(p * 1.15);
        if (k > 0 && wi > 0.5) {
            double top = prev_y, hh = yy - prev_y;
            if (hh > -0.01) {
                double k2 = f->ph / f->h, sy = (k - 1) * STRIP * k2, sh = MIN(STRIP, f->h - (k - 1) * STRIP) * k2;
                cairo_save(cr);
                cairo_translate(cr, prev_cx - prev_wi / 2, top);
                cairo_scale(cr, prev_wi / f->pw, (hh + 0.7) / MAX(sh, 0.5));
                cairo_translate(cr, 0, -sy);
                cairo_set_source_surface(cr, f->img, 0, 0);
                cairo_rectangle(cr, 0, sy, f->pw, sh);
                cairo_fill(cr);
                cairo_restore(cr);
            }
        }
        prev_y = yy; prev_cx = cx; prev_wi = wi;
    }
    return TRUE;
}

static gboolean tick(GtkWidget *w, GdkFrameClock *clk, gpointer u) {
    Fx *f = u;
    double t = (g_get_monotonic_time() - f->start) / DURATION;
    (void)clk;
    if (f->dir < 0 && !f->moved && t >= 0.88) {            /* the real window takes over under the last frames */
        f->moved = 1;
        hy_focus_window(f->addr);
        hy_move_window_id(f->ws, -1);
    }
    gtk_widget_queue_draw(w);
    if (t >= 1.0 + (f->dir < 0 ? 0.12 : 0)) { fx_free(f); return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

static void play(Snap *s, int dir, const char *addr, gint64 ws) {
    GdkRectangle g;
    Fx *f = g_new0(Fx, 1);
    double tx, ty;
    if (!s->mon) { g_free(f); return; }
    gdk_monitor_get_geometry(s->mon, &g);
    f->img = cairo_surface_reference(s->img);
    f->pw = s->pw; f->ph = s->ph;
    f->x = s->x - g.x; f->y = s->y - g.y; f->w = s->w; f->h = s->h;
    if (!dock_icon_target(s->cls, s->mon, &tx, &ty)) { tx = g.width / 2.0; ty = g.height - 30; }
    f->tx = tx; f->ty = ty;
    f->dir = dir;
    f->addr = g_strdup(addr);
    f->ws = ws;
    f->win = layer_window("glassd-minfx", s->mon, GTK_LAYER_SHELL_LAYER_OVERLAY);
    {
        int k;
        for (k = 0; k < 4; k++) gtk_layer_set_anchor(GTK_WINDOW(f->win), k, TRUE);
    }
    gtk_layer_set_exclusive_zone(GTK_WINDOW(f->win), -1);
    f->area = gtk_drawing_area_new();
    gtk_container_add(GTK_CONTAINER(f->win), f->area);
    g_signal_connect(f->area, "draw", G_CALLBACK(draw), f);
    gtk_widget_show_all(f->win);
    input_rect(f->win, 0, 0, 1, 1);                         /* clicks go to what is underneath */
    f->start = g_get_monotonic_time();
    gtk_widget_add_tick_callback(f->area, tick, f, NULL);
}

/* the window's picture, taken synchronously (grim -T): about 60 ms */
static cairo_surface_t *snapshot(const char *stable, double *pw, double *ph) {
    char *argv[] = { "grim", "-T", (char *)stable, "-t", "ppm", "-", NULL };
    GSubprocess *p = g_subprocess_newv((const char *const *)argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    GBytes *out = NULL;
    GdkPixbufLoader *l;
    GdkPixbuf *pb = NULL;
    cairo_surface_t *s = NULL;
    if (!p) return NULL;
    if (g_subprocess_communicate(p, NULL, NULL, &out, NULL, NULL) && out && g_bytes_get_size(out) > 64) {
        l = gdk_pixbuf_loader_new();
        if (gdk_pixbuf_loader_write(l, g_bytes_get_data(out, NULL), g_bytes_get_size(out), NULL) && gdk_pixbuf_loader_close(l, NULL))
            pb = gdk_pixbuf_loader_get_pixbuf(l);
        if (pb) {
            guchar *px = gdk_pixbuf_get_pixels(pb);
            int k, lit = 0, total = gdk_pixbuf_get_rowstride(pb) * gdk_pixbuf_get_height(pb);
            for (k = 0; k < total && !lit; k += 97) lit = px[k] > 6;
            if (lit) {
                s = gdk_cairo_surface_create_from_pixbuf(pb, 1, NULL);
                *pw = gdk_pixbuf_get_width(pb);
                *ph = gdk_pixbuf_get_height(pb);
            }
        }
        g_object_unref(l);
    }
    if (out) g_bytes_unref(out);
    g_object_unref(p);
    return s;
}

static JsonObject *client(JsonNode *cl, const char *addr) {
    guint i;
    if (!cl || !JSON_NODE_HOLDS_ARRAY(cl)) return NULL;
    for (i = 0; i < json_array_get_length(json_node_get_array(cl)); i++) {
        JsonObject *c = json_array_get_object_element(json_node_get_array(cl), i);
        if (!g_strcmp0(json_object_get_string_member_with_default(c, "address", ""), addr)) return c;
    }
    return NULL;
}

static void move_away(const char *addr) {
    hy_focus_window(addr);
    hy_move_window("special:minimized", 0);
}

void minfx_hide(const char *addr) {
    JsonNode *cl;
    JsonObject *c;
    JsonArray *at, *sz;
    Snap *s = NULL;
    if (!addr || !*addr) return;
    if (!cfg_bool("minimize.anim", 1)) { move_away(addr); return; }
    cl = hypr_json("j/clients");
    c = client(cl, addr);
    at = c ? json_object_get_array_member(c, "at") : NULL;
    sz = c ? json_object_get_array_member(c, "size") : NULL;
    if (c && at && sz && json_object_get_int_member_with_default(json_object_get_object_member(c, "workspace"), "id", 0) > 0 &&
        json_object_get_boolean_member_with_default(c, "mapped", TRUE)) {
        double pw = 0, ph = 0;
        cairo_surface_t *img = snapshot(json_object_get_string_member_with_default(c, "stableId", ""), &pw, &ph);
        if (img) {
            GdkDisplay *dpy = gdk_display_get_default();
            s = g_new0(Snap, 1);
            s->img = img; s->pw = pw; s->ph = ph;
            s->x = json_array_get_double_element(at, 0); s->y = json_array_get_double_element(at, 1);
            s->w = json_array_get_double_element(sz, 0); s->h = json_array_get_double_element(sz, 1);
            s->mon = gdk_display_get_monitor_at_point(dpy, (int)(s->x + s->w / 2), (int)(s->y + s->h / 2));
            s->cls = g_strdup(json_object_get_string_member_with_default(c, "class", ""));
            if (!snaps) snaps = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, snap_free);
            g_hash_table_replace(snaps, g_strdup(addr), s);
        }
    }
    if (cl) json_node_unref(cl);
    move_away(addr);
    if (s) play(s, 1, addr, 0);
}

/* bring a minimised window back to workspace ws, flying out of its Dock icon */
void minfx_show(const char *addr, gint64 ws) {
    Snap *s = snaps ? g_hash_table_lookup(snaps, addr) : NULL;
    if (!cfg_bool("minimize.anim", 1) || !s) {
        hy_focus_window(addr);
        hy_move_window_id(ws, -1);
        return;
    }
    play(s, -1, addr, ws);                                  /* moves the window itself near the end */
}

/* glassd minimize [address]: the focused window by default */
void minfx_command(const char *addr) {
    if (addr && *addr) { minfx_hide(addr); return; }
    {
        JsonNode *n = hypr_json("j/activewindow");
        if (n && JSON_NODE_HOLDS_OBJECT(n)) {
            JsonObject *o = json_node_get_object(n);
            if (json_object_get_int_member_with_default(json_object_get_object_member(o, "workspace"), "id", 0) > 0)
                minfx_hide(json_object_get_string_member_with_default(o, "address", ""));
        }
        if (n) json_node_unref(n);
    }
}
