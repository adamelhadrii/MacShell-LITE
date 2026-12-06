/* Desktop widgets (clock, calendar, picture, player) at the positions saved by MacShell. The player is in media.c.
 * Edit Widgets (right-click a widget, Spotlight, Settings or `glassd widgets edit`) moves, resizes, removes and adds them
 * on the desktop itself, with a gallery of live previews along the bottom. */
#include "common.h"

typedef struct { char *type, *src; double x, y, w, h, unit; GdkPixbuf *pix; int idx; char size[8]; } Wid;

static Wid wid[16];
static int nwid;
static GPtrArray *areas, *windows;
static guint minute_source;
static double ox, oy, bw, bh, wscale = 1;
static GtkWidget *ed_win, *ed_area;     /* Edit Widgets, while it is open */
static void widget_menu(int i);

static void redraw(void) {
    guint i;
    for (i = 0; areas && i < areas->len; i++) gtk_widget_queue_draw(areas->pdata[i]);
    if (ed_area) gtk_widget_queue_draw(ed_area);
}

/* the player changes while a song plays: repaint its rectangle, not the clock and calendar with it */
static void redraw_player(void) {
    guint i;
    int n;
    for (i = 0; areas && i < areas->len; i++)
        for (n = 0; n < nwid; n++)
            if (!strcmp(wid[n].type, "player"))
                gtk_widget_queue_draw_area(areas->pdata[i], wid[n].x - ox, wid[n].y - oy, wid[n].w + 1, wid[n].h + 1);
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

/* ---------------- Batteries: this computer and connected devices, from /sys (redrawn once a minute) ---------------- */
typedef struct { char name[48]; int pct, charging, laptop; } Batt;

static char *sys_read(const char *dev, const char *f) {
    char *p = g_build_filename("/sys/class/power_supply", dev, f, NULL), *s = NULL;
    g_file_get_contents(p, &s, NULL, NULL);
    g_free(p);
    return s ? g_strstrip(s) : g_strdup("");
}

static int read_batteries(Batt *b, int max) {
    GDir *d = g_dir_open("/sys/class/power_supply", 0, NULL);
    const char *e;
    int n = 0, i;
    while (d && (e = g_dir_read_name(d)) && n < max) {
        char *type = sys_read(e, "type"), *cap = sys_read(e, "capacity"), *st = sys_read(e, "status"), *scope = sys_read(e, "scope"), *model = sys_read(e, "model_name");
        if (!strcmp(type, "Battery") && *cap) {
            b[n].pct = CLAMP(atoi(cap), 0, 100);
            b[n].charging = !strcmp(st, "Charging") || !strcmp(st, "Full");
            b[n].laptop = strcmp(scope, "Device") != 0;
            g_strlcpy(b[n].name, b[n].laptop ? "This Computer" : *model ? model : e, sizeof b[n].name);
            n++;
        }
        g_free(type); g_free(cap); g_free(st); g_free(scope); g_free(model);
    }
    if (d) g_dir_close(d);
    for (i = 1; i < n; i++) if (b[i].laptop && !b[0].laptop) { Batt t = b[0]; b[0] = b[i]; b[i] = t; }   /* the computer first */
    return n;
}

static const char *batt_glyph(const Batt *b) {
    char *low = g_ascii_strdown(b->name, -1);
    const char *g = "\xf3\xb0\x81\xb9";                                                   /* battery */
    if (b->laptop) g = "\xf3\xb0\x8c\xa2";                                                /* laptop */
    else if (strstr(low, "mouse") || strstr(low, "mx ")) g = "\xf3\xb0\x8d\xbd";
    else if (strstr(low, "keyboard") || strstr(low, "keys")) g = "\xf3\xb0\x8c\x8c";
    else if (strstr(low, "head") || strstr(low, "bud") || strstr(low, "pod") || strstr(low, "ear")) g = "\xf3\xb0\x8b\x8b";
    else if (strstr(low, "controller") || strstr(low, "pad")) g = "\xf3\xb0\xba\xb5";
    g_free(low);
    return g;
}

static void ring(cairo_t *cr, const Batt *b, double cx, double cy, double r, double k) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string("Symbols Nerd Font");
    char pct[8];
    int tw, th;
    cairo_set_line_width(cr, 5 * k);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.18);
    cairo_arc(cr, cx, cy, r, 0, 2 * G_PI);
    cairo_stroke(cr);
    if (b->charging || b->pct > 20) cairo_set_source_rgb(cr, 0.19, 0.82, 0.35);
    else cairo_set_source_rgb(cr, 1.0, 0.27, 0.23);
    if (b->pct > 0) { cairo_arc(cr, cx, cy, r, -G_PI / 2, -G_PI / 2 + 2 * G_PI * b->pct / 100.0); cairo_stroke(cr); }
    pango_font_description_set_absolute_size(f, r * 0.85 * PANGO_SCALE);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, b->charging ? "\xf3\xb1\x90\x8b" : batt_glyph(b), -1);   /* a bolt while charging */
    pango_layout_get_pixel_size(l, &tw, &th);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
    cairo_move_to(cr, cx - tw / 2.0, cy - th / 2.0);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
    g_snprintf(pct, sizeof pct, "%d%%", b->pct);
    text(cr, pct, cx, cy + r + 7 * k, 12.5 * k, 600, 0.95, 0, 1);
}

static void batteries_face(cairo_t *cr, Wid *w) {
    Batt b[4];
    int n = read_batteries(b, 4), i;
    double k = w->unit / 167.0;
    glass(cr, w->x, w->y, w->w, w->h, 24, 0.27);
    if (!n) { text(cr, "No batteries", w->x + w->w / 2, w->y + w->h / 2 - 8 * k, 13 * k, 600, 0.7, 0, 1); return; }
    if (w->w > w->unit * 1.5) {                              /* medium: a row of rings with names */
        for (i = 0; i < 4; i++) {
            double cx = w->x + w->w * (i + 0.5) / 4, cy = w->y + w->h * 0.40;
            if (i < n) {
                ring(cr, &b[i], cx, cy, 27 * k, k);
                text(cr, b[i].name, cx, w->y + w->h - 30 * k, 10.5 * k, 500, 0.6, w->w / 4 - 8 * k, 1);
            } else {
                cairo_set_line_width(cr, 5 * k);
                cairo_set_source_rgba(cr, 1, 1, 1, 0.10);
                cairo_arc(cr, cx, cy, 27 * k, 0, 2 * G_PI);
                cairo_stroke(cr);
            }
        }
    } else if (n == 1) {                                     /* small, one battery: a big ring */
        ring(cr, &b[0], w->x + w->w / 2, w->y + w->h * 0.42, 40 * k, k);
    } else for (i = 0; i < n; i++)                          /* small: two by two */
        ring(cr, &b[i], w->x + w->w * (i % 2 ? 0.72 : 0.28), w->y + w->h * (i / 2 ? 0.70 : 0.27), 22 * k, k);
}

/* ---------------- Notes: ~/.config/macwidgets/notes.md (the file MacShell's Notes widget uses) ---------------- */
static char *notes_path(void) { return g_build_filename(g_get_home_dir(), ".config/macwidgets/notes.md", NULL); }

static void notes_face(cairo_t *cr, Wid *w) {
    char *p = notes_path(), *s = NULL, **lines;
    GString *body = g_string_new(NULL);
    double k = w->unit / 167.0, pad = 15 * k;
    PangoLayout *l;
    PangoFontDescription *f;
    int i;
    g_file_get_contents(p, &s, NULL, NULL);
    g_free(p);
    lines = g_strsplit(s ? s : "", "\n", -1);
    for (i = 0; lines[i]; i++) {                             /* plain text: markdown marks dropped */
        char *t = g_strstrip(lines[i]);
        while (*t == '#') t++;
        if ((*t == '-' || *t == '*') && t[1] == ' ') { g_string_append(body, "\xe2\x80\xa2 "); t += 2; }
        g_string_append(body, g_strstrip(t));
        g_string_append_c(body, '\n');
    }
    g_strfreev(lines);
    g_free(s);
    glass(cr, w->x, w->y, w->w, w->h, 24, 0.27);
    cairo_new_path(cr);
    cairo_save(cr);                                          /* the yellow header of Notes, inside the rounded card */
    rrect(cr, w->x, w->y, w->w, w->h, 24);
    cairo_clip(cr);
    cairo_rectangle(cr, w->x, w->y, w->w, 34 * k);
    cairo_set_source_rgba(cr, 1.0, 0.80, 0.0, 0.85);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_new_path(cr);
    text(cr, "Notes", w->x + pad, w->y + 8 * k, 13.5 * k, 700, 0.97, 0, 0);
    g_strchomp(body->str);
    l = pango_cairo_create_layout(cr);
    f = pango_font_description_from_string(UI_FONT);
    pango_font_description_set_absolute_size(f, 12.5 * k * PANGO_SCALE);
    pango_font_description_set_weight(f, 500);
    pango_layout_set_font_description(l, f);
    pango_layout_set_width(l, (w->w - 2 * pad) * PANGO_SCALE);
    pango_layout_set_height(l, (w->h - 34 * k - 2 * pad + 4 * k) * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_text(l, *body->str ? body->str : "Click to write a note.", -1);
    cairo_set_source_rgba(cr, 1, 1, 1, *body->str ? 0.95 : 0.55);
    cairo_move_to(cr, w->x + pad, w->y + 34 * k + pad * 0.7);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
    g_string_free(body, TRUE);
}

static void notes_open(void) {
    char *p = notes_path(), *dir = g_path_get_dirname(p), *uri;
    g_mkdir_with_parents(dir, 0755);
    if (!g_file_test(p, G_FILE_TEST_EXISTS)) g_file_set_contents(p, "", 0, NULL);
    uri = g_filename_to_uri(p, NULL, NULL);
    if (uri) g_app_info_launch_default_for_uri(uri, NULL, NULL);
    g_free(uri); g_free(dir); g_free(p);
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

static void face(cairo_t *cr, Wid *w) {
    if (!strcmp(w->type, "clock")) clock_face(cr, w);
    else if (!strcmp(w->type, "calendar")) calendar_face(cr, w);
    else if (!strcmp(w->type, "player")) media_draw(cr, w->x, w->y, w->w);
    else if (!strcmp(w->type, "weather")) weather_draw(cr, w->x, w->y, w->w, w->h, w->unit);
    else if (!strcmp(w->type, "batteries")) batteries_face(cr, w);
    else if (!strcmp(w->type, "notes")) notes_face(cr, w);
    else if (w->pix) {
        cover(cr, w->pix, w->x, w->y, w->w, w->h, 24);
        rrect(cr, w->x + 0.5, w->y + 0.5, w->w - 1, w->h - 1, 23.5);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.22);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    } else {
        glass(cr, w->x, w->y, w->w, w->h, 24, 0.20);
        if (!strcmp(w->type, "image")) text(cr, "No picture chosen", w->x + w->w / 2, w->y + w->h / 2 - 8, 11.5, 600, 0.6, w->w - 24, 1);
    }
}

static gboolean draw(GtkWidget *gw, cairo_t *cr, gpointer u) {
    int i;
    (void)gw; (void)u;
    cairo_translate(cr, -ox, -oy);
    for (i = 0; i < nwid; i++) {
        Wid *w = &wid[i];
        GdkRectangle clip, box = { w->x, w->y, w->w, w->h };
        if (gdk_cairo_get_clip_rectangle(cr, &clip) && !gdk_rectangle_intersect(&clip, &box, NULL)) continue;
        face(cr, w);
    }
    return FALSE;
}

/* the player under the pointer; a drag keeps its widget even when the pointer leaves it */
static Wid *grabbed;

static gboolean press(GtkWidget *gw, GdkEventButton *e, gpointer u) {
    int i;
    (void)gw; (void)u;
    if (e->button == 3 && e->type == GDK_BUTTON_PRESS) {
        for (i = nwid - 1; i >= 0; i--) {
            Wid *w = &wid[i];
            double x = e->x + ox - w->x, y = e->y + oy - w->y;
            if (x >= 0 && x <= w->w && y >= 0 && y <= w->h) { widget_menu(i); break; }
        }
        return TRUE;
    }
    if (e->button != 1 || e->type != GDK_BUTTON_PRESS) return TRUE;
    for (i = 0; i < nwid; i++) {
        Wid *w = &wid[i];
        double x = e->x + ox - w->x, y = e->y + oy - w->y;
        if (x < 0 || x > w->w || y < 0 || y > w->h) continue;
        if (!strcmp(w->type, "notes")) { notes_open(); break; }
        if (strcmp(w->type, "player")) continue;
        grabbed = w;
        media_press(x, y, w->w);
    }
    return TRUE;
}

static gboolean motion(GtkWidget *gw, GdkEventMotion *e, gpointer u) {
    (void)gw; (void)u;
    if (grabbed) media_drag(e->x + ox - grabbed->x, grabbed->w);
    return TRUE;
}

static gboolean release(GtkWidget *gw, GdkEventButton *e, gpointer u) {
    (void)gw; (void)u;
    if (e->button == 1 && grabbed) { media_release(e->x + ox - grabbed->x, grabbed->w); grabbed = NULL; }
    return TRUE;
}

static gboolean scroll(GtkWidget *gw, GdkEventScroll *e, gpointer u) {
    int i, dir = e->direction == GDK_SCROLL_UP ? -1 : e->direction == GDK_SCROLL_DOWN ? 1 : 0;
    (void)gw; (void)u;
    if (e->direction == GDK_SCROLL_SMOOTH) dir = e->delta_y < 0 ? -1 : e->delta_y > 0 ? 1 : 0;
    for (i = 0; dir && i < nwid; i++) {
        Wid *w = &wid[i];
        double x = e->x + ox - w->x, y = e->y + oy - w->y;
        if (!strcmp(w->type, "player") && x >= 0 && x <= w->w && y >= 0 && y <= w->h) media_scroll(y, dir);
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

/* every widget glassd can draw, with the sizes each one supports (Settings > Widgets lists them in this order) */
const WidgetKind widget_kinds[] = {
    { "weather",   "Weather",     "Current conditions, hourly and daily forecast", "SML" },
    { "calendar",  "Calendar",    "Today's date and the month",                    "S" },
    { "clock",     "Clock",       "Clock face with the minutes around it",         "S" },
    { "player",    "Now Playing", "Song, cover art, controls and lyrics",          "M" },
    { "batteries", "Batteries",   "This computer and connected devices",           "SM" },
    { "notes",     "Notes",       "Your notes file; click it to edit",             "SM" },
    { "image",     "Picture",     "A picture you choose",                          "SML" },
    { NULL, NULL, NULL, NULL } };

static int known(const char *type) {
    int i;
    for (i = 0; widget_kinds[i].type; i++) if (!g_strcmp0(widget_kinds[i].type, type)) return 1;
    return 0;
}

/* footprint of a widget on the desktop */
static void dims(const char *type, const char *size, double scale, double *w, double *h) {
    double small = 186 * scale;
    *w = g_strcmp0(size, "small") ? small * 2 + 21 * scale : small;
    *h = g_strcmp0(size, "large") ? small : *w;
    if (!g_strcmp0(type, "player")) *h = media_height();   /* room for lyrics and the seek bar */
}

static void load(void) {
    JsonNode *s = load_json(".config/macwidgets/settings.json");
    JsonArray *a;
    double scale, x2 = 0, y2 = 0;
    guint i;
    if (!s || !JSON_NODE_HOLDS_OBJECT(s)) return;
    scale = json_object_get_double_member_with_default(json_node_get_object(s), "widgetScale", 1.0);
    wscale = scale;
    a = json_object_get_array_member(json_node_get_object(s), "widgets");
    for (i = 0; a && i < json_array_get_length(a) && nwid < 16; i++) {
        JsonObject *o = json_array_get_object_element(a, i);
        Wid *w = &wid[nwid];
        const char *size = json_object_get_string_member_with_default(o, "size", "small");
        if (!known(json_object_get_string_member_with_default(o, "type", ""))) continue;
        w->type = g_strdup(json_object_get_string_member_with_default(o, "type", ""));
        w->idx = i;
        g_strlcpy(w->size, size, sizeof w->size);
        w->src = g_strdup(json_object_get_string_member_with_default(o, "src", ""));
        w->x = json_object_get_double_member_with_default(o, "x", 0);
        w->y = json_object_get_double_member_with_default(o, "y", 0);
        dims(w->type, size, scale, &w->w, &w->h);
        w->unit = 186 * scale;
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
    int i, weather = 0;
    nwid = 0;
    ox = oy = bw = bh = 0;
    if (cfg_bool("widgets.enabled", 1)) load();
    for (i = 0; i < nwid; i++) weather |= !strcmp(wid[i].type, "weather");
    weather_active(weather, redraw);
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
        gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK |
                              GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
        g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
        g_signal_connect(area, "button-release-event", G_CALLBACK(release), NULL);
        g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), NULL);
        g_signal_connect(area, "scroll-event", G_CALLBACK(scroll), NULL);
        gtk_container_add(GTK_CONTAINER(win), area);
        gtk_widget_show_all(win);
        if (ed_win) gtk_widget_hide(win);              /* Edit Widgets draws them itself while open */
        g_ptr_array_add(areas, area);
        g_ptr_array_add(windows, win);
    }
}

/* ---------------- the layout file: add and remove (Settings > Widgets) ---------------- */
static JsonNode *layout(void) {
    JsonNode *s = load_json(".config/macwidgets/settings.json");
    if (!s || !JSON_NODE_HOLDS_OBJECT(s)) { if (s) json_node_unref(s); s = json_node_new(JSON_NODE_OBJECT); json_node_take_object(s, json_object_new()); }
    if (!json_object_has_member(json_node_get_object(s), "widgets"))
        json_object_set_array_member(json_node_get_object(s), "widgets", json_array_new());
    return s;
}
static void save_layout(JsonNode *s) {
    char *p = g_build_filename(g_get_home_dir(), ".config/macwidgets", NULL), *f = g_build_filename(p, "settings.json", NULL);
    char *out = json_to_string(s, TRUE);
    g_mkdir_with_parents(p, 0755);
    g_file_set_contents(f, out, -1, NULL);
    g_free(out); g_free(f); g_free(p);
}

/* the smallest screen: widgets are drawn at the same place on every one */
static void screen_size(double *sw, double *sh) {
    GdkDisplay *dpy = gdk_display_get_default();
    int i;
    *sw = 1e9; *sh = 1e9;
    for (i = 0; i < gdk_display_get_n_monitors(dpy); i++) {
        GdkRectangle r;
        gdk_monitor_get_geometry(gdk_display_get_monitor(dpy, i), &r);
        *sw = MIN(*sw, r.width); *sh = MIN(*sh, r.height);
    }
    if (*sw > 1e8) { *sw = 1920; *sh = 1080; }
}

/* the first free place on MacShell's grid, top row first, left to right; FALSE when the desktop is full */
static gboolean free_slot(JsonArray *a, double scale, const char *type, const char *size, double *x, double *y) {
    double sw, sh, w, h, cell = round(179 * scale), gx = round(28 * scale), gy = round(23 * scale);
    double availw, left, top = 56;
    int cols, rows, r, c;
    guint i;
    screen_size(&sw, &sh);
    availw = sw - 42;
    cols = MAX(1, (int)floor((availw + gx) / (cell + gx)));
    rows = MAX(1, (int)floor((sh - top - 110 + gy) / (cell + gy)));      /* 110: keep clear of the Dock */
    left = 21 + floor(MAX(0, availw - (cols * cell + (cols - 1) * gx)) / 2);
    if (json_array_get_length(a)) {                           /* line up with the widgets already there */
        double minx = 1e9, miny = 1e9;
        for (i = 0; i < json_array_get_length(a); i++) {
            minx = MIN(minx, json_object_get_double_member_with_default(json_array_get_object_element(a, i), "x", 0));
            miny = MIN(miny, json_object_get_double_member_with_default(json_array_get_object_element(a, i), "y", 0));
        }
        left = minx - floor(MAX(0, minx - 21) / (cell + gx)) * (cell + gx);
        top = miny - floor(MAX(0, miny - 30) / (cell + gy)) * (cell + gy);
        cols = MAX(1, (int)floor((sw - 21 - left + gx) / (cell + gx)));
        rows = MAX(1, (int)floor((sh - top - 110 + gy) / (cell + gy)));
    }
    dims(type, size, scale, &w, &h);
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            double px = left + c * (cell + gx), py = top + r * (cell + gy);
            int clash = px + w > sw - 21 || py + h > sh - 100;
            for (i = 0; !clash && i < json_array_get_length(a); i++) {
                JsonObject *e = json_array_get_object_element(a, i);
                double ex = json_object_get_double_member_with_default(e, "x", 0), ey = json_object_get_double_member_with_default(e, "y", 0), ew, eh;
                dims(json_object_get_string_member_with_default(e, "type", ""), json_object_get_string_member_with_default(e, "size", "small"), scale, &ew, &eh);
                clash = px < ex + ew + 4 && px + w + 4 > ex && py < ey + eh + 4 && py + h + 4 > ey;
            }
            if (!clash) { *x = px; *y = py; return TRUE; }
        }
    return FALSE;
}

/* a new entry in the layout file, at (x, y); returns its id */
static char *add_entry(JsonNode *s, const char *type, const char *size, const char *src, double x, double y) {
    JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
    JsonObject *w = json_object_new();
    char id[32];
    g_snprintf(id, sizeof id, "w%" G_GINT64_MODIFIER "x", g_get_real_time());
    json_object_set_string_member(w, "id", id);              /* the fields MacShell writes too, so it keeps them */
    json_object_set_string_member(w, "type", type);
    json_object_set_string_member(w, "style", !strcmp(type, "image") ? "normal" : "liquid");
    json_object_set_string_member(w, "size", size);
    json_object_set_string_member(w, "mode", "auto");
    json_object_set_string_member(w, "src", src ? src : "");
    json_object_set_double_member(w, "x", x);
    json_object_set_double_member(w, "y", y);
    json_array_add_object_element(a, w);
    save_layout(s);
    cfg_set_bool("widgets.enabled", 1);
    return g_strdup(id);
}

gboolean widgets_add(const char *type, const char *size, const char *src) {
    JsonNode *s = layout();
    JsonObject *o = json_node_get_object(s);
    JsonArray *a = json_object_get_array_member(o, "widgets");
    double scale = json_object_get_double_member_with_default(o, "widgetScale", 1.0), x, y;
    if (!free_slot(a, scale, type, size, &x, &y)) { json_node_unref(s); return FALSE; }
    g_free(add_entry(s, type, size, src, x, y));
    json_node_unref(s);
    widgets_reload();
    return TRUE;
}

void widgets_remove(guint index) {
    JsonNode *s = layout();
    JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
    if (index < json_array_get_length(a)) { json_array_remove_element(a, index); save_layout(s); }
    json_node_unref(s);
    widgets_reload();
}

void widgets_set_scale(double v) {
    JsonNode *s = layout();
    json_object_set_double_member(json_node_get_object(s), "widgetScale", v);
    save_layout(s);
    json_node_unref(s);
    widgets_reload();
}

void widgets_reload(void) {
    guint i;
    int n;
    if (!areas) return;
    grabbed = NULL;
    for (i = 0; i < windows->len; i++) gtk_widget_destroy(windows->pdata[i]);
    g_ptr_array_set_size(windows, 0);
    g_ptr_array_set_size(areas, 0);
    for (n = 0; n < nwid; n++) { g_clear_pointer(&wid[n].type, g_free); g_clear_pointer(&wid[n].src, g_free); g_clear_object(&wid[n].pix); }
    create();
    media_lyrics_changed();
    if (ed_area) gtk_widget_queue_draw(ed_area);
}


/* ---------------- Edit Widgets ---------------- */

/* MacShell's grid, lined up with the widgets already there (but `skip`, the one being moved) */
static void grid(JsonArray *a, double scale, int skip, double *left, double *top, double *px, double *py, int *cols, int *rows) {
    double sw, sh, cell = round(179 * scale), gx = round(28 * scale), gy = round(23 * scale), minx = 1e9, miny = 1e9;
    guint i;
    screen_size(&sw, &sh);
    *px = cell + gx; *py = cell + gy;
    *cols = MAX(1, (int)floor((sw - 42 + gx) / *px));
    *left = 21 + floor(MAX(0, sw - 42 - (*cols * cell + (*cols - 1) * gx)) / 2);
    *top = 56;
    for (i = 0; i < json_array_get_length(a); i++) {
        if ((int)i == skip) continue;
        minx = MIN(minx, json_object_get_double_member_with_default(json_array_get_object_element(a, i), "x", 0));
        miny = MIN(miny, json_object_get_double_member_with_default(json_array_get_object_element(a, i), "y", 0));
    }
    if (minx < 1e8) {
        *left = minx - floor(MAX(0, minx - 21) / *px) * *px;
        *top = miny - floor(MAX(0, miny - 30) / *py) * *py;
        *cols = MAX(1, (int)floor((sw - 21 - *left + gx) / *px));
    }
    *rows = MAX(1, (int)floor((sh - *top - 110 + gy) / *py));
}

static int clashes(JsonArray *a, double scale, int skip, double w, double h, double px, double py) {
    double sw, sh;
    guint i;
    screen_size(&sw, &sh);
    if (px < 0 || py < 30 || px + w > sw - 21 || py + h > sh - 100) return 1;
    for (i = 0; i < json_array_get_length(a); i++) {
        JsonObject *e = json_array_get_object_element(a, i);
        double ex, ey, ew, eh;
        if ((int)i == skip) continue;
        ex = json_object_get_double_member_with_default(e, "x", 0); ey = json_object_get_double_member_with_default(e, "y", 0);
        dims(json_object_get_string_member_with_default(e, "type", ""), json_object_get_string_member_with_default(e, "size", "small"), scale, &ew, &eh);
        if (px < ex + ew + 4 && px + w + 4 > ex && py < ey + eh + 4 && py + h + 4 > ey) return 1;
    }
    return 0;
}

/* the free grid place nearest to (wx, wy); FALSE when there is none */
static gboolean snap_near(JsonArray *a, double scale, int skip, const char *type, const char *size, double wx, double wy, double *x, double *y) {
    double left, top, px, py, w, h, best = 1e18;
    int cols, rows, r, c;
    grid(a, scale, skip, &left, &top, &px, &py, &cols, &rows);
    dims(type, size, scale, &w, &h);
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            double cx = left + c * px, cy = top + r * py, d = (cx - wx) * (cx - wx) + (cy - wy) * (cy - wy);
            if (d < best && !clashes(a, scale, skip, w, h, cx, cy)) { best = d; *x = cx; *y = cy; }
        }
    return best < 1e18;
}

static void set_entry(int idx, const char *key, const char *str, double x, double y) {
    JsonNode *s = layout();
    JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
    if (idx >= 0 && (guint)idx < json_array_get_length(a)) {
        JsonObject *o = json_array_get_object_element(a, idx);
        if (key) json_object_set_string_member(o, key, str);
        if (x >= 0) { json_object_set_double_member(o, "x", x); json_object_set_double_member(o, "y", y); }
        save_layout(s);
    }
    json_node_unref(s);
    widgets_reload();
}

static void picture_chosen(GObject *o, GAsyncResult *res, gpointer id) {
    char *out = NULL;
    if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(o), res, &out, NULL, NULL) && out && *g_strstrip(out)) {
        JsonNode *s = layout();
        JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
        guint i;
        for (i = 0; i < json_array_get_length(a); i++) {
            JsonObject *e = json_array_get_object_element(a, i);
            if (!g_strcmp0(json_object_get_string_member_with_default(e, "id", ""), id)) json_object_set_string_member(e, "src", out);
        }
        save_layout(s);
        json_node_unref(s);
        widgets_reload();
    }
    g_free(out); g_free(id);
    g_object_unref(o);
}

static void choose_picture(const char *id) {
    const char *argv[] = { "zenity", "--file-selection", "--title=Choose a picture", "--file-filter=Pictures | *.png *.jpg *.jpeg *.webp *.gif", NULL };
    GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (p) g_subprocess_communicate_utf8_async(p, NULL, NULL, picture_chosen, g_strdup(id));
}

static const char *size_word(char c) { return c == 'S' ? "small" : c == 'M' ? "medium" : "large"; }

/* a widget's new size: where it is when it fits there, else the nearest place it does */
static void resize(int idx, const char *size) {
    JsonNode *s = layout();
    JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
    double scale = json_object_get_double_member_with_default(json_node_get_object(s), "widgetScale", 1.0), w, h, x, y;
    JsonObject *o;
    if (idx < 0 || (guint)idx >= json_array_get_length(a)) { json_node_unref(s); return; }
    o = json_array_get_object_element(a, idx);
    x = json_object_get_double_member_with_default(o, "x", 0); y = json_object_get_double_member_with_default(o, "y", 0);
    dims(json_object_get_string_member_with_default(o, "type", ""), size, scale, &w, &h);
    if (clashes(a, scale, idx, w, h, x, y) && !snap_near(a, scale, idx, json_object_get_string_member_with_default(o, "type", ""), size, x, y, &x, &y)) {
        notify_post("Widgets", "dialog-information", "No room for a bigger widget", "Move or remove another widget first", 0);
        json_node_unref(s);
        return;
    }
    json_node_unref(s);
    set_entry(idx, "size", size, x, y);
}

static void edit_open(void);

enum { WM_SMALL = 1, WM_MEDIUM, WM_LARGE, WM_PICTURE, WM_EDIT, WM_REMOVE };
static void menu_done(int id, gpointer data) {
    int idx = GPOINTER_TO_INT(data) - 1;
    if (id >= WM_SMALL && id <= WM_LARGE) resize(idx, size_word("SML"[id - WM_SMALL]));
    else if (id == WM_REMOVE) widgets_remove(idx);
    else if (id == WM_EDIT) edit_open();
    else if (id == WM_PICTURE) {
        JsonNode *s = layout();
        JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
        if ((guint)idx < json_array_get_length(a)) choose_picture(json_object_get_string_member_with_default(json_array_get_object_element(a, idx), "id", ""));
        json_node_unref(s);
    }
}

static const WidgetKind *kind_of(const char *type) {
    int i;
    for (i = 0; widget_kinds[i].type; i++) if (!strcmp(widget_kinds[i].type, type)) return &widget_kinds[i];
    return NULL;
}

/* right-click on a widget: its sizes, a picture, Edit Widgets, Remove */
static void widget_menu(int i) {
    const WidgetKind *k = kind_of(wid[i].type);
    MenuItem m[10];
    int n = 0, s;
    static const char *names[] = { "Small", "Medium", "Large" };
    for (s = 0; k && s < 3 && strlen(k->sizes) > 1; s++)
        if (strchr(k->sizes, "SML"[s])) m[n++] = (MenuItem){ names[s], WM_SMALL + s, !strcmp(wid[i].size, size_word("SML"[s])) ? MENU_CHECK : 0, NULL };
    if (n) m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
    if (!strcmp(wid[i].type, "image")) m[n++] = (MenuItem){ "Choose Picture\xe2\x80\xa6", WM_PICTURE, 0, NULL };
    if (!ed_win) m[n++] = (MenuItem){ "Edit Widgets\xe2\x80\xa6", WM_EDIT, 0, NULL };
    m[n++] = (MenuItem){ "Remove Widget", WM_REMOVE, 0, NULL };
    menu_popup_at_pointer(m, n, menu_done, GINT_TO_POINTER(wid[i].idx + 1), NULL);
}

/* ── the editor: a layer over the screen that draws the widgets itself, and the gallery ── */
#define GAL_H 200.0
static int ed_drag = -1, ed_moved, ed_hot = -1, ed_hot_minus = -1, ed_hot_chip = -1, ed_done_hot;
static const WidgetKind *ed_new;
static char ed_new_size[8];
static double ed_px, ed_py, ed_offx, ed_offy, ed_sx, ed_sy;

static int nkinds(void) { int i = 0; while (widget_kinds[i].type) i++; return i; }

static void gallery_rect(double W, double H, double *gx, double *gy, double *gw, double *cw) {
    int n = nkinds();
    *cw = MIN(156, (W - 120) / n);
    *gw = n * *cw + 24;
    *gx = (W - *gw) / 2;
    *gy = H - GAL_H - 28;
}

/* chip (kind * 3 + size) under the pointer, or the card's kind * 3 + 3 when on the card itself; -1 otherwise */
static int gallery_hit(double W, double H, double x, double y) {
    double gx, gy, gw, cw;
    int k, s, n = nkinds();
    gallery_rect(W, H, &gx, &gy, &gw, &cw);
    if (x < gx || x > gx + gw || y < gy || y > gy + GAL_H) return -1;
    k = (int)((x - gx - 12) / cw);
    if (k < 0 || k >= n) return -2;
    {
        const WidgetKind *kd = &widget_kinds[k];
        int ns = strlen(kd->sizes);
        double cx = gx + 12 + k * cw + cw / 2, chip_y = gy + 168;
        for (s = 0; s < ns; s++) {
            double bx = cx - ns * 15 + s * 30;
            if (x >= bx && x <= bx + 28 && y >= chip_y - 2 && y <= chip_y + 20) return k * 4 + s;
        }
    }
    return k * 4 + 3;
}

/* Done sits above the gallery's right end, clear of the widgets' places */
static void done_rect(double W, double H, double *x, double *y, double *w, double *h) {
    double gx, gy, gw, cw;
    gallery_rect(W, H, &gx, &gy, &gw, &cw);
    *w = 84; *h = 30; *x = gx + gw - *w; *y = gy - *h - 12;
}

/* a widget of this kind and size drawn into a box, for the gallery */
static void preview(cairo_t *cr, const char *type, const char *size, double bx, double by, double bwid, double bht) {
    Wid t = { 0 };
    double w, h, k;
    dims(type, size, 1.0, &w, &h);
    k = MIN(bwid / w, bht / h);
    t.type = (char *)type; t.src = (char *)""; t.w = w; t.h = h; t.unit = 186;
    g_strlcpy(t.size, size, sizeof t.size);
    cairo_save(cr);
    cairo_translate(cr, bx + (bwid - w * k) / 2, by + (bht - h * k) / 2);
    cairo_scale(cr, k, k);
    face(cr, &t);
    cairo_restore(cr);
}

static void outline(cairo_t *cr, double x, double y, double w, double h, double a) {
    static const double dash[] = { 6, 5 };
    rrect(cr, x, y, w, h, 24);
    cairo_set_source_rgba(cr, 1, 1, 1, a * 0.12);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, a);
    cairo_set_line_width(cr, 2);
    cairo_set_dash(cr, dash, 2, 0);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
}

/* where the dragged widget (or the new one) would land, if anywhere */
static gboolean landing(double *x, double *y, double *w, double *h) {
    JsonNode *s = layout();
    JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
    const char *type = ed_new ? ed_new->type : wid[ed_drag].type, *size = ed_new ? ed_new_size : wid[ed_drag].size;
    gboolean ok = snap_near(a, wscale, ed_new ? -1 : wid[ed_drag].idx, type, size, ed_px - ed_offx, ed_py - ed_offy, x, y);
    dims(type, size, wscale, w, h);
    json_node_unref(s);
    return ok;
}

static gboolean ed_draw(GtkWidget *gw, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(gw), H = gtk_widget_get_allocated_height(gw), gx, gy, gwid, cw, x, y, w, h, r, g, b;
    int i, k;
    (void)u;
    accent(&r, &g, &b);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
    cairo_paint(cr);
    done_rect(W, H, &x, &y, &w, &h);
    rrect(cr, x, y, w, h, h / 2);
    cairo_set_source_rgba(cr, r, g, b, ed_done_hot ? 1 : 0.85);
    cairo_fill(cr);
    text(cr, "Done", x + w / 2, y + 7, 13, 700, 1, 0, 1);
    if ((ed_drag >= 0 && ed_moved) || ed_new) {
        double lx, ly, lw, lh;
        if (landing(&lx, &ly, &lw, &lh)) outline(cr, lx, ly, lw, lh, 0.7);
    }
    for (i = 0; i < nwid; i++) {
        Wid t = wid[i];
        if (i == ed_drag && ed_moved) continue;
        face(cr, &t);
        {                                                      /* the remove button, top left */
            cairo_new_path(cr);
            cairo_arc(cr, t.x + 6, t.y + 6, 11, 0, 2 * G_PI);
            cairo_set_source_rgba(cr, i == ed_hot_minus ? 0.35 : 0.22, i == ed_hot_minus ? 0.35 : 0.22, i == ed_hot_minus ? 0.37 : 0.24, 0.96);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.3);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
            cairo_rectangle(cr, t.x + 1, t.y + 5, 10, 2);
            cairo_fill(cr);
        }
    }
    /* the gallery */
    gallery_rect(W, H, &gx, &gy, &gwid, &cw);
    glass(cr, gx, gy, gwid, GAL_H, 22, 0.7);
    for (k = 0; widget_kinds[k].type; k++) {
        const WidgetKind *kd = &widget_kinds[k];
        double cx = gx + 12 + k * cw, cy = gy + 12;
        int s, ns = strlen(kd->sizes);
        if (ed_hot_chip == k * 4 + 3) { rrect(cr, cx + 2, cy - 4, cw - 4, GAL_H - 16, 14); cairo_set_source_rgba(cr, 1, 1, 1, 0.08); cairo_fill(cr); }
        preview(cr, kd->type, size_word(kd->sizes[0]), cx + 10, cy + 4, cw - 20, 112);
        text(cr, kd->name, cx + cw / 2, cy + 128, 12, 600, 0.92, cw - 8, 1);
        for (s = 0; s < ns; s++) {
            double bx = cx + cw / 2 - ns * 15 + s * 30, by = gy + 168;
            char lab[2] = { kd->sizes[s], 0 };
            rrect(cr, bx, by, 28, 20, 6);
            cairo_set_source_rgba(cr, 1, 1, 1, ed_hot_chip == k * 4 + s ? 0.34 : 0.14);
            cairo_fill(cr);
            text(cr, lab, bx + 14, by + 2, 11, 700, 0.95, 0, 1);
        }
    }
    text(cr, "Drag widgets to move them \xc2\xb7 Right-click to change size \xc2\xb7 Click a size below to add one, or drag it out",
         gx + 4, gy - 32, 12, 600, 0.7, gwid - 110, 0);
    /* what is being dragged, under the pointer */
    if (ed_drag >= 0 && ed_moved) {
        Wid t = wid[ed_drag];
        t.x = ed_px - ed_offx; t.y = ed_py - ed_offy;
        cairo_push_group(cr);
        face(cr, &t);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, 0.85);
    } else if (ed_new) {
        double w2, h2;
        dims(ed_new->type, ed_new_size, wscale, &w2, &h2);
        cairo_push_group(cr);
        preview(cr, ed_new->type, ed_new_size, ed_px - ed_offx, ed_py - ed_offy, w2, h2);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, 0.85);
    }
    return FALSE;
}

static int widget_at(double x, double y) {
    int i;
    for (i = nwid - 1; i >= 0; i--) if (x >= wid[i].x && x <= wid[i].x + wid[i].w && y >= wid[i].y && y <= wid[i].y + wid[i].h) return i;
    return -1;
}
static int minus_at(double x, double y) {
    int i;
    for (i = nwid - 1; i >= 0; i--) if (hypot(x - wid[i].x - 6, y - wid[i].y - 6) <= 13) return i;
    return -1;
}

void widgets_edit_close(void) {
    guint i;
    if (!ed_win) return;
    gtk_widget_destroy(ed_win);
    ed_win = ed_area = NULL;
    ed_drag = -1; ed_new = NULL; ed_moved = 0;
    for (i = 0; windows && i < windows->len; i++) gtk_widget_show_all(windows->pdata[i]);
    trim_later();
}

static void add_new(const WidgetKind *k, const char *size, gboolean at_pointer) {
    JsonNode *s = layout();
    JsonArray *a = json_object_get_array_member(json_node_get_object(s), "widgets");
    double x, y;
    gboolean ok = at_pointer ? snap_near(a, wscale, -1, k->type, size, ed_px - ed_offx, ed_py - ed_offy, &x, &y)
                             : free_slot(a, wscale, k->type, size, &x, &y);
    if (ok) {
        char *id = add_entry(s, k->type, size, "", x, y);
        widgets_reload();
        if (!strcmp(k->type, "image")) choose_picture(id);
        g_free(id);
    } else notify_post("Widgets", "dialog-information", "No room on the desktop", "Remove a widget or make widgets smaller in Settings", 0);
    json_node_unref(s);
}

static gboolean ed_press(GtkWidget *gw, GdkEventButton *e, gpointer u) {
    double W = gtk_widget_get_allocated_width(gw), H = gtk_widget_get_allocated_height(gw), x, y, w, h;
    int i, g;
    (void)u;
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    ed_px = e->x; ed_py = e->y; ed_sx = e->x; ed_sy = e->y;
    if (e->button == 3) { if ((i = widget_at(e->x, e->y)) >= 0) widget_menu(i); return TRUE; }
    if (e->button != 1) return TRUE;
    done_rect(W, H, &x, &y, &w, &h);
    if (e->x >= x && e->x <= x + w && e->y >= y && e->y <= y + h) { widgets_edit_close(); return TRUE; }
    if ((i = minus_at(e->x, e->y)) >= 0) { widgets_remove(wid[i].idx); ed_hot = ed_hot_minus = -1; return TRUE; }
    g = gallery_hit(W, H, e->x, e->y);
    if (g >= 0) {
        const WidgetKind *k = &widget_kinds[g / 4];
        if (g % 4 < 3) { add_new(k, size_word(k->sizes[g % 4]), FALSE); return TRUE; }
        ed_new = k;                                           /* drag from the gallery */
        g_strlcpy(ed_new_size, size_word(k->sizes[0]), sizeof ed_new_size);
        dims(k->type, ed_new_size, wscale, &w, &h);
        ed_offx = w / 2; ed_offy = h / 2;
        return TRUE;
    }
    if (g == -2) return TRUE;
    if ((i = widget_at(e->x, e->y)) >= 0) { ed_drag = i; ed_moved = 0; ed_offx = e->x - wid[i].x; ed_offy = e->y - wid[i].y; return TRUE; }
    widgets_edit_close();                                     /* a click on the desktop ends editing, as on macOS */
    return TRUE;
}

static gboolean ed_motion(GtkWidget *gw, GdkEventMotion *e, gpointer u) {
    double W = gtk_widget_get_allocated_width(gw), H = gtk_widget_get_allocated_height(gw), x, y, w, h;
    int hot, minus, chip, done;
    (void)u;
    ed_px = e->x; ed_py = e->y;
    if (ed_drag >= 0 && !ed_moved && hypot(e->x - ed_sx, e->y - ed_sy) > 4) ed_moved = 1;
    hot = widget_at(e->x, e->y); minus = minus_at(e->x, e->y); chip = gallery_hit(W, H, e->x, e->y);
    done_rect(W, H, &x, &y, &w, &h);
    done = e->x >= x && e->x <= x + w && e->y >= y && e->y <= y + h;
    if (ed_drag >= 0 || ed_new || hot != ed_hot || minus != ed_hot_minus || chip != ed_hot_chip || done != ed_done_hot) {
        ed_hot = hot; ed_hot_minus = minus; ed_hot_chip = chip; ed_done_hot = done;
        gtk_widget_queue_draw(gw);
    }
    return TRUE;
}

static gboolean ed_release(GtkWidget *gw, GdkEventButton *e, gpointer u) {
    double W = gtk_widget_get_allocated_width(gw), H = gtk_widget_get_allocated_height(gw), x, y, w, h;
    (void)u;
    if (e->button != 1) return TRUE;
    ed_px = e->x; ed_py = e->y;
    if (ed_new) {
        const WidgetKind *k = ed_new;
        char size[8];
        g_strlcpy(size, ed_new_size, sizeof size);
        ed_new = NULL;
        if (gallery_hit(W, H, e->x, e->y) == -1) add_new(k, size, TRUE);   /* dropped back on the gallery: nothing */
        gtk_widget_queue_draw(gw);
    } else if (ed_drag >= 0) {
        int idx = wid[ed_drag].idx, moved = ed_moved;
        gboolean ok = moved && landing(&x, &y, &w, &h);
        ed_drag = -1; ed_moved = 0;
        if (ok) set_entry(idx, NULL, NULL, x, y);
        gtk_widget_queue_draw(gw);
    }
    return TRUE;
}

static gboolean ed_key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Escape || e->keyval == GDK_KEY_Return) widgets_edit_close();
    return TRUE;
}

static void edit_open(void) {
    guint i;
    int k;
    if (ed_win) return;
    ed_win = layer_window("glassd-wedit", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (k = 0; k < 4; k++) gtk_layer_set_anchor(GTK_WINDOW(ed_win), k, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(ed_win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(ed_win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    ed_area = gtk_drawing_area_new();
    gtk_widget_add_events(ed_area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    g_signal_connect(ed_area, "draw", G_CALLBACK(ed_draw), NULL);
    g_signal_connect(ed_area, "button-press-event", G_CALLBACK(ed_press), NULL);
    g_signal_connect(ed_area, "motion-notify-event", G_CALLBACK(ed_motion), NULL);
    g_signal_connect(ed_area, "button-release-event", G_CALLBACK(ed_release), NULL);
    g_signal_connect(ed_win, "key-press-event", G_CALLBACK(ed_key), NULL);
    gtk_container_add(GTK_CONTAINER(ed_win), ed_area);
    for (i = 0; windows && i < windows->len; i++) gtk_widget_hide(windows->pdata[i]);
    gtk_widget_show_all(ed_win);
}

/* `glassd widgets edit` */
void widgets_edit(void) { if (ed_win) widgets_edit_close(); else edit_open(); }

static void monitors_changed(GdkDisplay *dpy, GdkMonitor *m, gpointer u) {
    (void)dpy; (void)m; (void)u;
    widgets_reload();       /* a screen plugged in later gets its own widgets */
}

void widgets_init(void) {
    areas = g_ptr_array_new();
    windows = g_ptr_array_new();
    media_init(redraw_player);
    create();
    g_signal_connect(gdk_display_get_default(), "monitor-added", G_CALLBACK(monitors_changed), NULL);
    g_signal_connect(gdk_display_get_default(), "monitor-removed", G_CALLBACK(monitors_changed), NULL);
    minute(GINT_TO_POINTER(1));
}
