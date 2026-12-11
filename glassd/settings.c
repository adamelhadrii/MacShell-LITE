/* System Settings, measured from MacShell's: traffic lights, search, account card and coloured sidebar on the left;
 * a back/forward toolbar and rounded cards on the right. Switches, sliders and segmented controls are drawn here. */
#include "common.h"
#include <sys/statvfs.h>
#include <glib/gstdio.h>

#define SIDEBAR 232
#define RADIUS 12.0

typedef struct { const char *id, *name, *glyph, *c1, *c2; int sec; const char *keys; } Pane;
static const Pane panes[] = {
    { "wifi",          "Wi-Fi",            "\xef\x87\xab", "#3D9BFF", "#0A6CFF", 1, "wireless network internet ssid join" },
    { "bluetooth",     "Bluetooth",        "\xef\x8a\x94", "#3D9BFF", "#0A6CFF", 1, "devices pair headphones mouse keyboard" },
    { "network",       "Network",          "\xef\x82\xac", "#3D9BFF", "#0A6CFF", 1, "ethernet ip address connection" },
    { "general",       "General",          "\xef\x80\x93", "#8E8E93", "#636366", 2, "shell dock widgets restart shortcuts keys" },
    { "appearance",    "Appearance",       "\xef\x81\x82", "#3A3A3C", "#1C1C1E", 2, "accent color highlight" },
    { "glass",         "Liquid Glass",     "\xef\x81\x83", "#64D2FF", "#0A84FF", 2, "liquid glass refraction lens strength blur tint transparency transparent" },
    { "wallpaper",     "Wallpaper",        "\xef\x80\xbe", "#5AC8FA", "#007AFF", 2, "background picture mshellpaper" },
    { "displays",      "Displays",         "\xef\x86\x85", "#3D9BFF", "#0A6CFF", 2, "brightness night shift monitor resolution refresh scale" },
    { "battery",       "Battery",          "\xef\x83\xa7", "#4CD964", "#28A745", 2, "power charge health percentage" },
    { "dock",          "Desktop & Dock",   "\xef\x84\x88", "#2C2C2E", "#1C1C1E", 3, "size icon magnification spacing margin hide" },
    { "menubar",       "Menu Bar",         "\xef\x83\x89", "#3D9BFF", "#0A6CFF", 3, "clock date seconds 24 hour battery" },
    { "widgets",       "Widgets",          "\xef\x80\x89", "#FF9F0A", "#FF7A00", 3, "desktop clock calendar player lyrics picture weather batteries notes add gallery" },
    { "notifications", "Notifications",    "\xef\x83\xb3", "#FF5E57", "#E8342A", 4, "banners alerts do not disturb" },
    { "sound",         "Sound",            "\xef\x80\xa8", "#FF5E7E", "#E8344F", 4, "volume output input microphone speakers headphones mute" },
    { "screentime",    "Screen Time",      "\xef\x89\x94", "#7D7AFF", "#5856D6", 4, "usage apps hours today week daily average" },
    { "focus",         "Focus",            "\xef\x86\x86", "#7D7AFF", "#5856D6", 4, "do not disturb keep awake sleep" },
    { "screenshots",   "Screenshots",      "\xef\x80\xb0", "#8E8E93", "#636366", 5, "screen capture record video timer clipboard thumbnail" },
    { "lockscreen",    "Lock Screen",      "\xef\x80\xa3", "#3A3A3C", "#1C1C1E", 5, "lock password" },
    { "users",         "Users & Groups",   "\xef\x80\x87", "#3D9BFF", "#0A6CFF", 5, "account user name picture avatar" },
    { "keyboard",      "Keyboard",         "\xef\x84\x9c", "#A7A7AD", "#7C7C82", 6, "repeat rate delay typing" },
    { "mouse",         "Mouse",            "\xef\x89\x85", "#A7A7AD", "#7C7C82", 6, "tracking speed pointer" },
    { "trackpad",      "Trackpad",         "\xef\x82\xa6", "#A7A7AD", "#7C7C82", 6, "tap click natural scroll touchpad" },
    { "about",         "About",            "\xef\x81\x9a", "#A7A7AD", "#7C7C82", 7, "version system memory kernel macshell" },
};
#define NP ((int)G_N_ELEMENTS(panes))

static GtkWidget *win, *side, *page_scroll, *header, *account;
static int cur = -1, back_st[64], fwd_st[64], nback, nfwd;
static const char *query = "";
static guint thumb_source, refresh_timer, slide_timer;
static const char *slide_key;

static void show_pane(int i);
static void refresh_in(guint ms);
static GtkWidget *glass_prev;

/* ---------------- style ---------------- */
static void style(void) {
    static GtkCssProvider *p;
    const char *a = cfg_str("accent", "#0a84ff");
    GdkRGBA c;
    char *css;
    if (!gdk_rgba_parse(&c, a)) a = "#0a84ff";
    if (!p) {
        p = gtk_css_provider_new();
        gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(p), 801);
    }
    css = g_strdup_printf(
        ".mac, .mac * { font-family: 'Open Runde', sans-serif; text-shadow: none; -gtk-icon-shadow: none; box-shadow: none; outline-width: 0; }\n"
        ".mac label { color: #F5F5F7; font-size: 13px; }\n"
        ".mac .sub { color: rgba(255,255,255,0.56); font-size: 12px; }\n"
        ".mac .value { color: rgba(255,255,255,0.56); }\n"
        ".mac .head { color: rgba(255,255,255,0.56); font-size: 12px; font-weight: 600; }\n"
        ".mac .big { font-size: 22px; font-weight: 700; }\n"
        ".mac scrolledwindow, .mac viewport, .mac list, .mac box { background: transparent; border: none; }\n"
        ".mac .card { background-color: #2B2B2D; border: 1px solid rgba(255,255,255,0.06); border-radius: 22px; }\n"
        ".mac .line { margin-left: 14px; padding: 11px 14px 11px 0; min-height: 22px; }\n"
        ".mac .line.ruled { border-top: 1px solid rgba(255,255,255,0.09); }\n"
        "popover.applist { background: #2c2c2e; border: 1px solid rgba(255,255,255,0.12); border-radius: 12px; }\n"
        "popover.applist list, popover.applist row { background: transparent; color: #f2f2f7; }\n"
        "popover.applist row:hover { background: rgba(255,255,255,0.08); border-radius: 8px; }\n"
        "popover.applist row:selected { background: rgba(10,132,255,0.85); }\n"
        ".mac button.push { background: rgba(255,255,255,0.13); border: 1px solid rgba(255,255,255,0.08); border-radius: 10px; padding: 2px 12px; min-height: 20px; }\n"
        ".mac button.push:active { background: rgba(255,255,255,0.24); }\n"
        ".mac button.push label { font-size: 13px; }\n"
        ".mac button.push.picked { background: %s; border-color: transparent; }\n"
        ".mac button.push.seg { padding: 2px 9px; }\n"
        ".mac entry { background: rgba(255,255,255,0.09); color: #F5F5F7; caret-color: #F5F5F7; border: 2px solid transparent; border-radius: 8px; min-height: 24px; font-size: 13px; }\n"
        ".mac entry:focus { border-color: alpha(%s, 0.55); }\n"
        ".mac entry image { color: rgba(255,255,255,0.35); }\n"
        ".mac .nav row { min-height: 34px; padding: 0 8px; border-radius: 8px; background: transparent; }\n"
        ".mac .nav row:hover { background: rgba(255,255,255,0.06); }\n"
        ".mac .nav row:selected { background: %s; }\n"
        ".mac .nav row label { font-size: 14px; }\n"
        ".mac scrollbar { background: transparent; border: none; }\n"
        ".mac scrollbar slider { background: rgba(255,255,255,0.28); border-radius: 3px; border: none; min-width: 4px; }\n",
        a, a, a);
    gtk_css_provider_load_from_data(p, css, -1, NULL);
    g_free(css);
}

static void cls(GtkWidget *w, const char *c) { gtk_style_context_add_class(gtk_widget_get_style_context(w), c); }

/* ---------------- drawing helpers ---------------- */
static void colour(cairo_t *cr, const char *hex, double alpha) {
    GdkRGBA c;
    gdk_rgba_parse(&c, hex);
    cairo_set_source_rgba(cr, c.red, c.green, c.blue, alpha);
}

static void ink(cairo_t *cr, const char *s, const char *font, double size, int weight, double cx, double cy, double alpha, int centred) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string(font);
    int w, h;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_font_description_set_weight(f, weight);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, s, -1);
    pango_layout_get_pixel_size(l, &w, &h);
    cairo_set_source_rgba(cr, 1, 1, 1, alpha);
    cairo_move_to(cr, centred ? cx - w / 2.0 : cx, cy - h / 2.0);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
}

static GtkWidget *canvas(int w, int h, GCallback draw, gpointer data) {
    GtkWidget *a = gtk_drawing_area_new();
    gtk_widget_set_size_request(a, w, h);
    g_signal_connect(a, "draw", draw, data);
    return a;
}

/* ---------------- toggle switch: 46 x 21, a wide capsule knob that stretches while it slides ---------------- */
typedef void (*BoolFn)(int on, gpointer data);
typedef struct { int on; double pos; guint tick; BoolFn fn; gpointer data; } Toggle;

static gboolean toggle_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    Toggle *t = u;
    double inset = 2, kh = 17, kw = 28, travel = 46 - 2 * inset - kw, stretch = sin(t->pos * G_PI) * 4;
    double y = (gtk_widget_get_allocated_height(w) - 21) / 2.0, x = inset + travel * t->pos - stretch * t->pos;
    rrect(cr, 0, y, 46, 21, 10.5);
    cairo_set_source_rgba(cr, 1 + (48 / 255.0 - 1) * t->pos, 1 + (209 / 255.0 - 1) * t->pos, 1 + (88 / 255.0 - 1) * t->pos, 0.22 + 0.78 * t->pos);
    cairo_fill(cr);
    rrect(cr, x, y + inset, kw + stretch, kh, kh / 2);
    cairo_set_source_rgb(cr, 0.93, 0.93, 0.92);
    cairo_fill(cr);
    return FALSE;
}

static gboolean toggle_tick(GtkWidget *w, GdkFrameClock *c, gpointer u) {
    Toggle *t = u;
    (void)c;
    t->pos += (t->on - t->pos) * 0.25;
    gtk_widget_queue_draw(w);
    if (fabs(t->on - t->pos) > 0.01) return G_SOURCE_CONTINUE;
    t->pos = t->on;
    t->tick = 0;
    return G_SOURCE_REMOVE;
}

static gboolean toggle_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    Toggle *t = u;
    if (e->button != 1 || e->type != GDK_BUTTON_PRESS) return TRUE;
    t->on = !t->on;
    if (!t->tick) t->tick = gtk_widget_add_tick_callback(w, toggle_tick, t, NULL);
    t->fn(t->on, t->data);
    return TRUE;
}

static GtkWidget *toggle(int on, BoolFn fn, gpointer data) {
    Toggle *t = g_new0(Toggle, 1);
    GtkWidget *a = canvas(46, 21, G_CALLBACK(toggle_draw), t);
    t->on = on != 0;
    t->pos = t->on;
    t->fn = fn;
    t->data = data;
    g_object_set_data(G_OBJECT(a), "toggle", t);
    g_object_set_data_full(G_OBJECT(a), "state", t, g_free);
    gtk_widget_add_events(a, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(a, "button-press-event", G_CALLBACK(toggle_press), t);
    return a;
}

/* ---------------- slider: thin track, capsule knob, "Reset" while it differs from its default ---------------- */
typedef void (*NumFn)(double v, gpointer data);
typedef struct { double lo, hi, step, v, def; int has_def, drag; NumFn fn; gpointer data; } Slider;
#define SW_W 200
#define TRACK_X 13.0
#define TRACK_W (SW_W - 26.0)

static gboolean slider_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    Slider *s = u;
    double cy = 11, pos = CLAMP((s->v - s->lo) / (s->hi - s->lo), 0, 1), kx = TRACK_X + pos * TRACK_W;
    GdkRGBA a;
    (void)w;
    accent(&a.red, &a.green, &a.blue);
    rrect(cr, TRACK_X, cy - 2, TRACK_W, 4, 2);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.20);
    cairo_fill(cr);
    rrect(cr, TRACK_X, cy - 2, MAX(pos * TRACK_W, 4), 4, 2);
    cairo_set_source_rgb(cr, a.red, a.green, a.blue);
    cairo_fill(cr);
    rrect(cr, kx - (s->drag ? 14 : 12), cy - (s->drag ? 9 : 8), s->drag ? 28 : 24, s->drag ? 18 : 16, 9);
    cairo_set_source_rgba(cr, 1, 1, 1, s->drag ? 0.88 : 1);
    cairo_fill(cr);
    if (s->has_def && fabs(s->v - s->def) > s->step / 2) {
        PangoLayout *l = gtk_widget_create_pango_layout(w, "Reset to default");
        PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
        int tw, th;
        pango_font_description_set_absolute_size(f, 11 * PANGO_SCALE);
        pango_layout_set_font_description(l, f);
        pango_layout_get_pixel_size(l, &tw, &th);
        cairo_set_source_rgb(cr, a.red, a.green, a.blue);
        cairo_move_to(cr, (SW_W - tw) / 2.0, 23);
        pango_cairo_show_layout(cr, l);
        pango_font_description_free(f);
        g_object_unref(l);
    }
    return FALSE;
}

static void slider_set(GtkWidget *w, Slider *s, double v) {
    v = s->lo + round((CLAMP(v, s->lo, s->hi) - s->lo) / s->step) * s->step;
    gtk_widget_queue_draw(w);
    if (fabs(v - s->v) < s->step / 100) return;
    s->v = v;
    s->fn(v, s->data);
}

static double slider_at(Slider *s, double x) { return s->lo + (x - TRACK_X) / TRACK_W * (s->hi - s->lo); }

static gboolean slider_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    Slider *s = u;
    if (e->button != 1) return TRUE;
    if (s->has_def && e->y > 22) { slider_set(w, s, s->def); return TRUE; }
    s->drag = 1;
    slider_set(w, s, slider_at(s, e->x));
    return TRUE;
}
static gboolean slider_motion(GtkWidget *w, GdkEventMotion *e, gpointer u) { Slider *s = u; if (s->drag) slider_set(w, s, slider_at(s, e->x)); return TRUE; }
static gboolean slider_release(GtkWidget *w, GdkEventButton *e, gpointer u) { Slider *s = u; (void)e; s->drag = 0; gtk_widget_queue_draw(w); return TRUE; }

static GtkWidget *slider(double lo, double hi, double step, double v, const double *def, NumFn fn, gpointer data) {
    Slider *s = g_new0(Slider, 1);
    GtkWidget *a = canvas(SW_W, def ? 38 : 22, G_CALLBACK(slider_draw), s);
    s->lo = lo; s->hi = hi; s->step = step; s->v = v; s->fn = fn; s->data = data;
    if (def) { s->has_def = 1; s->def = *def; }
    g_object_set_data_full(G_OBJECT(a), "state", s, g_free);
    gtk_widget_add_events(a, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK);
    g_signal_connect(a, "button-press-event", G_CALLBACK(slider_press), s);
    g_signal_connect(a, "motion-notify-event", G_CALLBACK(slider_motion), s);
    g_signal_connect(a, "button-release-event", G_CALLBACK(slider_release), s);
    return a;
}

/* ---------------- layout: cards and rows ---------------- */
static GtkWidget *lab(const char *s, const char *c) {
    GtkWidget *l = gtk_label_new(s);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 34);
    if (c) cls(l, c);
    return l;
}

static GtkWidget *card(GtkWidget *page, const char *title) {
    GtkWidget *c = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    cls(c, "card");
    if (title) {
        GtkWidget *h = lab(title, "head");
        gtk_widget_set_margin_start(h, 4);
        gtk_widget_set_margin_top(h, 6);
        gtk_box_pack_start(GTK_BOX(page), h, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(page), c, FALSE, FALSE, 0);
    return c;
}

/* one row: optional leading widget, title and subtitle, control on the right */
static void line(GtkWidget *c, GtkWidget *lead, const char *name, const char *sub, GtkWidget *control) {
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    GList *kids = gtk_container_get_children(GTK_CONTAINER(c));
    cls(h, "line");
    if (kids) cls(h, "ruled");
    g_list_free(kids);
    if (lead) { gtk_widget_set_valign(lead, GTK_ALIGN_CENTER); gtk_box_pack_start(GTK_BOX(h), lead, FALSE, FALSE, 0); }
    gtk_widget_set_valign(v, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(v), lab(name, NULL), FALSE, FALSE, 0);
    if (sub && *sub) gtk_box_pack_start(GTK_BOX(v), lab(sub, "sub"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(h), v, TRUE, TRUE, 0);
    if (control) {
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_box_pack_end(GTK_BOX(h), control, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(c), h, FALSE, FALSE, 0);
}
static void row(GtkWidget *c, const char *name, GtkWidget *control) { line(c, NULL, name, NULL, control); }
static void info(GtkWidget *c, const char *name, const char *value) {
    GtkWidget *v = lab(value, "value");
    gtk_label_set_xalign(GTK_LABEL(v), 1);
    gtk_label_set_selectable(GTK_LABEL(v), FALSE);
    row(c, name, v);
}

static void note(GtkWidget *page, const char *s) {
    GtkWidget *l = lab(s, "sub");
    gtk_label_set_max_width_chars(GTK_LABEL(l), 60);
    gtk_widget_set_margin_start(l, 4);
    gtk_box_pack_start(GTK_BOX(page), l, FALSE, FALSE, 0);
}

/* the gradient tile of the sidebar, any size */
typedef struct { const char *glyph, *c1, *c2; int size; } Tile;
static gboolean tile_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    Tile *t = u;
    double s = t->size, y = (gtk_widget_get_allocated_height(w) - s) / 2;
    cairo_pattern_t *g = cairo_pattern_create_linear(0, y, 0, y + s);
    GdkRGBA a, b;
    gdk_rgba_parse(&a, t->c1);
    gdk_rgba_parse(&b, t->c2);
    cairo_pattern_add_color_stop_rgb(g, 0, a.red, a.green, a.blue);
    cairo_pattern_add_color_stop_rgb(g, 1, b.red, b.green, b.blue);
    rrect(cr, 0, y, s, s, s / 4);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    ink(cr, t->glyph, "Symbols Nerd Font", s * 0.54, 400, s / 2, y + s / 2, 1, 1);
    return FALSE;
}
static GtkWidget *tile(const char *glyph, const char *c1, const char *c2, int size) {
    Tile *t = g_new0(Tile, 1);
    GtkWidget *a;
    t->glyph = glyph; t->c1 = c1; t->c2 = c2; t->size = size;
    a = canvas(size, size, G_CALLBACK(tile_draw), t);
    g_object_set_data_full(G_OBJECT(a), "state", t, g_free);
    return a;
}

/* Liquid Glass preview: a colourful backdrop with a glass capsule and a small panel drawn by the shell's own glass() */
static gboolean glass_prev_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w);
    static const char *const dots[] = { "#ff375f", "#ff9f0a", "#32d74b", "#0a84ff", "#bf5af2" };
    cairo_pattern_t *g;
    GdkRGBA c;
    guint i;
    (void)u;
    rrect(cr, 0, 0, W, H, 10);
    cairo_clip(cr);
    g = cairo_pattern_create_linear(0, 0, W, H);
    cairo_pattern_add_color_stop_rgb(g, 0.0, 0.16, 0.36, 0.78);
    cairo_pattern_add_color_stop_rgb(g, 0.5, 0.55, 0.30, 0.70);
    cairo_pattern_add_color_stop_rgb(g, 1.0, 0.95, 0.55, 0.35);
    cairo_set_source(cr, g);
    cairo_paint(cr);
    cairo_pattern_destroy(g);
    for (i = 0; i < 7; i++) {                          /* stripes, so the glass has something to sit on */
        cairo_rectangle(cr, W * 0.08 + i * W * 0.13, 0, W * 0.045, H);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.13);
        cairo_fill(cr);
    }
    glass(cr, W * 0.06, H * 0.20, W * 0.30, H * 0.60, 18, 0.27);
    text(cr, "12:41", W * 0.21, H * 0.33, 26, 600, 1, 0, 1);
    glass(cr, W * 0.42, H * 0.30, W * 0.52, H * 0.40, H * 0.20, 0.20);
    for (i = 0; i < G_N_ELEMENTS(dots); i++) {
        double d = H * 0.24, cx = W * 0.42 + W * 0.52 * (i + 0.5) / G_N_ELEMENTS(dots);
        gdk_rgba_parse(&c, dots[i]);
        rrect(cr, cx - d / 2, H * 0.5 - d / 2, d, d, d * 0.24);
        cairo_set_source_rgb(cr, c.red, c.green, c.blue);
        cairo_fill(cr);
    }
    return FALSE;
}

/* ---------------- what the controls do ---------------- */
static void applied(const char *key) {
    if (g_str_has_prefix(key, "dock.")) dock_reload();
    else if (g_str_has_prefix(key, "widgets.")) widgets_reload();
    else if (!strcmp(key, "desktop.icons")) desk_reload();
    else if (g_str_has_prefix(key, "bar.")) apply_bar();
    else if (!strcmp(key, "glass.liquid") || !strcmp(key, "glass.strength")) { apply_hypr(); dock_reload(); widgets_reload(); if (!strcmp(key, "glass.liquid")) refresh_in(30); }
    else if (g_str_has_prefix(key, "input.") || !strcmp(key, "glass.blur")) apply_hypr();
    else if (!strcmp(key, "glass.tint")) { dock_reload(); widgets_reload(); }
    else if (!strcmp(key, "accent")) { apply_css(); style(); apply_bar(); widgets_reload(); }
    else if (g_str_has_prefix(key, "corners.")) corners_reload();
    else if (g_str_has_prefix(key, "nightshift.")) { nightshift_changed(); refresh_in(30); }
    else if (g_str_has_prefix(key, "notify.dnd")) { focus_changed(); refresh_in(30); }
    else if (g_str_has_prefix(key, "idle.")) { idle_apply(); refresh_in(30); }
    else if (!strcmp(key, "privacy.dots")) privacy_changed();
}

/* a button showing the current choice; clicking it lists the others */
typedef struct { const char *key, *def; const char *const *vals, *const *names; int num; } Choice;

static const char *choice_value(const Choice *c) {          /* numbers are kept as numbers in glassd.json */
    static char buf[32];
    if (!c->num) return cfg_str(c->key, c->def);
    g_snprintf(buf, sizeof buf, "%g", cfg_num(c->key, atof(c->def)));
    return buf;
}

static const char *choice_name(const Choice *c, const char *v) {
    int i;
    for (i = 0; c->vals[i]; i++) if (!strcmp(c->vals[i], v)) return c->names[i];
    return v;
}

typedef struct { const Choice *c; GtkWidget *button; } Picking;

static void picking_free(gpointer u) {
    Picking *p = u;
    if (p->button) g_object_remove_weak_pointer(G_OBJECT(p->button), (gpointer *)&p->button);
    g_free(p);
}

static void choice_pick(int i, gpointer u) {
    Picking *p = u;
    const Choice *c = p->c;
    if (c->num) cfg_set_num(c->key, atof(c->vals[i])); else cfg_set_str(c->key, c->vals[i]);
    if (p->button) gtk_button_set_label(GTK_BUTTON(p->button), c->names[i]);
    applied(c->key);
}

static void choice_open(GtkButton *b, gpointer u) {
    const Choice *c = u;
    MenuItem m[24];
    Picking *p = g_new(Picking, 1);
    int i;
    for (i = 0; c->vals[i] && i < 24; i++) m[i] = (MenuItem){ c->names[i], i, !strcmp(choice_value(c), c->vals[i]) ? MENU_CHECK : 0, NULL };
    p->c = c;
    p->button = GTK_WIDGET(b);
    g_object_add_weak_pointer(G_OBJECT(b), (gpointer *)&p->button);   /* the page may be rebuilt while the menu is open */
    menu_popup_at_pointer(m, i, choice_pick, p, picking_free);
}

static GtkWidget *choice(const Choice *c) {
    GtkWidget *b = gtk_button_new_with_label(choice_name(c, choice_value(c)));
    cls(b, "push");
    gtk_widget_set_can_focus(b, FALSE);
    g_signal_connect(b, "clicked", G_CALLBACK(choice_open), (gpointer)c);
    return b;
}

static void key_toggled(int on, gpointer key) { cfg_set_bool(key, on); applied(key); if (glass_prev) gtk_widget_queue_draw(glass_prev); }
static GtkWidget *sw(const char *key, int def) { return toggle(cfg_bool(key, def), key_toggled, (gpointer)key); }

/* apply a slider once it has settled, not on every pixel */
static gboolean slide_apply(gpointer u) { (void)u; slide_timer = 0; applied(slide_key); return G_SOURCE_REMOVE; }
static void key_slid(double v, gpointer key) {
    cfg_set_num(key, v);
    if (glass_prev && g_str_has_prefix(key, "glass.")) gtk_widget_queue_draw(glass_prev);
    if (slide_timer) { g_source_remove(slide_timer); if (slide_key != key) applied(slide_key); }
    slide_key = key;
    slide_timer = g_timeout_add(250, slide_apply, NULL);
}
static GtkWidget *sl(const char *key, double lo, double hi, double step, double def) {
    return slider(lo, hi, step, cfg_num(key, def), &def, key_slid, (gpointer)key);
}

/* system values: set directly */
static void sys_slid(double v, gpointer fmt) {
    char cmd[160];
    g_snprintf(cmd, sizeof cmd, fmt, (int)v);
    run(cmd);
}
static GtkWidget *sys_scale(const char *read, const char *write, double lo) {
    char *v = run_out(read);
    GtkWidget *s = slider(lo, 100, 1, atof(v), NULL, sys_slid, (gpointer)write);
    g_free(v);
    return s;
}
static void sys_toggled(int on, gpointer cmds) { const char *const *c = cmds; run(c[on ? 0 : 1]); }
static GtkWidget *sys_sw(const char *check, const char *const *cmds) {
    char *v = run_out(check);
    GtkWidget *s = toggle(*v == '1', sys_toggled, (gpointer)cmds);
    g_free(v);
    return s;
}
static void dnd_toggled(int on, gpointer u) { (void)u; notify_dnd_set(on); }
static void low_toggled(int on, gpointer u) { (void)u; power_low_set(on); }
static void ns_toggled(int on, gpointer u) { (void)u; nightshift_set(on); }
static void time_done(GtkEntry *e, gpointer key) {
    int h, m;
    if (sscanf(gtk_entry_get_text(e), "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) {
        char v[8];
        g_snprintf(v, sizeof v, "%02d:%02d", h, m);
        cfg_set_str(key, v);
        nightshift_changed();
        focus_changed();
    }
}
static gboolean time_left(GtkWidget *w, GdkEvent *e, gpointer key) { (void)e; time_done(GTK_ENTRY(w), key); return FALSE; }
static GtkWidget *time_entry(const char *key, const char *def) {
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e), cfg_str(key, def));
    gtk_entry_set_width_chars(GTK_ENTRY(e), 6);
    gtk_entry_set_max_length(GTK_ENTRY(e), 5);
    g_signal_connect(e, "activate", G_CALLBACK(time_done), (gpointer)key);
    g_signal_connect(e, "focus-out-event", G_CALLBACK(time_left), (gpointer)key);
    return e;
}
static void unmute_clicked(GtkButton *b, gpointer u) { (void)u; notify_mute_app(gtk_widget_get_name(GTK_WIDGET(b)), 0); refresh_in(50); }

static gboolean refresh_now(gpointer u) { (void)u; refresh_timer = 0; if (win && cur >= 0) show_pane(cur); return G_SOURCE_REMOVE; }
static void refresh_in(guint ms) { if (refresh_timer) g_source_remove(refresh_timer); refresh_timer = g_timeout_add(ms, refresh_now, NULL); }

static void run_clicked(GtkButton *b, gpointer u) {
    (void)u;
    run(g_object_get_data(G_OBJECT(b), "cmd"));
    if (g_object_get_data(G_OBJECT(b), "refresh")) refresh_in(2500);
}
static GtkWidget *push(const char *text) {
    GtkWidget *b = gtk_button_new_with_label(text);
    cls(b, "push");
    gtk_widget_set_can_focus(b, FALSE);
    return b;
}
static GtkWidget *button(const char *text, const char *cmd) {
    GtkWidget *b = push(text);
    g_object_set_data_full(G_OBJECT(b), "cmd", g_strdup(cmd), g_free);
    g_signal_connect(b, "clicked", G_CALLBACK(run_clicked), NULL);
    return b;
}
static GtkWidget *action(const char *text, const char *cmd) {   /* a button whose result the page should show */
    GtkWidget *b = button(text, cmd);
    g_object_set_data(G_OBJECT(b), "refresh", GINT_TO_POINTER(1));
    return b;
}


/* ---------------- Login Items: ~/.config/autostart, which the session's systemd runs ---------------- */
static char *autostart_dir(void) { return g_build_filename(g_get_user_config_dir(), "autostart", NULL); }

static void login_remove(GtkButton *b, gpointer path) { (void)b; g_unlink(path); refresh_in(30); }

static void bg_toggled(int on, gpointer sys_path) {   /* a system entry: an override with Hidden=true turns it off */
    char *dir = autostart_dir(), *base = g_path_get_basename(sys_path), *mine = g_build_filename(dir, base, NULL);
    if (on) g_unlink(mine);
    else {
        GKeyFile *k = g_key_file_new();
        g_key_file_load_from_file(k, sys_path, G_KEY_FILE_KEEP_TRANSLATIONS, NULL);
        g_key_file_set_boolean(k, G_KEY_FILE_DESKTOP_GROUP, G_KEY_FILE_DESKTOP_KEY_HIDDEN, TRUE);
        g_mkdir_with_parents(dir, 0755);
        g_key_file_save_to_file(k, mine, NULL);
        g_key_file_free(k);
    }
    g_free(dir); g_free(base); g_free(mine);
}

static GtkWidget *app_icon(GAppInfo *a, int px) {
    GIcon *ic = a ? g_app_info_get_icon(a) : NULL;
    GtkWidget *im = ic ? gtk_image_new_from_gicon(ic, GTK_ICON_SIZE_DND) : gtk_image_new_from_icon_name("application-x-executable", GTK_ICON_SIZE_DND);
    gtk_image_set_pixel_size(GTK_IMAGE(im), px);
    return im;
}

static void login_add_picked(GtkListBox *l, GtkListBoxRow *row, gpointer pop) {
    const char *file = g_object_get_data(G_OBJECT(row), "file");
    char *dir = autostart_dir(), *base = g_path_get_basename(file), *to = g_build_filename(dir, base, NULL);
    GFile *a = g_file_new_for_path(file), *b = g_file_new_for_path(to);
    (void)l;
    g_mkdir_with_parents(dir, 0755);
    g_file_copy(a, b, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL, NULL);
    g_object_unref(a); g_object_unref(b);
    g_free(dir); g_free(base); g_free(to);
    gtk_popover_popdown(GTK_POPOVER(pop));
    refresh_in(30);
}

static gint by_app_name(gconstpointer a, gconstpointer b) { return g_utf8_collate(g_app_info_get_name((GAppInfo *)a), g_app_info_get_name((GAppInfo *)b)); }

static void login_add(GtkButton *b, gpointer u) {
    GtkWidget *pop = gtk_popover_new(GTK_WIDGET(b)), *sc = gtk_scrolled_window_new(NULL, NULL), *list = gtk_list_box_new();
    GList *apps = g_list_sort(g_app_info_get_all(), by_app_name), *l;
    (void)u;
    gtk_style_context_add_class(gtk_widget_get_style_context(pop), "applist");
    for (l = apps; l; l = l->next) {
        GAppInfo *a = l->data;
        const char *f = G_IS_DESKTOP_APP_INFO(a) ? g_desktop_app_info_get_filename(G_DESKTOP_APP_INFO(a)) : NULL;
        GtkWidget *row, *h;
        if (!f || !g_app_info_should_show(a)) continue;
        row = gtk_list_box_row_new();
        h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_container_set_border_width(GTK_CONTAINER(h), 4);
        gtk_box_pack_start(GTK_BOX(h), app_icon(a, 22), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(h), gtk_label_new(g_app_info_get_name(a)), FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(row), h);
        g_object_set_data_full(G_OBJECT(row), "file", g_strdup(f), g_free);
        gtk_container_add(GTK_CONTAINER(list), row);
    }
    g_list_free_full(apps, g_object_unref);
    g_signal_connect(list, "row-activated", G_CALLBACK(login_add_picked), pop);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(sc, 280, 360);
    gtk_container_add(GTK_CONTAINER(sc), list);
    gtk_container_add(GTK_CONTAINER(pop), sc);
    gtk_widget_show_all(sc);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void login_items(GtkWidget *page) {
    char *dir = autostart_dir();
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *e;
    GtkWidget *c = card(page, "Open at Login"), *add;
    int any = 0;
    while (d && (e = g_dir_read_name(d))) {
        char *path = g_build_filename(dir, e, NULL);
        GDesktopAppInfo *a = g_str_has_suffix(e, ".desktop") ? g_desktop_app_info_new_from_filename(path) : NULL;
        if (a && !g_desktop_app_info_get_is_hidden(a) && g_desktop_app_info_get_show_in(a, NULL)) {
            GtkWidget *rm = push("Remove");
            g_object_set_data_full(G_OBJECT(rm), "path", g_strdup(path), g_free);
            g_signal_connect(rm, "clicked", G_CALLBACK(login_remove), g_object_get_data(G_OBJECT(rm), "path"));
            line(c, app_icon(G_APP_INFO(a), 26), g_app_info_get_name(G_APP_INFO(a)), NULL, rm);
            any = 1;
        }
        if (a) g_object_unref(a);
        g_free(path);
    }
    if (d) g_dir_close(d);
    add = push("Add\xe2\x80\xa6");
    g_signal_connect(add, "clicked", G_CALLBACK(login_add), NULL);
    line(c, NULL, any ? "Add another app" : "No apps open at login", "They start when you log in", add);

    c = card(page, "Allow in the Background");
    {
        const char *const *sys = g_get_system_config_dirs();
        int i, shown = 0;
        for (i = 0; sys[i]; i++) {
            char *sd = g_build_filename(sys[i], "autostart", NULL);
            GDir *sdir = g_dir_open(sd, 0, NULL);
            while (sdir && (e = g_dir_read_name(sdir))) {
                char *path = g_build_filename(sd, e, NULL), *mine = g_build_filename(dir, e, NULL);
                GDesktopAppInfo *a = g_str_has_suffix(e, ".desktop") ? g_desktop_app_info_new_from_filename(path) : NULL;
                GDesktopAppInfo *o = g_file_test(mine, G_FILE_TEST_EXISTS) ? g_desktop_app_info_new_from_filename(mine) : NULL;
                if (a && !g_desktop_app_info_get_is_hidden(a) && g_desktop_app_info_get_show_in(a, NULL)) {
                    int on = !(o && g_desktop_app_info_get_is_hidden(o));
                    GtkWidget *t = toggle(on, bg_toggled, NULL);
                    char *keep = g_strdup(path);
                    g_object_set_data_full(G_OBJECT(t), "path", keep, g_free);
                    ((Toggle *)g_object_get_data(G_OBJECT(t), "toggle"))->data = keep;
                    line(c, app_icon(G_APP_INFO(a), 26), g_app_info_get_name(G_APP_INFO(a)),
                         g_desktop_app_info_get_string(a, "Comment"), t);
                    shown++;
                }
                if (a) g_object_unref(a);
                if (o) g_object_unref(o);
                g_free(path); g_free(mine);
            }
            if (sdir) g_dir_close(sdir);
            g_free(sd);
        }
        if (!shown) info(c, "Nothing else starts in the background", "");
    }
    g_free(dir);
}

/* ---------------- default apps (written to mimeapps.list by GIO, like xdg-mime) ---------------- */
typedef struct { GList *apps; const char *const *types; } DefPick;
static void defpick_free(gpointer p) { DefPick *k = p; g_list_free_full(k->apps, g_object_unref); g_free(k); }
static void default_picked(int id, gpointer p) {
    DefPick *k = p;
    GAppInfo *a = g_list_nth_data(k->apps, id - 1);
    int i;
    if (!a) return;
    for (i = 0; k->types[i]; i++) g_app_info_set_as_default_for_type(a, k->types[i], NULL);
    refresh_in(30);
}
static void default_clicked(GtkButton *b, gpointer types) {
    DefPick *k = g_new0(DefPick, 1);
    GAppInfo *cur = g_app_info_get_default_for_type(((const char *const *)types)[0], FALSE);
    MenuItem m[24];
    GList *l;
    int n = 0;
    (void)b;
    k->types = types;
    k->apps = g_list_sort(g_app_info_get_all_for_type(((const char *const *)types)[0]), by_app_name);
    for (l = k->apps; l && n < 24; l = l->next, n++)
        m[n] = (MenuItem){ g_app_info_get_name(l->data), n + 1, cur && g_app_info_equal(cur, l->data) ? MENU_CHECK : 0, NULL };
    if (cur) g_object_unref(cur);
    if (n) menu_popup_at_pointer(m, n, default_picked, k, defpick_free);
    else defpick_free(k);
}
static GtkWidget *default_app(const char *const *types) {
    GAppInfo *cur = g_app_info_get_default_for_type(types[0], FALSE);
    GtkWidget *b = push(cur ? g_app_info_get_name(cur) : "Choose\xe2\x80\xa6");
    if (cur) g_object_unref(cur);
    g_signal_connect(b, "clicked", G_CALLBACK(default_clicked), (gpointer)types);
    return b;
}

/* ---------------- input sources ---------------- */
static void layouts_set(GPtrArray *codes) {
    char *v;
    g_ptr_array_add(codes, NULL);
    v = g_strjoinv(",", (char **)codes->pdata);
    cfg_set_str("input.layouts", v);
    g_free(v);
    apply_hypr();
    input_init();
    refresh_in(30);
}
static GPtrArray *layouts_now(void) {
    const char *v = cfg_str("input.layouts", "");
    char **l = g_strsplit(*v ? v : "us", ",", -1);
    GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
    int i;
    for (i = 0; l[i]; i++) if (*l[i]) g_ptr_array_add(a, g_strdup(l[i]));
    g_strfreev(l);
    return a;
}
static void layout_remove(GtkButton *b, gpointer code) {
    GPtrArray *a = layouts_now();
    guint i;
    (void)b;
    for (i = 0; i < a->len; i++) if (!strcmp(a->pdata[i], code)) { g_ptr_array_remove_index(a, i); break; }
    if (a->len) layouts_set(a);
    g_ptr_array_unref(a);
}
static void layout_added(int id, gpointer u) {
    GPtrArray *a = layouts_now();
    (void)u;
    g_ptr_array_add(a, g_strdup(input_sources[id - 1].code));
    layouts_set(a);
    g_ptr_array_unref(a);
}
static void layout_add(GtkButton *b, gpointer u) {
    GPtrArray *a = layouts_now();
    MenuItem m[40];
    int i, n = 0;
    guint k;
    (void)b; (void)u;
    for (i = 0; input_sources[i].code && n < 40; i++) {
        int have = 0;
        for (k = 0; k < a->len; k++) if (!strcmp(a->pdata[k], input_sources[i].code)) have = 1;
        if (!have) m[n++] = (MenuItem){ input_sources[i].name, i + 1, 0, input_sources[i].label };
    }
    g_ptr_array_unref(a);
    if (n) menu_popup_at_pointer(m, n, layout_added, NULL, NULL);
}
static void input_sources_card(GtkWidget *page) {
    GtkWidget *c = card(page, "Input Sources"), *add;
    GPtrArray *a = layouts_now();
    guint i;
    for (i = 0; i < a->len; i++) {
        const InputSource *src = input_source(a->pdata[i]);
        GtkWidget *rm = NULL;
        if (a->len > 1) {
            rm = push("Remove");
            g_signal_connect(rm, "clicked", G_CALLBACK(layout_remove), (gpointer)(src ? src->code : ""));
        }
        line(c, NULL, src ? src->name : a->pdata[i], i == 0 ? "Used when you log in" : NULL, rm);
    }
    add = push("Add\xe2\x80\xa6");
    g_signal_connect(add, "clicked", G_CALLBACK(layout_add), NULL);
    line(c, NULL, "Add an input source", a->len > 1 ? "Alt + Shift switches; the menu bar shows which one is on" : "With two or more, they show in the menu bar", add);
    g_ptr_array_unref(a);
}

/* ---------------- storage bar ---------------- */
static gboolean storage_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    struct statvfs v;
    double used = 0;
    int W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w);
    (void)u;
    if (!statvfs("/", &v) && v.f_blocks) used = 1.0 - (double)v.f_bavail / v.f_blocks;
    rrect(cr, 0, (H - 10) / 2.0, W, 10, 5);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.15);
    cairo_fill(cr);
    rrect(cr, 0, (H - 10) / 2.0, MAX(10, W * used), 10, 5);
    if (used > 0.9) cairo_set_source_rgb(cr, 1, 0.27, 0.23);
    else colour(cr, cfg_str("accent", "#0a84ff"), 1);
    cairo_fill(cr);
    return FALSE;
}
static void storage_line(GtkWidget *c) {
    struct statvfs v;
    char *sub = NULL, *a, *t;
    if (statvfs("/", &v)) return;
    a = g_format_size((guint64)v.f_bavail * v.f_frsize);
    t = g_format_size((guint64)v.f_blocks * v.f_frsize);
    sub = g_strdup_printf("%s available of %s", a, t);
    line(c, NULL, "Storage", sub, canvas(220, 20, G_CALLBACK(storage_draw), NULL));
    g_free(a); g_free(t); g_free(sub);
}

/* ---------------- accent dots ---------------- */
static gboolean dot_draw(GtkWidget *w, cairo_t *cr, gpointer hex) {
    (void)w;
    colour(cr, hex, 1);
    cairo_arc(cr, 13, 13, 9, 0, 2 * G_PI);
    cairo_fill(cr);
    if (!g_ascii_strcasecmp(cfg_str("accent", "#0a84ff"), hex)) {
        cairo_set_source_rgba(cr, 1, 1, 1, 0.45);
        cairo_set_line_width(cr, 2);
        cairo_arc(cr, 13, 13, 12, 0, 2 * G_PI);
        cairo_stroke(cr);
    }
    return FALSE;
}
static gboolean dot_press(GtkWidget *w, GdkEventButton *e, gpointer hex) {
    (void)w; (void)e;
    cfg_set_str("accent", hex);
    applied("accent");
    gtk_widget_queue_draw(win);
    return TRUE;
}

/* weather options live in MacShell's widget settings, shared with it */
static void widget_setting(const char *k, const char *v) {
    char *p = g_build_filename(g_get_home_dir(), ".config/macwidgets/settings.json", NULL), *out;
    JsonNode *n = load_json(".config/macwidgets/settings.json");
    if (!n || !JSON_NODE_HOLDS_OBJECT(n)) { if (n) json_node_unref(n); n = json_node_new(JSON_NODE_OBJECT); json_node_take_object(n, json_object_new()); }
    json_object_set_string_member(json_node_get_object(n), k, v);
    out = json_to_string(n, TRUE);
    g_file_set_contents(p, out, -1, NULL);
    g_free(out); g_free(p);
    json_node_unref(n);
}
static void weather_city(GtkEntry *e, gpointer u) {
    const char *t = gtk_entry_get_text(e);
    char *s = g_strstrip(g_strdup(t));
    (void)u;
    widget_setting("cityName", s);
    widget_setting("locMode", *s ? "city" : "auto");
    g_free(s);
    weather_refresh();
}
static gboolean weather_city_left(GtkWidget *w, GdkEvent *e, gpointer u) { (void)e; weather_city(GTK_ENTRY(w), u); return FALSE; }
static void weather_unit(GtkButton *b, gpointer u) {
    int f = !strcmp(gtk_button_get_label(b), "Celsius");
    (void)u;
    gtk_button_set_label(b, f ? "Fahrenheit" : "Celsius");
    widget_setting("tempUnit", f ? "F" : "C");
    weather_refresh();
}

static void clock_label(GtkEntry *e, gpointer u);

/* ---------------- Widgets: add from a gallery, as in MacShell ---------------- */
typedef struct { const WidgetKind *k; int size; GtkWidget *seg[3]; } AddRow;
static const char *const size_key[] = { "small", "medium", "large" };
static const char *const size_name[] = { "Small", "Medium", "Large" };
static GtkWidget *placed_card, *gallery_note;
static guint scale_timer;
static double scale_value;

static const char *const *kind_tile(const char *type) {
    static const char *const t[][4] = {
        { "weather", "\xef\x83\x82", "#5AC8FA", "#0A6CFF" }, { "calendar", "\xef\x81\xb3", "#FF5E57", "#E8342A" },
        { "clock", "\xef\x80\x97", "#6B6B70", "#4A4A4F" }, { "player", "\xef\x80\x81", "#FF5E7E", "#E8344F" },
        { "batteries", "\xef\x89\x80", "#4CD964", "#28A745" }, { "notes", "\xef\x89\x89", "#FFD60A", "#FF9F0A" },
        { "image", "\xef\x80\xbe", "#5AC8FA", "#007AFF" } };
    guint i;
    for (i = 0; i < G_N_ELEMENTS(t); i++) if (!strcmp(t[i][0], type)) return t[i];
    return t[6];
}
static GtkWidget *kind_icon(const char *type, int size) { const char *const *t = kind_tile(type); return tile(t[1], t[2], t[3], size); }
static const char *kind_name(const char *type) {
    int i;
    for (i = 0; widget_kinds[i].type; i++) if (!strcmp(widget_kinds[i].type, type)) return widget_kinds[i].name;
    return type;
}

static void gallery_say(const char *s) { if (gallery_note) { gtk_label_set_text(GTK_LABEL(gallery_note), s); gtk_widget_set_visible(gallery_note, *s != 0); } }

static void remove_clicked(GtkButton *b, gpointer u);
/* "On Your Desktop": rebuilt in place, so the page keeps its scroll position */
static void fill_placed(void) {
    JsonNode *n = load_json(".config/macwidgets/settings.json");
    JsonArray *a = n && JSON_NODE_HOLDS_OBJECT(n) && json_object_has_member(json_node_get_object(n), "widgets")
                   ? json_object_get_array_member(json_node_get_object(n), "widgets") : NULL;
    GList *kids, *l;
    guint i;
    int shown = 0;
    if (!placed_card) { if (n) json_node_unref(n); return; }
    kids = gtk_container_get_children(GTK_CONTAINER(placed_card));
    for (l = kids; l; l = l->next) gtk_widget_destroy(l->data);
    g_list_free(kids);
    for (i = 0; a && i < json_array_get_length(a); i++) {
        JsonObject *o = json_array_get_object_element(a, i);
        const char *type = json_object_get_string_member_with_default(o, "type", ""), *size = json_object_get_string_member_with_default(o, "size", "small");
        const char *src = json_object_get_string_member_with_default(o, "src", "");
        char *sub, *base = *src ? g_path_get_basename(src) : NULL;
        GtkWidget *rm;
        int k, ok = 0;
        for (k = 0; widget_kinds[k].type; k++) ok |= !strcmp(widget_kinds[k].type, type);
        if (!ok) { g_free(base); continue; }
        sub = g_strdup_printf("%s%s%s", !strcmp(size, "large") ? "Large" : !strcmp(size, "medium") ? "Medium" : "Small", base ? " \xc2\xb7 " : "", base ? base : "");
        rm = push("Remove");
        g_object_set_data(G_OBJECT(rm), "index", GUINT_TO_POINTER(i));
        g_signal_connect(rm, "clicked", G_CALLBACK(remove_clicked), NULL);
        line(placed_card, kind_icon(type, 26), kind_name(type), sub, rm);
        g_free(sub); g_free(base);
        shown++;
    }
    if (!shown) line(placed_card, NULL, "No widgets yet", "Add one above and it appears on the desktop.", NULL);
    gtk_widget_show_all(placed_card);
    if (n) json_node_unref(n);
}
void settings_widgets_changed(void) { fill_placed(); }   /* a widget added or removed from the command line */
static void remove_clicked(GtkButton *b, gpointer u) {
    (void)u;
    widgets_remove(GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(b), "index")));
    gallery_say("");
    fill_placed();
}

static void size_pick(GtkButton *b, gpointer u) {
    AddRow *r = u;
    int i;
    for (i = 0; i < 3; i++) {
        if (!r->seg[i]) continue;
        if (GTK_BUTTON(r->seg[i]) == b) r->size = i;
        if (r->size == i) cls(r->seg[i], "picked");
        else gtk_style_context_remove_class(gtk_widget_get_style_context(r->seg[i]), "picked");
    }
}

static void added(gboolean ok) {
    gallery_say(ok ? "" : "No free space on the desktop for this widget. Remove one or pick a smaller size.");
    fill_placed();
}

static void add_clicked(GtkButton *b, gpointer u) {
    AddRow *r = u;
    (void)b;
    if (!strcmp(r->k->type, "image")) {                       /* a picture: choose the file first */
        GtkWidget *dlg = gtk_file_chooser_dialog_new("Choose a Picture", GTK_WINDOW(win), GTK_FILE_CHOOSER_ACTION_OPEN,
                                                     "Cancel", GTK_RESPONSE_CANCEL, "Add", GTK_RESPONSE_ACCEPT, NULL);
        GtkFileFilter *f = gtk_file_filter_new();
        char *pics = g_build_filename(g_get_home_dir(), "Pictures", NULL);
        gtk_file_filter_set_name(f, "Pictures");
        gtk_file_filter_add_pixbuf_formats(f);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), f);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), pics);
        g_free(pics);
        if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
            char *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
            if (file) added(widgets_add("image", size_key[r->size], file));
            g_free(file);
        }
        gtk_widget_destroy(dlg);
        return;
    }
    added(widgets_add(r->k->type, size_key[r->size], NULL));
}

static gboolean scale_apply(gpointer u) { (void)u; scale_timer = 0; widgets_set_scale(scale_value); return G_SOURCE_REMOVE; }
static void scale_slid(double v, gpointer u) {
    (void)u;
    scale_value = round(v * 100) / 100;
    if (scale_timer) g_source_remove(scale_timer);
    scale_timer = g_timeout_add(300, scale_apply, NULL);
}

static void edit_widgets_clicked(GtkButton *b, gpointer u) {
    (void)b; (void)u;
    gtk_widget_destroy(win);              /* out of the way, so the desktop shows */
    widgets_edit();
}
static GtkWidget *edit_widgets_button(void) {
    GtkWidget *b = push("Edit Widgets\xe2\x80\xa6");
    g_signal_connect(b, "clicked", G_CALLBACK(edit_widgets_clicked), NULL);
    return b;
}

static void widgets_page(GtkWidget *page) {
    JsonNode *wn = load_json(".config/macwidgets/settings.json");
    JsonObject *wo = wn && JSON_NODE_HOLDS_OBJECT(wn) ? json_node_get_object(wn) : NULL;
    GtkWidget *c, *city = gtk_entry_new(), *unit, *e = gtk_entry_new();
    static const double one = 1.0;
    int i, s;
    c = card(page, NULL);
    line(c, NULL, "Show widgets on the desktop", NULL, sw("widgets.enabled", 1));
    line(c, NULL, "Show desktop icons", "The files in your Desktop folder, down the right side", sw("desktop.icons", 0));
    line(c, NULL, "Edit Widgets", "Move, resize, remove and add widgets on the desktop itself", edit_widgets_button());
    row(c, "Widget size", slider(0.6, 1.5, 0.05, wo ? json_object_get_double_member_with_default(wo, "widgetScale", 1.0) : 1.0, &one, scale_slid, NULL));

    c = card(page, "Add a Widget");
    for (i = 0; widget_kinds[i].type; i++) {
        AddRow *r = g_new0(AddRow, 1);
        GtkWidget *ctl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4), *add = push("+ Add");
        r->k = &widget_kinds[i];
        r->size = strchr(r->k->sizes, 'S') ? 0 : strchr(r->k->sizes, 'M') ? 1 : 2;
        if (strlen(r->k->sizes) > 1)
            for (s = 0; s < 3; s++) {
                if (!strchr(r->k->sizes, "SML"[s])) continue;
                r->seg[s] = push(size_name[s]);
                cls(r->seg[s], "seg");
                if (s == r->size) cls(r->seg[s], "picked");
                g_signal_connect(r->seg[s], "clicked", G_CALLBACK(size_pick), r);
                gtk_box_pack_start(GTK_BOX(ctl), r->seg[s], FALSE, FALSE, 0);
            }
        else gtk_box_pack_start(GTK_BOX(ctl), lab(size_name[r->size], "sub"), FALSE, FALSE, 0);
        gtk_widget_set_margin_start(add, 8);
        g_signal_connect(add, "clicked", G_CALLBACK(add_clicked), r);
        g_object_set_data_full(G_OBJECT(add), "row", r, g_free);
        gtk_box_pack_start(GTK_BOX(ctl), add, FALSE, FALSE, 0);
        line(c, kind_icon(r->k->type, 26), r->k->name, r->k->hint, ctl);
    }
    gallery_note = lab("", "sub");
    gtk_widget_set_margin_start(gallery_note, 4);
    gtk_box_pack_start(GTK_BOX(page), gallery_note, FALSE, FALSE, 0);
    gtk_widget_set_no_show_all(gallery_note, TRUE);

    placed_card = card(page, "On Your Desktop");
    g_signal_connect(placed_card, "destroy", G_CALLBACK(gtk_widget_destroyed), &placed_card);
    g_signal_connect(gallery_note, "destroy", G_CALLBACK(gtk_widget_destroyed), &gallery_note);
    fill_placed();
    note(page, "New widgets go to the first free place, top left first. Notes shows ~/.config/macwidgets/notes.md: click the widget to edit it.");

    c = card(page, "Options");
    line(c, NULL, "Lyrics in Now Playing", "Looked up on lrclib.net", sw("widgets.lyrics", 1));
    gtk_entry_set_text(GTK_ENTRY(city), wo && !g_strcmp0(json_object_get_string_member_with_default(wo, "locMode", "auto"), "city")
                                         ? json_object_get_string_member_with_default(wo, "cityName", "") : "");
    gtk_entry_set_placeholder_text(GTK_ENTRY(city), "Automatic");
    gtk_entry_set_width_chars(GTK_ENTRY(city), 14);
    g_signal_connect(city, "activate", G_CALLBACK(weather_city), NULL);
    g_signal_connect(city, "focus-out-event", G_CALLBACK(weather_city_left), NULL);
    line(c, NULL, "Weather location", "A city, or empty to use your network's location", city);
    unit = push(wo && !g_strcmp0(json_object_get_string_member_with_default(wo, "tempUnit", "C"), "F") ? "Fahrenheit" : "Celsius");
    g_signal_connect(unit, "clicked", G_CALLBACK(weather_unit), NULL);
    line(c, NULL, "Temperature", NULL, unit);
    gtk_entry_set_text(GTK_ENTRY(e), cfg_str("widgets.clockLabel", "RIY"));
    gtk_entry_set_max_length(GTK_ENTRY(e), 5);
    gtk_entry_set_width_chars(GTK_ENTRY(e), 6);
    g_signal_connect(e, "activate", G_CALLBACK(clock_label), NULL);
    line(c, NULL, "Clock label", "Press Return to apply", e);
    if (wn) json_node_unref(wn);
}

static void clock_label(GtkEntry *e, gpointer u) { (void)u; cfg_set_str("widgets.clockLabel", gtk_entry_get_text(e)); widgets_reload(); }

/* ---------------- wallpaper: rounded thumbnails, decoded one per idle slot ---------------- */
static GList *thumb_queue;
static GtkWidget *thumb_grid;
static int thumb_n;
static char *current_wall;

typedef struct { GdkPixbuf *pix; char *path; double w, h; } Thumb;
static void thumb_free(gpointer p) { Thumb *t = p; g_object_unref(t->pix); g_free(t->path); g_free(t); }

static void cover(cairo_t *cr, GdkPixbuf *p, double w, double h, double r) {
    double k = MAX(w / gdk_pixbuf_get_width(p), h / gdk_pixbuf_get_height(p));
    cairo_save(cr);
    rrect(cr, 0, 0, w, h, r);
    cairo_clip(cr);
    cairo_translate(cr, (w - gdk_pixbuf_get_width(p) * k) / 2, (h - gdk_pixbuf_get_height(p) * k) / 2);
    cairo_scale(cr, k, k);
    gdk_cairo_set_source_pixbuf(cr, p, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
}

static gboolean thumb_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    Thumb *t = u;
    (void)w;
    cover(cr, t->pix, t->w, t->h, 12);
    if (!g_strcmp0(t->path, current_wall)) {
        GdkRGBA a;
        accent(&a.red, &a.green, &a.blue);
        rrect(cr, 1.5, 1.5, t->w - 3, t->h - 3, 11);
        cairo_set_source_rgb(cr, a.red, a.green, a.blue);
        cairo_set_line_width(cr, 3);
        cairo_stroke(cr);
    }
    return FALSE;
}

/* awww, or swww (its old name, which most distributions still package) */
static const char *wall_tool(void) {
    static const char *tool;
    if (!tool) { char *p = g_find_program_in_path("awww"); tool = p ? "awww" : "swww"; g_free(p); }
    return tool;
}

static gboolean thumb_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    Thumb *t = u;
    char *mp = g_build_filename(g_get_home_dir(), ".local/bin/mshellpaper", NULL);
    /* through MshellPaper when it is installed: it stops a video wallpaper, plays its transition, remembers the choice
       and re-tints the shell; plain awww/swww otherwise */
    const char *viamp[] = { mp, "set", t->path, NULL };
    const char *argv[] = { wall_tool(), "img", "--transition-type", "grow", "--transition-duration", "0.7", t->path, NULL };
    (void)w; (void)e;
    if (e->button != 1) { g_free(mp); return TRUE; }
    g_spawn_async(NULL, (char **)(g_file_test(mp, G_FILE_TEST_IS_EXECUTABLE) ? viamp : argv), NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    g_free(mp);
    g_free(current_wall);
    current_wall = g_strdup(t->path);
    gtk_widget_queue_draw(win);
    return TRUE;
}

static gboolean next_thumb(gpointer u) {
    char *path;
    GdkPixbuf *p;
    (void)u;
    if (!thumb_queue) { thumb_source = 0; return G_SOURCE_REMOVE; }
    path = thumb_queue->data;
    thumb_queue = g_list_delete_link(thumb_queue, thumb_queue);
    p = gdk_pixbuf_new_from_file_at_size(path, 320, 320, NULL);
    if (p) {
        Thumb *t = g_new0(Thumb, 1);
        GtkWidget *a;
        t->pix = p; t->path = path; t->w = 158; t->h = 89;
        a = canvas(t->w, t->h, G_CALLBACK(thumb_draw), t);
        g_object_set_data_full(G_OBJECT(a), "state", t, thumb_free);
        gtk_widget_add_events(a, GDK_BUTTON_PRESS_MASK);
        g_signal_connect(a, "button-press-event", G_CALLBACK(thumb_press), t);
        gtk_grid_attach(GTK_GRID(thumb_grid), a, thumb_n % 3, thumb_n / 3, 1, 1);
        gtk_widget_show(a);
        thumb_n++;
    } else g_free(path);
    return G_SOURCE_CONTINUE;
}

static void thumbs_stop(void) {
    if (thumb_source) { g_source_remove(thumb_source); thumb_source = 0; }
    g_list_free_full(thumb_queue, g_free);
    thumb_queue = NULL;
}

static void scan(const char *dir, int depth) {
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *n;
    while (d && (n = g_dir_read_name(d)) && g_list_length(thumb_queue) < 60) {
        char *p = g_build_filename(dir, n, NULL), *low = g_ascii_strdown(n, -1);
        if (g_file_test(p, G_FILE_TEST_IS_DIR)) { if (depth) scan(p, depth - 1); g_free(p); }
        else if (g_str_has_suffix(low, ".jpg") || g_str_has_suffix(low, ".jpeg") || g_str_has_suffix(low, ".png") || g_str_has_suffix(low, ".webp")) thumb_queue = g_list_append(thumb_queue, p);
        else g_free(p);
        g_free(low);
    }
    if (d) g_dir_close(d);
}

/* MshellPaper's own options live in its state file; they are set through the picker so it stays the only writer */
static void wp_opt(const char *key, const char *val) {
    char *mp = g_build_filename(g_get_home_dir(), ".local/bin/mshellpaper", NULL);
    const char *argv[] = { mp, "opt", key, val, NULL };
    g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
    g_free(mp);
}
static void wp_toggled(int on, gpointer key) { wp_opt(key, on ? "true" : "false"); }
static const int wp_every[] = { 0, 15, 30, 60, 180, 1440 };
static const char *wp_every_name(int m) {
    switch (m) { case 0: return "Never"; case 15: return "Every 15 minutes"; case 30: return "Every 30 minutes";
                 case 60: return "Every hour"; case 180: return "Every 3 hours"; case 1440: return "Every day"; }
    return "Custom";
}
static void wp_cycle(GtkButton *b, gpointer u) {
    int m = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "min")), i, next = 0;
    char v[16];
    (void)u;
    for (i = 0; i < (int)G_N_ELEMENTS(wp_every); i++) if (wp_every[i] == m) next = wp_every[(i + 1) % G_N_ELEMENTS(wp_every)];
    g_object_set_data(G_OBJECT(b), "min", GINT_TO_POINTER(next));
    gtk_button_set_label(b, wp_every_name(next));
    g_snprintf(v, sizeof v, "%d", next);
    wp_opt("rotateMin", v);
}

/* ---------------- lists read from the system ---------------- */
/* nmcli -t separates with ':' and escapes it with '\' */
static char **nm_fields(const char *s) {
    GPtrArray *a = g_ptr_array_new();
    GString *f = g_string_new(NULL);
    for (; *s; s++) {
        if (*s == '\\' && s[1]) g_string_append_c(f, *++s);
        else if (*s == ':') { g_ptr_array_add(a, g_string_free(f, FALSE)); f = g_string_new(NULL); }
        else g_string_append_c(f, *s);
    }
    g_ptr_array_add(a, g_string_free(f, FALSE));
    g_ptr_array_add(a, NULL);
    return (char **)g_ptr_array_free(a, FALSE);
}

static void wifi_menu(GtkButton *b, gpointer u) { (void)b; (void)u; net_menu_toggle(0); }

static void wifi_list(GtkWidget *page) {
    char *out = run_out("nmcli -t -f IN-USE,SIGNAL,SECURITY,SSID device wifi list --rescan no 2>/dev/null");
    char *saved = run_out("nmcli -t -f NAME connection show 2>/dev/null");
    char **l = g_strsplit(out, "\n", -1), **known = g_strsplit(saved, "\n", -1);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GtkWidget *c = card(page, "Networks"), *other = push("Other\xe2\x80\xa6");
    char *current = NULL;
    int i, n = 0, pass;
    for (i = 0; l[i] && !current; i++) {
        char **f = nm_fields(l[i]);
        if (g_strv_length(f) >= 4 && *f[0] == '*') current = g_strdup(f[3]);
        g_strfreev(f);
    }
    for (pass = 0; pass < 2; pass++)              /* the network in use first, then the rest */
    for (i = 0; l[i] && n < 12; i++) {
        char **f = nm_fields(l[i]), *sub;
        if (g_strv_length(f) >= 4 && *f[3] && !g_hash_table_contains(seen, f[3]) && (pass || !g_strcmp0(f[3], current))) {
            int here = !g_strcmp0(f[3], current), signal = atoi(f[1]), is_saved = 0, j;
            GtkWidget *control;
            g_hash_table_add(seen, g_strdup(f[3]));
            for (j = 0; known[j]; j++) {
                char **k = nm_fields(known[j]);
                if (!strcmp(k[0], f[3])) is_saved = 1;
                g_strfreev(k);
            }
            sub = g_strdup_printf("%s%s%s signal", here ? "Connected \xc2\xb7 " : is_saved ? "Saved \xc2\xb7 " : "",
                                  *f[2] ? "" : "Open \xc2\xb7 ", signal > 66 ? "Strong" : signal > 33 ? "Fair" : "Weak");
            if (here) control = lab("\xe2\x9c\x93", "value");
            else if (is_saved) {
                char *q = g_shell_quote(f[3]), *cmd = g_strdup_printf("nmcli connection up id %s", q);
                control = action("Connect", cmd);
                g_free(cmd);
                g_free(q);
            } else {
                control = push("Join\xe2\x80\xa6");
                g_signal_connect(control, "clicked", G_CALLBACK(wifi_menu), NULL);
            }
            line(c, tile("\xef\x87\xab", here ? "#3D9BFF" : "#6B6B70", here ? "#0A6CFF" : "#4A4A4F", 26), f[3], sub, control);
            g_free(sub);
            n++;
        }
        g_strfreev(f);
    }
    g_signal_connect(other, "clicked", G_CALLBACK(wifi_menu), NULL);
    line(c, NULL, n ? "Another network" : "No networks listed", NULL, other);
    g_hash_table_destroy(seen);
    g_free(current);
    g_strfreev(known);
    g_strfreev(l);
    g_free(saved);
    g_free(out);
}

/* every bluetoothctl call is bounded: with no adapter it waits forever */
#define BT_THERE "ls /sys/class/bluetooth/hci* >/dev/null 2>&1"

static void bt_menu(GtkButton *b, gpointer u) { (void)b; (void)u; net_menu_toggle(1); }

/* Rename = BlueZ's Device1.Alias, set over D-Bus (no argv/shell quoting for the new name); "" restores the device's own name */
static void bt_alias_set(GObject *src, GAsyncResult *res, gpointer u) {
    GError *err = NULL;
    GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
    (void)u;
    if (r) g_variant_unref(r);
    else { g_warning("bluetooth rename: %s", err->message); g_error_free(err); }
    refresh_in(300);
}
static void bt_alias_objects(GObject *src, GAsyncResult *res, gpointer data) {
    char **d = data;                    /* { mac, alias } */
    GError *err = NULL;
    GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err), *objs, *ifaces;
    GVariantIter it;
    const char *path, *found = NULL;
    if (!r) { g_warning("bluetooth rename: %s", err->message); g_error_free(err); g_strfreev(d); refresh_in(30); return; }
    objs = g_variant_get_child_value(r, 0);
    g_variant_iter_init(&it, objs);
    while (!found && g_variant_iter_next(&it, "{&o@a{sa{sv}}}", &path, &ifaces)) {
        GVariant *dev = g_variant_lookup_value(ifaces, "org.bluez.Device1", G_VARIANT_TYPE("a{sv}"));
        const char *addr;
        if (dev && g_variant_lookup(dev, "Address", "&s", &addr) && !g_ascii_strcasecmp(addr, d[0])) found = path;
        if (dev) g_variant_unref(dev);
        g_variant_unref(ifaces);
    }
    if (found)
        g_dbus_connection_call(G_DBUS_CONNECTION(src), "org.bluez", found, "org.freedesktop.DBus.Properties", "Set",
                               g_variant_new("(ssv)", "org.bluez.Device1", "Alias", g_variant_new_string(d[1])),
                               NULL, G_DBUS_CALL_FLAGS_NONE, 5000, NULL, bt_alias_set, NULL);
    else refresh_in(30);
    g_variant_unref(objs);
    g_variant_unref(r);
    g_strfreev(d);
}
static void bt_rename_save(GtkWidget *w, gpointer box) {
    GtkWidget *e = g_object_get_data(G_OBJECT(box), "entry");
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
    char **d = g_new0(char *, 3);
    (void)w;
    if (g_object_get_data(G_OBJECT(box), "saving")) return;     /* Enter, then focus-out: once is enough */
    g_object_set_data(G_OBJECT(box), "saving", GINT_TO_POINTER(1));
    d[0] = g_strdup(g_object_get_data(G_OBJECT(box), "mac"));
    d[1] = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(e))));
    if (g_utf8_strlen(d[1], -1) > 248) *g_utf8_offset_to_pointer(d[1], 248) = 0;   /* BlueZ's name limit */
    if (!bus || !strcmp(d[1], g_object_get_data(G_OBJECT(box), "name"))) { g_strfreev(d); if (bus) g_object_unref(bus); refresh_in(30); return; }
    g_dbus_connection_call(bus, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", NULL,
                           G_VARIANT_TYPE("(a{oa{sa{sv}}})"), G_DBUS_CALL_FLAGS_NONE, 5000, NULL, bt_alias_objects, d);
    g_object_unref(bus);
}
static gboolean bt_rename_key(GtkWidget *e, GdkEventKey *k, gpointer box) {
    (void)e;
    if (k->keyval != GDK_KEY_Escape) return FALSE;
    g_object_set_data(G_OBJECT(box), "saving", GINT_TO_POINTER(1));   /* the redraw's focus-out must not save */
    refresh_in(10);                     /* cancel: redraw the pane as it was */
    return TRUE;
}
static gboolean bt_rename_left(GtkWidget *e, GdkEvent *ev, gpointer box) { (void)ev; bt_rename_save(e, box); return FALSE; }
static void bt_rename(GtkButton *b, gpointer box) {
    GtkWidget *e = gtk_entry_new(), *done = push("Done");
    GList *kids = gtk_container_get_children(GTK_CONTAINER(box)), *k;
    (void)b;
    for (k = kids; k; k = k->next) gtk_widget_hide(k->data);
    g_list_free(kids);
    gtk_entry_set_text(GTK_ENTRY(e), g_object_get_data(G_OBJECT(box), "name"));
    gtk_entry_set_placeholder_text(GTK_ENTRY(e), "Device name");
    gtk_entry_set_width_chars(GTK_ENTRY(e), 18);
    gtk_entry_set_max_length(GTK_ENTRY(e), 248);
    g_object_set_data(G_OBJECT(box), "entry", e);
    g_signal_connect(e, "activate", G_CALLBACK(bt_rename_save), box);
    g_signal_connect(e, "focus-out-event", G_CALLBACK(bt_rename_left), box);
    g_signal_connect(e, "key-press-event", G_CALLBACK(bt_rename_key), box);
    g_signal_connect(done, "clicked", G_CALLBACK(bt_rename_save), box);
    gtk_box_pack_start(GTK_BOX(box), e, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), done, FALSE, FALSE, 0);
    gtk_widget_show(e);
    gtk_widget_show(done);
    gtk_widget_grab_focus(e);
    gtk_editable_select_region(GTK_EDITABLE(e), 0, -1);
}

static void bt_list(GtkWidget *page) {
    char *out = run_out(BT_THERE " && timeout 2 bluetoothctl devices Paired | head -n 8 | while read -r _ mac name; do "
                        "c=$(timeout 1 bluetoothctl info \"$mac\" | awk '$1==\"Connected:\"{print $2; exit}'); printf '%s\\t%s\\t%s\\n' \"$mac\" \"$c\" \"$name\"; done");
    char **l = g_strsplit(out, "\n", -1);
    GtkWidget *c = card(page, "My devices"), *pair;
    int i, n = 0;
    for (i = 0; l[i]; i++) {
        char **f = g_strsplit(l[i], "\t", 3), *cmd;
        if (g_strv_length(f) == 3 && strlen(f[0]) == 17 && strspn(f[0], "0123456789ABCDEFabcdef:") == 17) {
            int on = !strcmp(f[1], "yes");
            GtkWidget *ctl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6), *ren = push("Rename\xe2\x80\xa6");
            g_object_set_data_full(G_OBJECT(ctl), "mac", g_strdup(f[0]), g_free);
            g_object_set_data_full(G_OBJECT(ctl), "name", g_strdup(f[2]), g_free);
            g_signal_connect(ren, "clicked", G_CALLBACK(bt_rename), ctl);
            cmd = g_strdup_printf("timeout 15 bluetoothctl %s %s", on ? "disconnect" : "connect", f[0]);
            gtk_box_pack_start(GTK_BOX(ctl), ren, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(ctl), action(on ? "Disconnect" : "Connect", cmd), FALSE, FALSE, 0);
            line(c, tile("\xef\x8a\x94", on ? "#3D9BFF" : "#6B6B70", on ? "#0A6CFF" : "#4A4A4F", 26), f[2],
                 on ? "Connected" : "Not connected", ctl);
            g_free(cmd);
            n++;
        }
        g_strfreev(f);
    }
    if (!n) row(c, "No paired devices", NULL);
    pair = push("Pair\xe2\x80\xa6");                    /* the Bluetooth menu scans and pairs */
    g_signal_connect(pair, "clicked", G_CALLBACK(bt_menu), NULL);
    row(c, "Pair a new device", pair);
    g_strfreev(l);
    g_free(out);
}

static void network_list(GtkWidget *page) {
    char *out = run_out("ip -j addr 2>/dev/null");
    JsonNode *n = json_from_string(out, NULL);
    GtkWidget *c = card(page, "Interfaces");
    guint i, j;
    for (i = 0; n && JSON_NODE_HOLDS_ARRAY(n) && i < json_array_get_length(json_node_get_array(n)); i++) {
        JsonObject *o = json_array_get_object_element(json_node_get_array(n), i);
        const char *name = json_object_get_string_member_with_default(o, "ifname", "");
        const char *state = json_object_get_string_member_with_default(o, "operstate", "");
        JsonArray *a = json_object_has_member(o, "addr_info") ? json_object_get_array_member(o, "addr_info") : NULL;
        const char *ip = "";
        int up = !strcmp(state, "UP");
        if (!strcmp(name, "lo")) continue;
        for (j = 0; a && j < json_array_get_length(a); j++) {
            JsonObject *x = json_array_get_object_element(a, j);
            if (!strcmp(json_object_get_string_member_with_default(x, "family", ""), "inet")) ip = json_object_get_string_member_with_default(x, "local", "");
        }
        line(c, tile("\xef\x82\xac", up ? "#4CD964" : "#6B6B70", up ? "#28A745" : "#4A4A4F", 26), name,
             up ? "Connected" : *ip ? "Active" : "Not connected", lab(ip, "value"));
    }
    if (n) json_node_unref(n);
    g_free(out);
}

static void sink_picked(GtkButton *b, gpointer u) {
    const char *argv[] = { "pactl", "set-default-sink", g_object_get_data(G_OBJECT(b), "sink"), NULL };
    (void)u;
    g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, NULL, NULL);
    refresh_in(150);
}

static void sinks(GtkWidget *page) {
    char *out = run_out("pactl -f json list sinks 2>/dev/null"), *def = run_out("pactl get-default-sink 2>/dev/null");
    JsonNode *n = json_from_string(out, NULL);
    GtkWidget *c;
    guint i;
    if (n && JSON_NODE_HOLDS_ARRAY(n) && json_array_get_length(json_node_get_array(n))) {
        c = card(page, "Output device");
        for (i = 0; i < json_array_get_length(json_node_get_array(n)); i++) {
            JsonObject *o = json_array_get_object_element(json_node_get_array(n), i);
            const char *name = json_object_get_string_member_with_default(o, "name", "");
            const char *desc = json_object_get_string_member_with_default(o, "description", name);
            GtkWidget *control;
            if (!strcmp(name, def)) control = lab("\xe2\x9c\x93", "value");
            else {
                control = push("Use");
                g_object_set_data_full(G_OBJECT(control), "sink", g_strdup(name), g_free);
                g_signal_connect(control, "clicked", G_CALLBACK(sink_picked), NULL);
            }
            row(c, desc, control);
        }
    }
    if (n) json_node_unref(n);
    g_free(def);
    g_free(out);
}

/* ---------------- avatar ---------------- */
static gboolean avatar_draw(GtkWidget *w, cairo_t *cr, gpointer sizep) {
    int s = GPOINTER_TO_INT(sizep);
    char *face = g_build_filename(g_get_home_dir(), ".face", NULL);
    GdkPixbuf *p = gdk_pixbuf_new_from_file_at_size(face, s * 3, s * 3, NULL);
    double y = (gtk_widget_get_allocated_height(w) - s) / 2.0;
    cairo_translate(cr, 0, y);
    if (p) { cover(cr, p, s, s, s / 2.0); g_object_unref(p); }
    else {
        char initial[8] = "";
        char *up = g_utf8_strup(g_get_user_name(), 1);
        g_strlcpy(initial, up, sizeof initial);
        cairo_arc(cr, s / 2.0, s / 2.0, s / 2.0, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.14);
        cairo_fill(cr);
        ink(cr, initial, UI_FONT, s * 0.45, 600, s / 2.0, s / 2.0, 0.95, 1);
        g_free(up);
    }
    g_free(face);
    return FALSE;
}
static GtkWidget *avatar(int s) { return canvas(s, s, G_CALLBACK(avatar_draw), GINT_TO_POINTER(s)); }

static const char *user_name(void) {
    const char *r = g_get_real_name();
    return r && *r && strcmp(r, "Unknown") ? r : g_get_user_name();
}

/* a centred picture, name and caption at the top of a page */
static void hero(GtkWidget *page, GtkWidget *picture, const char *name, const char *caption) {
    GtkWidget *a = lab(name, "big"), *b = lab(caption, "sub");
    gtk_widget_set_halign(picture, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(a, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(page), picture, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), a, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), b, FALSE, FALSE, 0);
}

static gboolean battery_draw(GtkWidget *w, cairo_t *cr, gpointer pct) {
    double width = gtk_widget_get_allocated_width(w), v = GPOINTER_TO_INT(pct) / 100.0;
    rrect(cr, 14, 4, width - 28, 12, 6);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.14);
    cairo_fill(cr);
    rrect(cr, 14, 4, MAX((width - 28) * v, 12), 12, 6);
    colour(cr, v < 0.2 ? "#FF453A" : "#30D158", 1);
    cairo_fill(cr);
    return FALSE;
}

static char *file_str(const char *path) {
    char *s = NULL;
    if (!g_file_get_contents(path, &s, NULL, NULL)) return g_strdup("");
    return g_strstrip(s);
}

/* ---------------- the pages ---------------- */
static void shell_line(GtkWidget *c, const char *name, const char *cmd) {
    char *s = run_out(cmd);
    info(c, name, *s ? s : "Unknown");
    g_free(s);
}

/* ---------------- Screen Time ---------------- */
static double st_hours[24], st_week[7], st_top;
static char st_wday[7][4];

static gboolean st_hours_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), mx = 60, bw, r, g, b;
    int i;
    (void)u;
    for (i = 0; i < 24; i++) mx = MAX(mx, st_hours[i]);
    mx = mx > 1800 ? 3600 : mx > 900 ? 1800 : 900;          /* the scale: 15 min, 30 min or a full hour */
    accent(&r, &g, &b);
    bw = (W - 16) / 24.0;
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    for (i = 0; i <= 2; i++) cairo_rectangle(cr, 8, 8 + (H - 32) * i / 2.0, W - 16, 1);
    cairo_fill(cr);
    for (i = 0; i < 24; i++) {
        double h = (H - 32) * MIN(st_hours[i], mx) / mx;
        if (h < 1) continue;
        rrect(cr, 8 + i * bw + 2, 8 + (H - 32) - h, bw - 4, h, MIN(3, h / 2));
        cairo_set_source_rgba(cr, r, g, b, 0.95);
        cairo_fill(cr);
    }
    for (i = 0; i < 24; i += 6) {
        char t[8];
        g_snprintf(t, sizeof t, "%02d:00", i);
        ink(cr, t, UI_FONT, 10.5, 500, 8 + i * bw + 2, H - 12, 0.5, 0);
    }
    ink(cr, mx == 3600 ? "60m" : mx == 1800 ? "30m" : "15m", UI_FONT, 10, 500, W - 30, 14, 0.45, 0);
    return FALSE;
}

static gboolean st_week_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), mx = 3600, bw, avg = 0, r, g, b;
    int i, n = 0;
    (void)u;
    for (i = 0; i < 7; i++) { mx = MAX(mx, st_week[i]); if (st_week[i] > 0) { avg += st_week[i]; n++; } }
    if (n) avg /= n;
    mx = ceil(mx / 3600) * 3600;
    accent(&r, &g, &b);
    bw = (W - 16) / 7.0;
    for (i = 0; i < 7; i++) {
        double h = (H - 46) * st_week[i] / mx;
        char *t = screentime_format(st_week[i]);
        if (h >= 1) {
            rrect(cr, 8 + i * bw + bw * 0.2, 22 + (H - 46) - h, bw * 0.6, h, MIN(5, h / 2));
            cairo_set_source_rgba(cr, r, g, b, i == 6 ? 0.95 : 0.55);
            cairo_fill(cr);
        }
        if (st_week[i] > 0) ink(cr, t, UI_FONT, 10, 600, 8 + i * bw + bw / 2, 22 + (H - 46) - h - 9, 0.75, 1);
        ink(cr, i == 6 ? "Today" : st_wday[i], UI_FONT, 10.5, i == 6 ? 700 : 500, 8 + i * bw + bw / 2, H - 12, i == 6 ? 0.9 : 0.5, 1);
        g_free(t);
    }
    if (avg > 0) {
        double y = 22 + (H - 46) - (H - 46) * avg / mx;
        static const double dash[] = { 4, 4 };
        cairo_set_source_rgba(cr, 0.19, 0.82, 0.35, 0.9);
        cairo_set_dash(cr, dash, 2, 0);
        cairo_set_line_width(cr, 1.5);
        cairo_move_to(cr, 8, y); cairo_line_to(cr, W - 8, y);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
        ink(cr, "avg", UI_FONT, 10, 700, W - 26, y - 8, 0.8, 0);
    }
    return FALSE;
}

static gboolean st_bar_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), f = st_top > 0 ? *(double *)u / st_top : 0, r, g, b;
    accent(&r, &g, &b);
    rrect(cr, 0, H / 2 - 3, W, 6, 3);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_fill(cr);
    if (f > 0) { rrect(cr, 0, H / 2 - 3, MAX(6, W * f), 6, 3); cairo_set_source_rgba(cr, r, g, b, 0.95); cairo_fill(cr); }
    return FALSE;
}

static void st_clear(GtkButton *b, gpointer u) { (void)b; (void)u; screentime_clear(); refresh_in(30); }

static void screentime_page(GtkWidget *page) {
    GPtrArray *apps = NULL;
    double today = screentime_day(0, &apps, st_hours), week = 0;
    char *t, *sub;
    int i, n = 0;
    GtkWidget *c, *chart, *h, *v, *big, *clr;
    for (i = 0; i < 7; i++) {
        GDateTime *now = g_date_time_new_now_local(), *d = g_date_time_add_days(now, -(6 - i));
        char *wd = g_date_time_format(d, "%a");
        g_strlcpy(st_wday[i], wd, sizeof st_wday[i]);
        g_free(wd);
        g_date_time_unref(d); g_date_time_unref(now);
        st_week[i] = i == 6 ? today : screentime_day(6 - i, NULL, NULL);
        if (st_week[i] > 0) { week += st_week[i]; n++; }
    }
    c = card(page, NULL);
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    cls(h, "line");
    gtk_box_pack_start(GTK_BOX(v), lab("Today", "sub"), FALSE, FALSE, 0);
    t = screentime_format(today);
    big = lab(t, NULL);
    g_free(t);
    {
        PangoAttrList *al = pango_attr_list_new();
        pango_attr_list_insert(al, pango_attr_scale_new(2.0));
        pango_attr_list_insert(al, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
        gtk_label_set_attributes(GTK_LABEL(big), al);
        pango_attr_list_unref(al);
    }
    gtk_box_pack_start(GTK_BOX(v), big, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(h), v, TRUE, TRUE, 0);
    t = screentime_format(n ? week / n : 0);
    sub = g_strdup_printf("Daily average %s", t);
    gtk_box_pack_end(GTK_BOX(h), lab(n > 1 ? sub : "", "sub"), FALSE, FALSE, 0);
    g_free(t); g_free(sub);
    gtk_box_pack_start(GTK_BOX(c), h, FALSE, FALSE, 0);
    chart = canvas(-1, 130, G_CALLBACK(st_hours_draw), NULL);
    gtk_widget_set_margin_start(chart, 8); gtk_widget_set_margin_end(chart, 8); gtk_widget_set_margin_bottom(chart, 8);
    gtk_box_pack_start(GTK_BOX(c), chart, FALSE, FALSE, 0);

    c = card(page, "Last 7 Days");
    chart = canvas(-1, 150, G_CALLBACK(st_week_draw), NULL);
    gtk_widget_set_margin_start(chart, 8); gtk_widget_set_margin_end(chart, 8); gtk_widget_set_margin_top(chart, 8); gtk_widget_set_margin_bottom(chart, 8);
    gtk_box_pack_start(GTK_BOX(c), chart, FALSE, FALSE, 0);

    c = card(page, "Most Used Today");
    st_top = apps->len ? ((StUse *)apps->pdata[0])->secs : 0;
    for (i = 0; i < (int)apps->len && i < 12; i++) {
        StUse *u = apps->pdata[i];
        GDesktopAppInfo *a = screentime_app(u->cls);
        double *secs = g_new(double, 1);
        GtkWidget *bar;
        *secs = u->secs;
        t = screentime_format(u->secs);
        bar = canvas(170, 20, G_CALLBACK(st_bar_draw), secs);
        g_object_set_data_full(G_OBJECT(bar), "secs", secs, g_free);
        line(c, app_icon(a ? G_APP_INFO(a) : NULL, 28), a ? g_app_info_get_name(G_APP_INFO(a)) : u->cls, t, bar);
        g_free(t);
        if (a) g_object_unref(a);
    }
    if (!apps->len) line(c, NULL, "Nothing yet today", "Apps appear here once used for a minute or so", NULL);
    g_ptr_array_unref(apps);

    c = card(page, NULL);
    line(c, NULL, "Screen Time", "Counts the app in front while you use the computer. Kept on this computer for 60 days.", sw("screentime.enabled", 1));
    clr = push("Delete History");
    g_signal_connect(clr, "clicked", G_CALLBACK(st_clear), NULL);
    row(c, "History", clr);
}

static void build(const char *id, GtkWidget *page) {
    GtkWidget *c;
    if (!strcmp(id, "wifi")) {
        static const char *const w[] = { "nmcli radio wifi on", "nmcli radio wifi off" };
        c = card(page, NULL);
        line(c, tile("\xef\x87\xab", "#3D9BFF", "#0A6CFF", 30), "Wi-Fi", "Join networks and see what is nearby",
             sys_sw("[ \"$(nmcli radio wifi)\" = enabled ] && echo 1", w));
        wifi_list(page);
        c = card(page, NULL);
        row(c, "Saved networks", button("Edit\xe2\x80\xa6", "kitty --class nmtui -e nmtui"));
    } else if (!strcmp(id, "bluetooth")) {
        static const char *const b[] = { "bluetoothctl power on", "bluetoothctl power off" };
        c = card(page, NULL);
        line(c, tile("\xef\x8a\x94", "#3D9BFF", "#0A6CFF", 30), "Bluetooth", "Headphones, mice, keyboards and more",
             sys_sw(BT_THERE " && timeout 2 bluetoothctl show | grep -q 'Powered: yes' && echo 1", b));
        bt_list(page);
    } else if (!strcmp(id, "network")) {
        network_list(page);
    } else if (!strcmp(id, "general")) {
        static const char *const keys[][2] = {
            { "Spotlight", "Super + Space" }, { "Clipboard history", "Super + V" }, { "Emoji", "Super + ." },
            { "Control Center", "Super + N" }, { "Lock", "Super + L" }, { "Float window", "Super + Shift + V" },
            { "Switch apps", "Alt + Tab, or the overview key" }, { "Wallpaper picker", "Ctrl + Alt + W" }, { "Screenshot", "Print" } };
        guint i;
        c = card(page, "Shell");
        line(c, NULL, "Dock", "Show the Dock at the bottom of the screen", sw("dock.enabled", 1));
        line(c, NULL, "Desktop widgets", "Clock, calendar, player and pictures", sw("widgets.enabled", 1));
        line(c, NULL, "Desktop icons", "Files from your Desktop folder", sw("desktop.icons", 0));
        line(c, NULL, "Restart the shell", "Reloads the menu bar, Dock and widgets",
             button("Restart", "setsid -f ~/.config/macshell/hypr/shell.sh restart"));
        c = card(page, "Keyboard shortcuts");
        line(c, NULL, "All keyboard shortcuts", "Super + /, read from your Hyprland config", button("Show", "glassd keys"));
        for (i = 0; i < G_N_ELEMENTS(keys); i++) info(c, keys[i][0], keys[i][1]);
        {
            static const char *const web[] = { "x-scheme-handler/https", "x-scheme-handler/http", "text/html", NULL };
            static const char *const dirs[] = { "inode/directory", NULL };
            static const char *const mail[] = { "x-scheme-handler/mailto", NULL };
            static const char *const pdf[] = { "application/pdf", NULL };
            static const char *const pics[] = { "image/png", "image/jpeg", "image/webp", "image/gif", NULL };
            static const char *const video[] = { "video/mp4", "video/x-matroska", "video/webm", NULL };
            c = card(page, "Default apps");
            row(c, "Web browser", default_app(web));
            row(c, "Files", default_app(dirs));
            row(c, "Email", default_app(mail));
            row(c, "PDF documents", default_app(pdf));
            row(c, "Pictures", default_app(pics));
            row(c, "Videos", default_app(video));
        }
        login_items(page);
    } else if (!strcmp(id, "appearance")) {
        static const char *const colours[] = { "#0a84ff", "#bf5af2", "#ff375f", "#ff453a", "#ff9f0a", "#ffd60a", "#32d74b", "#8e8e93" };
        GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        guint i;
        for (i = 0; i < G_N_ELEMENTS(colours); i++) {
            GtkWidget *d = canvas(26, 26, G_CALLBACK(dot_draw), (gpointer)colours[i]);
            gtk_widget_add_events(d, GDK_BUTTON_PRESS_MASK);
            g_signal_connect(d, "button-press-event", G_CALLBACK(dot_press), (gpointer)colours[i]);
            gtk_box_pack_start(GTK_BOX(h), d, FALSE, FALSE, 0);
        }
        c = card(page, NULL);
        line(c, NULL, "Accent color", "Highlights and selections", h);
        c = card(page, NULL);
        line(c, NULL, "Liquid Glass", "Glass look, strength, tint and blur", button("Open", "glassd settings glass"));
    } else if (!strcmp(id, "glass")) {
        GtkWidget *s;
        int on = cfg_bool("glass.liquid", 1);
        c = card(page, NULL);
        glass_prev = canvas(-1, 130, G_CALLBACK(glass_prev_draw), NULL);
        g_object_add_weak_pointer(G_OBJECT(glass_prev), (gpointer *)&glass_prev);
        gtk_widget_set_margin_start(glass_prev, 10); gtk_widget_set_margin_end(glass_prev, 10);
        gtk_widget_set_margin_top(glass_prev, 10); gtk_widget_set_margin_bottom(glass_prev, 10);
        gtk_box_pack_start(GTK_BOX(c), glass_prev, FALSE, FALSE, 0);
        c = card(page, NULL);
        line(c, tile("\xef\x81\x83", "#64D2FF", "#0A84FF", 30), "Liquid Glass",
             on ? "Lensed edges that catch the light, clear glass and refraction" : "Off: plain frosted, see-through glass", sw("glass.liquid", 1));
        s = sl("glass.strength", 0.0, 1.0, 0.05, 0.6);
        gtk_widget_set_sensitive(s, on);
        line(c, NULL, "Strength", "How thick the glass looks and how much it bends", s);
        c = card(page, "Transparency");
        row(c, "Tint of Dock and widgets", sl("glass.tint", 0.3, 2.0, 0.05, 1.0));
        row(c, "Menu bar tint", sl("bar.tint", 0.05, 0.7, 0.01, 0.22));
        row(c, "Blur radius", sl("glass.blur", 1, 10, 1, 6));
        note(page, "Dock, widgets, menus and panels follow these settings right away. The lens that bends what is behind the glass is drawn by Hyprland and shows on full-size glass such as windows and the menu bar.");
    } else if (!strcmp(id, "wallpaper")) {
        JsonNode *ms = load_json(".config/macbar/settings.json"), *ws = load_json(".config/macshell/wallstudio.json");
        JsonObject *mo = ms && JSON_NODE_HOLDS_OBJECT(ms) ? json_node_get_object(ms) : NULL;
        JsonObject *wo = ws && JSON_NODE_HOLDS_OBJECT(ws) ? json_node_get_object(ws) : NULL;
        const char *wd = mo ? json_object_get_string_member_with_default(mo, "wallpaperDir", "") : "";
        char *dir = !*wd ? g_build_filename(g_get_home_dir(), "Pictures/Wallpapers", NULL)
                    : *wd == '~' ? g_build_filename(g_get_home_dir(), wd + 1, NULL) : g_strdup(wd);
        char *mp = g_build_filename(g_get_home_dir(), ".local/bin/mshellpaper", NULL);
        g_free(current_wall);
        current_wall = g_strdup(mo && *json_object_get_string_member_with_default(mo, "wallpaperVideo", "") ? ""
                                : mo ? json_object_get_string_member_with_default(mo, "wallpaperPath", "") : "");
        if (!*current_wall) { g_free(current_wall); char *q = g_strdup_printf("%s query 2>/dev/null | sed -n 's/.*image: //p' | head -n1", wall_tool());
                                current_wall = run_out(q); g_free(q); }
        if (g_file_test(mp, G_FILE_TEST_IS_EXECUTABLE)) {
            GtkWidget *every;
            int m = wo ? json_object_get_int_member_with_default(wo, "rotateMin", 0) : 0;
            c = card(page, NULL);
            line(c, tile("\xef\x80\xbe", "#5AC8FA", "#007AFF", 30), "MshellPaper", "Full-screen picker with downloads and effects",
                 button("Open", "~/.local/bin/mshellpaper toggle"));
            line(c, NULL, "Discover", "Download new wallpapers", button("Browse", "~/.local/bin/mshellpaper discover"));
            c = card(page, "Change picture");
            every = push(wp_every_name(m));
            g_object_set_data(G_OBJECT(every), "min", GINT_TO_POINTER(m));
            g_signal_connect(every, "clicked", G_CALLBACK(wp_cycle), NULL);
            line(c, NULL, "Automatically", "A new picture from your folder", every);
            line(c, NULL, "Match the time of day", "Bright pictures by day, dark ones at night",
                 toggle(wo && json_object_get_boolean_member_with_default(wo, "timeAware", FALSE), wp_toggled, (gpointer)"timeAware"));
            line(c, NULL, "Shuffle at login", NULL,
                 toggle(wo && json_object_get_boolean_member_with_default(wo, "onLogin", FALSE), wp_toggled, (gpointer)"onLogin"));
            line(c, NULL, "Accent follows wallpaper", "Menu bar, Dock and widgets take the picture's colour",
                 toggle(wo && json_object_get_boolean_member_with_default(wo, "tintShell", FALSE), wp_toggled, (gpointer)"tintShell"));
        }
        if (ms) json_node_unref(ms);
        if (ws) json_node_unref(ws);
        thumb_grid = gtk_grid_new();
        gtk_grid_set_row_spacing(GTK_GRID(thumb_grid), 10);
        gtk_grid_set_column_spacing(GTK_GRID(thumb_grid), 10);
        gtk_widget_set_halign(thumb_grid, GTK_ALIGN_CENTER);
        gtk_widget_set_margin_top(thumb_grid, 6);
        gtk_box_pack_start(GTK_BOX(page), thumb_grid, FALSE, FALSE, 0);
        note(page, "Pictures in your wallpaper folder. Click one to use it.");
        thumb_n = 0;
        scan(dir, 2);
        thumb_source = g_idle_add(next_thumb, NULL);
        g_free(dir);
        g_free(mp);
    } else if (!strcmp(id, "displays")) {
        static const char *const sv[] = { "off", "sun", "custom", NULL }, *const sn[] = { "Off", "Sunset to Sunrise", "Custom", NULL };
        static const Choice sched = { "nightshift.schedule", "off", sv, sn, 0 };
        JsonNode *m = hypr_json("j/monitors");
        guint i;
        c = card(page, NULL);
        row(c, "Brightness", sys_scale("brightnessctl -m -c backlight | cut -d, -f4 | tr -d %", "brightnessctl -q -c backlight set %d%%", 2));
        c = card(page, "Night Shift");
        line(c, NULL, "Night Shift", "Warmer colours, easier on the eyes at night", toggle(nightshift_on(), ns_toggled, NULL));
        line(c, NULL, "Schedule", !strcmp(cfg_str("nightshift.schedule", "off"), "sun") && cfg_num("location.lat", 999) > 900
             ? "Turn on the weather widget once so it can find your place; until then 19:00 to 07:00" : NULL, choice(&sched));
        if (!strcmp(cfg_str("nightshift.schedule", "off"), "custom")) {
            row(c, "From", time_entry("nightshift.from", "22:00"));
            row(c, "To", time_entry("nightshift.to", "07:00"));
        } else if (!strcmp(cfg_str("nightshift.schedule", "off"), "sun")) {
            double f, t;
            char *v;
            nightshift_window(&f, &t);
            v = g_strdup_printf("%02d:%02d to %02d:%02d", (int)f, (int)(fmod(f, 1) * 60), (int)t, (int)(fmod(t, 1) * 60));
            info(c, "Tonight", v);
            g_free(v);
        }
        row(c, "Warmth", sl("nightshift.temp", 2500, 6000, 100, 4000));
        c = card(page, "Screens");
        for (i = 0; m && JSON_NODE_HOLDS_ARRAY(m) && i < json_array_get_length(json_node_get_array(m)); i++) {
            JsonObject *o = json_array_get_object_element(json_node_get_array(m), i);
            char *v = g_strdup_printf("%d \xc3\x97 %d at %.0f Hz, scale %.2g", (int)json_object_get_int_member_with_default(o, "width", 0),
                                      (int)json_object_get_int_member_with_default(o, "height", 0),
                                      json_object_get_double_member_with_default(o, "refreshRate", 0),
                                      json_object_get_double_member_with_default(o, "scale", 1));
            line(c, tile("\xef\x84\x88", "#6B6B70", "#4A4A4F", 26), json_object_get_string_member_with_default(o, "name", ""), v, NULL);
            g_free(v);
        }
        if (m) json_node_unref(m);
    } else if (!strcmp(id, "battery")) {
        char *pct = file_str("/sys/class/power_supply/BAT0/capacity"), *st = file_str("/sys/class/power_supply/BAT0/status");
        char *full = file_str("/sys/class/power_supply/BAT0/charge_full"), *design = file_str("/sys/class/power_supply/BAT0/charge_full_design");
        if (!*full) { g_free(full); g_free(design); full = file_str("/sys/class/power_supply/BAT0/energy_full"); design = file_str("/sys/class/power_supply/BAT0/energy_full_design"); }
        if (*pct) {
            char *big = g_strdup_printf("%s%%", pct);
            c = card(page, NULL);
            line(c, tile("\xef\x83\xa7", "#4CD964", "#28A745", 30), big, st, NULL);
            {
                GtkWidget *bar = canvas(-1, 24, G_CALLBACK(battery_draw), GINT_TO_POINTER(atoi(pct)));
                gtk_box_pack_start(GTK_BOX(c), bar, FALSE, FALSE, 0);
            }
            if (atof(design) > 0) {
                char *h = g_strdup_printf("%.0f%% of its original capacity", MIN(100.0, atof(full) / atof(design) * 100));
                c = card(page, NULL);
                info(c, "Health", h);
                g_free(h);
            }
            g_free(big);
        } else note(page, "No battery found.");
        c = card(page, "Energy");
        line(c, tile("\xef\x89\x83", "#FFD60A", "#FF9F0A", 26), "Low Power Mode", "Uses the power-saver profile", toggle(power_low_get(), low_toggled, NULL));
        line(c, NULL, "Turn on Low Power Mode at 20%", "And off again when you plug in", sw("power.autoLow", 1));
        c = card(page, "Alerts");
        row(c, "Sound when the charger is connected", sw("power.sounds", 1));
        row(c, "Tell me when fully charged", sw("power.fullAlert", 1));
        line(c, NULL, "Bluetooth accessories", "Tell me when headphones, a mouse or a keyboard drop to 20 %", sw("power.accessories", 1));
        row(c, "Percentage in the menu bar", sw("bar.percent", 1));
        g_free(pct); g_free(st); g_free(full); g_free(design);
    } else if (!strcmp(id, "dock")) {
        c = card(page, "Dock");
        row(c, "Size", sl("dock.iconSize", 32, 80, 1, 49));
        row(c, "Magnification", sw("dock.magnify", 1));
        row(c, "Magnification amount", sl("dock.magnification", 1.1, 2.0, 0.05, 1.5));
        row(c, "Spacing", sl("dock.spacing", 0, 16, 1, 6));
        row(c, "Distance from the edge", sl("dock.margin", 0, 24, 1, 5));
        line(c, NULL, "Automatically hide", "When a window needs the space", sw("dock.autohide", 1));
        line(c, NULL, "Minimise animation", "Windows fly into their Dock icon (Super + Alt + M, or Hide in the Dock menu)", sw("minimize.anim", 1));
        line(c, NULL, "Downloads stack", "Your newest downloads, next to the Trash", sw("dock.downloads", 1));
        {
            static const char *const v[] = { "none", "overview", "desktop", "nc", "cc", "spotlight", "apps", "lock", "screensaver", "sleep", NULL };
            static const char *const n[] = { "\xe2\x80\x94", "Mission Control", "Desktop", "Notification Center", "Control Center", "Spotlight",
                                             "Applications", "Lock Screen", "Turn Display Off", "Sleep", NULL };
            static const Choice ch[4] = { { "corners.tl", "none", v, n, 0 }, { "corners.tr", "none", v, n, 0 },
                                          { "corners.bl", "overview", v, n, 0 }, { "corners.br", "desktop", v, n, 0 } };
            c = card(page, "Hot Corners");
            row(c, "Top left", choice(&ch[0]));
            row(c, "Top right", choice(&ch[1]));
            row(c, "Bottom left", choice(&ch[2]));
            row(c, "Bottom right", choice(&ch[3]));
            c = card(page, "Mission Control");
            line(c, NULL, "Mission Control", "Super + Tab, or swipe up with three fingers", button("Open", "glassd overview"));
            line(c, NULL, "Show Desktop", "Super + Ctrl + D, or a hot corner", button("Show", "glassd desktop"));
        }
    } else if (!strcmp(id, "menubar")) {
        c = card(page, "Clock");
        row(c, "24-hour time", sw("bar.clock24", 1));
        row(c, "Show date", sw("bar.date", 1));
        row(c, "Show seconds", sw("bar.seconds", 0));
        c = card(page, "Status items");
        row(c, "Battery percentage", sw("bar.percent", 1));
        line(c, NULL, "Camera and microphone dots", "Green while an app uses the camera, orange while one records from a microphone", sw("privacy.dots", 1));
    } else if (!strcmp(id, "screentime")) {
        screentime_page(page);
    } else if (!strcmp(id, "widgets")) {
        widgets_page(page);
    } else if (!strcmp(id, "notifications")) {
        c = card(page, NULL);
        line(c, NULL, "Do Not Disturb", "Silence banners; they still collect in Notification Center", toggle(notify_dnd_get(), dnd_toggled, NULL));
        if (focus_reason()) info(c, "Quiet now", !strcmp(focus_reason(), "Scheduled") ? "Scheduled Do Not Disturb" : "An app is full screen");
        row(c, "Banner time (seconds)", sl("notify.seconds", 2, 20, 1, 6));
        row(c, "Play a sound", sw("notify.sound", 1));
        line(c, NULL, "Widgets in Notification Center", "Batteries, and the weather once it knows your place", sw("nc.widgets", 1));
        row(c, "Try it", button("Send test", "notify-send -a Settings -A ok=OK 'Settings' 'This is a test notification'"));
        {
            char **v = g_strsplit(cfg_str("notify.muted", ""), ",", -1);
            int i, any = 0;
            c = card(page, "Turn on automatically");
            line(c, NULL, "When an app is full screen", "Videos, games and presentations go uninterrupted", sw("notify.dndFullscreen", 1));
            line(c, NULL, "Every day", "Do Not Disturb between the times below", sw("notify.dndSchedule", 0));
            if (cfg_bool("notify.dndSchedule", 0)) {
                row(c, "From", time_entry("notify.dndFrom", "22:00"));
                row(c, "To", time_entry("notify.dndTo", "07:00"));
            }
            c = card(page, "Muted apps");
            for (i = 0; v[i]; i++) {
                GtkWidget *b;
                if (!*v[i]) continue;
                b = push("Unmute");
                gtk_widget_set_name(b, v[i]);
                g_signal_connect(b, "clicked", G_CALLBACK(unmute_clicked), NULL);
                row(c, v[i], b);
                any = 1;
            }
            if (!any) info(c, "None", "Right-click an app in Notification Center to mute it");
            g_strfreev(v);
        }
    } else if (!strcmp(id, "sound")) {
        static const char *const m[] = { "wpctl set-mute @DEFAULT_AUDIO_SINK@ 1", "wpctl set-mute @DEFAULT_AUDIO_SINK@ 0" };
        static const char *const mi[] = { "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ 1", "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ 0" };
        c = card(page, "Output");
        row(c, "Volume", sys_scale("wpctl get-volume @DEFAULT_AUDIO_SINK@ | awk '{print $2*100}'", "wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%%", 0));
        row(c, "Mute", sys_sw("wpctl get-volume @DEFAULT_AUDIO_SINK@ | grep -q MUTED && echo 1", m));
        sinks(page);
        c = card(page, "Input");
        row(c, "Microphone level", sys_scale("wpctl get-volume @DEFAULT_AUDIO_SOURCE@ | awk '{print $2*100}'", "wpctl set-volume @DEFAULT_AUDIO_SOURCE@ %d%%", 0));
        row(c, "Mute microphone", sys_sw("wpctl get-volume @DEFAULT_AUDIO_SOURCE@ | grep -q MUTED && echo 1", mi));
    } else if (!strcmp(id, "focus")) {
        static const char *const awake[] = { "setsid -f systemd-inhibit --what=idle --who=glassd --why=KeepAwake sleep infinity",
                                             "pkill -f '^systemd-inhibit --what=idle --who=glassd'" };
        c = card(page, NULL);
        line(c, tile("\xef\x86\x86", "#7D7AFF", "#5856D6", 30), "Do Not Disturb", "Silence notification banners", toggle(notify_dnd_get(), dnd_toggled, NULL));
        line(c, tile("\xef\x83\xb4", "#FF9F0A", "#FF7A00", 30), "Keep awake", "Stop the screen from sleeping when idle",
             sys_sw("pgrep -f '^systemd-inhibit --what=idle --who=glassd' >/dev/null && echo 1", awake));
    } else if (!strcmp(id, "screenshots")) {
        static const char *const tv[] = { "0", "5", "10", NULL }, *const tn[] = { "None", "5 seconds", "10 seconds", NULL };
        static const Choice timer = { "shot.timer", "0", tv, tn, 1 };
        c = card(page, NULL);
        line(c, tile("\xef\x80\xb0", "#8E8E93", "#636366", 30), "Screenshot toolbar", "Super + Alt + 5 \xc2\xb7 Ctrl + Shift + Overview key", button("Open", "glassd shot menu"));
        info(c, "Whole screen", "Super + Alt + 3");
        info(c, "Selection", "Super + Alt + 4 \xc2\xb7 Print");
        info(c, "Window", "Super + Alt + 6");
        c = card(page, "Options");
        line(c, NULL, "Save to the Screenshots folder", "Off: copy to the clipboard only", sw("shot.save", 1));
        row(c, "Timer", choice(&timer));
        row(c, "Show floating thumbnail", sw("shot.thumbnail", 1));
        row(c, "Show mouse pointer", sw("shot.cursor", 0));
        row(c, "Shutter sound", sw("shot.sound", 1));
        row(c, "Record the microphone", sw("shot.audio", 0));
        row(c, "Folder", button("Open", "xdg-open \"$(xdg-user-dir PICTURES)/Screenshots\" 2>/dev/null || xdg-open ~/Pictures"));
    } else if (!strcmp(id, "lockscreen")) {
        c = card(page, NULL);
        static const char *const mv[] = { "0", "1", "2", "5", "10", "20", "30", "60", NULL };
        static const char *const mn[] = { "Never", "For 1 minute", "For 2 minutes", "For 5 minutes", "For 10 minutes", "For 20 minutes", "For 30 minutes", "For 1 hour", NULL };
        static const char *const lv[] = { "-1", "0", "5", "60", "300", "900", "3600", NULL };
        static const char *const ln[] = { "Never", "Immediately", "After 5 seconds", "After 1 minute", "After 5 minutes", "After 15 minutes", "After 1 hour", NULL };
        static const Choice bat = { "idle.battery", "0", mv, mn, 1 }, ac = { "idle.ac", "0", mv, mn, 1 }, lk = { "idle.lock", "-1", lv, ln, 1 };
        line(c, tile("\xef\x80\xa3", "#6B6B70", "#4A4A4F", 30), "Lock the screen", "Also Super + L", button("Lock now", "~/.config/macshell/hypr/shell.sh lock"));
        c = card(page, NULL);
        line(c, NULL, "Turn display off on battery when inactive", NULL, choice(&bat));
        line(c, NULL, "Turn display off on power adapter when inactive", NULL, choice(&ac));
        line(c, NULL, "Require password after the display is turned off", cfg_num("idle.battery", 0) <= 0 && cfg_num("idle.ac", 0) <= 0
             ? "Takes effect once the display turns off by itself" : NULL, choice(&lk));
    } else if (!strcmp(id, "users")) {
        hero(page, avatar(92), user_name(), "Local Account");
        c = card(page, NULL);
        line(c, NULL, "Picture", "Shown here and in the sidebar",
             action("Choose\xe2\x80\xa6", "f=$(zenity --file-selection --title='Choose a picture' --file-filter='Pictures | *.png *.jpg *.jpeg') && cp -- \"$f\" \"$HOME/.face\""));
        info(c, "User name", g_get_user_name());
        info(c, "Computer name", g_get_host_name());
        info(c, "Home folder", g_get_home_dir());
    } else if (!strcmp(id, "keyboard")) {
        c = card(page, NULL);
        row(c, "Key repeat rate", sl("input.rate", 10, 60, 1, 25));
        row(c, "Delay until repeat (ms)", sl("input.delay", 150, 900, 10, 600));
        input_sources_card(page);
    } else if (!strcmp(id, "mouse")) {
        c = card(page, NULL);
        line(c, NULL, "Tracking speed", "Also applies to the trackpad", sl("input.sensitivity", -1, 1, 0.05, 0));
    } else if (!strcmp(id, "trackpad")) {
        c = card(page, NULL);
        row(c, "Tap to click", sw("input.tap", 1));
        row(c, "Natural scrolling", sw("input.natural", 0));
        row(c, "Ignore while typing", sw("input.dwt", 1));
        row(c, "Scroll speed", sl("input.scroll", 0.2, 2.0, 0.05, 1.0));
    } else if (!strcmp(id, "about")) {
        char *model = file_str("/sys/class/dmi/id/product_name"), *os = run_out(". /etc/os-release; echo \"$PRETTY_NAME\"");
        GdkPixbuf *logo = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), "distributor-logo-archlinux", 88, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        if (!logo) logo = gdk_pixbuf_new_from_file_at_size("/usr/share/pixmaps/archlinux-logo.svg", 88, 88, NULL);
        hero(page, logo ? gtk_image_new_from_pixbuf(logo) : tile("\xef\x84\x89", "#6B6B70", "#4A4A4F", 88), *model ? model : g_get_host_name(), os);
        g_clear_object(&logo);
        c = card(page, NULL);
        shell_line(c, "Processor", "awk -F': ' '/^model name/{print $2; exit}' /proc/cpuinfo | sed 's/(R)//g; s/(TM)//g; s/CPU //'");
        shell_line(c, "Memory", "awk '/MemTotal/{printf \"%.1f GB\", $2/1048576}' /proc/meminfo");
        storage_line(c);
        shell_line(c, "Kernel", "uname -r");
        shell_line(c, "Memory used by the shell", "for p in $(pgrep -x waybar; pgrep -x glassd); do awk '/^VmRSS/{print $2}' /proc/$p/status; done | awk '{s+=$1} END{printf \"%.0f MB\", s/1024}'");
        c = card(page, NULL);
        line(c, NULL, "Back to MacShell", "~/.config/macshell/install.sh --deactivate", NULL);
        g_free(model);
        g_free(os);
    }
}

static void show_pane(int i) {
    GtkWidget *page;
    GtkWidget *old = gtk_bin_get_child(GTK_BIN(page_scroll));
    double keep = i == cur ? gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(page_scroll))) : 0;
    thumbs_stop();
    cur = i;
    if (old) gtk_widget_destroy(old);                 /* rebuilt each time: values stay fresh */
    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(page, 22);
    gtk_widget_set_margin_end(page, 22);
    gtk_widget_set_margin_top(page, 58);
    gtk_widget_set_margin_bottom(page, 22);
    build(panes[i].id, page);
    gtk_container_add(GTK_CONTAINER(page_scroll), page);
    gtk_widget_show_all(page);
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(page_scroll)), keep);
    gtk_widget_queue_draw(header);
    gtk_widget_queue_draw(account);
}

/* ---------------- sidebar, toolbar, window ---------------- */
static int row_pane(GtkListBoxRow *r) { return GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "pane")); }

static void select_row(int i) {
    gtk_list_box_select_row(GTK_LIST_BOX(side), gtk_list_box_get_row_at_index(GTK_LIST_BOX(side), i));
}

static void go(int i, int remember) {
    if (i == cur) return;
    if (remember && cur >= 0) {
        if (nback == (int)G_N_ELEMENTS(back_st)) { memmove(back_st, back_st + 1, sizeof back_st - sizeof back_st[0]); nback--; }
        back_st[nback++] = cur;
        nfwd = 0;
    }
    if (refresh_timer) { g_source_remove(refresh_timer); refresh_timer = 0; }
    show_pane(i);
    select_row(i);
    if (!strcmp(panes[i].id, "wifi")) {                  /* the list above is the cached scan: look again, then redraw */
        run("nmcli device wifi rescan");
        refresh_in(3500);
    }
}

static void row_selected(GtkListBox *b, GtkListBoxRow *r, gpointer u) { (void)b; (void)u; if (r) go(row_pane(r), 1); }

static gboolean row_matches(GtkListBoxRow *r, gpointer u) {
    const Pane *p = &panes[row_pane(r)];
    char *hay = g_strconcat(p->name, " ", p->keys, NULL), *h = g_utf8_casefold(hay, -1), *q = g_utf8_casefold(query, -1);
    gboolean ok = !*q || strstr(h, q) != NULL;
    (void)u;
    g_free(hay); g_free(h); g_free(q);
    return ok;
}

/* a gap between sidebar sections */
static void row_header(GtkListBoxRow *r, GtkListBoxRow *before, gpointer u) {
    int gap = before && panes[row_pane(before)].sec != panes[row_pane(r)].sec;
    GtkWidget *h = NULL;
    (void)u;
    if (gap) { h = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0); gtk_widget_set_size_request(h, -1, 12); gtk_widget_show(h); }
    gtk_list_box_row_set_header(r, h);
}

static void searched(GtkEditable *e, gpointer u) {
    (void)u;
    query = gtk_entry_get_text(GTK_ENTRY(e));
    gtk_list_box_invalidate_filter(GTK_LIST_BOX(side));
    gtk_list_box_invalidate_headers(GTK_LIST_BOX(side));
    gtk_widget_set_visible(account, !*query);
}

static void search_enter(GtkEntry *e, gpointer u) {
    int i;
    (void)e; (void)u;
    for (i = 0; i < NP; i++)
        if (row_matches(gtk_list_box_get_row_at_index(GTK_LIST_BOX(side), i), NULL)) { go(i, 1); break; }
}

static gboolean account_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double width = gtk_widget_get_allocated_width(w);
    (void)u;
    if (cur >= 0 && !strcmp(panes[cur].id, "users")) {
        GdkRGBA a;
        accent(&a.red, &a.green, &a.blue);
        rrect(cr, 0, 0, width, 52, 10);
        cairo_set_source_rgb(cr, a.red, a.green, a.blue);
        cairo_fill(cr);
    }
    cairo_save(cr);
    cairo_translate(cr, 6, 0);
    avatar_draw(w, cr, GINT_TO_POINTER(38));
    cairo_restore(cr);
    ink(cr, user_name(), UI_FONT, 13, 600, 52, 19, 1, 0);
    ink(cr, "Local Account", UI_FONT, 11, 400, 52, 35, 0.65, 0);
    return FALSE;
}

static gboolean account_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int i;
    (void)w; (void)e; (void)u;
    for (i = 0; i < NP; i++) if (!strcmp(panes[i].id, "users")) go(i, 1);
    return TRUE;
}

static gboolean lights_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    static const char *const c[] = { "#FF5F57", NULL, "#28C840" };
    int i, hover = gtk_widget_get_state_flags(w) & GTK_STATE_FLAG_PRELIGHT;
    (void)u;
    for (i = 0; i < 3; i++) {
        double x = 7 + i * 21;
        if (c[i]) colour(cr, c[i], 1);
        else cairo_set_source_rgba(cr, 1, 1, 1, 0.20);
        cairo_arc(cr, x, 7, 6.5, 0, 2 * G_PI);
        cairo_fill(cr);
        if (hover && c[i]) {
            cairo_set_source_rgba(cr, 0, 0, 0, 0.55);
            cairo_set_line_width(cr, 1.2);
            if (i == 0) { cairo_move_to(cr, x - 2.5, 4.5); cairo_line_to(cr, x + 2.5, 9.5); cairo_move_to(cr, x + 2.5, 4.5); cairo_line_to(cr, x - 2.5, 9.5); }
            else { cairo_move_to(cr, x - 3, 7); cairo_line_to(cr, x + 3, 7); cairo_move_to(cr, x, 4); cairo_line_to(cr, x, 10); }
            cairo_stroke(cr);
        }
    }
    return FALSE;
}
static gboolean lights_hover(GtkWidget *w, GdkEventCrossing *e, gpointer u) {
    (void)u;
    if (e->type == GDK_ENTER_NOTIFY) gtk_widget_set_state_flags(w, GTK_STATE_FLAG_PRELIGHT, FALSE);
    else gtk_widget_unset_state_flags(w, GTK_STATE_FLAG_PRELIGHT);
    gtk_widget_queue_draw(w);
    return FALSE;
}
static gboolean lights_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->x < 16) gtk_widget_destroy(win);
    else if (e->x >= 35) hy_maximize();
    return TRUE;
}

/* toolbar: the page fades out under it; < > pill and the page name */
static gboolean header_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double width = gtk_widget_get_allocated_width(w);
    cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, 0, 56);
    (void)u;
    cairo_pattern_add_color_stop_rgba(g, 0.00, 30 / 255.0, 30 / 255.0, 30 / 255.0, 1);
    cairo_pattern_add_color_stop_rgba(g, 0.72, 30 / 255.0, 30 / 255.0, 30 / 255.0, 0.94);
    cairo_pattern_add_color_stop_rgba(g, 1.00, 30 / 255.0, 30 / 255.0, 30 / 255.0, 0);
    cairo_rectangle(cr, 0, 1, width - 8, 55);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    rrect(cr, 10, 8, 66, 36, 18);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.08);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.16);
    cairo_set_line_width(cr, 0.8);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_source_rgba(cr, 1, 1, 1, nback ? 0.95 : 0.25);
    cairo_move_to(cr, 30, 20); cairo_line_to(cr, 24, 26); cairo_line_to(cr, 30, 32);
    cairo_stroke(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, nfwd ? 0.95 : 0.25);
    cairo_move_to(cr, 56, 20); cairo_line_to(cr, 62, 26); cairo_line_to(cr, 56, 32);
    cairo_stroke(cr);
    if (cur >= 0) ink(cr, panes[cur].name, UI_FONT, 15, 600, 90, 26, 1, 0);
    return FALSE;
}

static gboolean drag_window(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->button == 1 && e->type == GDK_BUTTON_PRESS)
        gtk_window_begin_move_drag(GTK_WINDOW(win), e->button, e->x_root, e->y_root, e->time);
    return TRUE;
}

static gboolean header_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    if (e->x >= 10 && e->x <= 76 && e->y >= 8 && e->y <= 44) {
        int to = -1;
        if (e->x < 43 && nback) { fwd_st[nfwd++] = cur; to = back_st[--nback]; }
        else if (e->x >= 43 && nfwd) { back_st[nback++] = cur; to = fwd_st[--nfwd]; }
        if (to >= 0) go(to, 0);
        return TRUE;
    }
    return drag_window(w, e, u);
}

static gboolean window_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w);
    (void)u;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_save(cr);
    rrect(cr, 0, 0, W, H, RADIUS);
    cairo_clip(cr);
    cairo_rectangle(cr, 0, 0, SIDEBAR, H);                       /* translucent: Hyprland blurs behind it */
    cairo_set_source_rgba(cr, 43 / 255.0, 43 / 255.0, 46 / 255.0, 0.68);
    cairo_fill(cr);
    cairo_rectangle(cr, SIDEBAR, 0, W - SIDEBAR, H);
    colour(cr, "#1E1E1E", 1);
    cairo_fill(cr);
    cairo_rectangle(cr, SIDEBAR, 0, 1, H);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.09);
    cairo_fill(cr);
    cairo_restore(cr);
    return FALSE;
}

/* the macOS window edge, over everything */
static gboolean edge_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w);
    (void)u;
    cairo_set_line_width(cr, 1);
    rrect(cr, 0.5, 0.5, W - 1, H - 1, RADIUS);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.30);
    cairo_stroke(cr);
    rrect(cr, 1.5, 1.5, W - 3, H - 3, RADIUS - 1);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.08);
    cairo_stroke(cr);
    return FALSE;
}

void settings_restyle(void) { if (win) { style(); gtk_widget_queue_draw(win); } }

static void closed(GtkWidget *w, gpointer u) {
    (void)w; (void)u;
    trim_later();
    thumbs_stop();
    if (refresh_timer) { g_source_remove(refresh_timer); refresh_timer = 0; }
    win = side = page_scroll = header = account = NULL;
    cur = -1;
    nback = nfwd = 0;
    query = "";
}

static gboolean key_press(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)u;
    if (e->keyval == GDK_KEY_Escape || (e->keyval == GDK_KEY_w && (e->state & GDK_CONTROL_MASK))) { gtk_widget_destroy(w); return TRUE; }
    return FALSE;
}

void settings_open(const char *pane) {
    GtkWidget *h, *left, *lights, *search, *scroll, *right, *grab;
    GdkVisual *v = gdk_screen_get_rgba_visual(gdk_screen_get_default());
    int i, at = 3;
    for (i = 0; pane && i < NP; i++) if (!strcmp(pane, panes[i].id)) at = i;
    if (win) {
        go(at, 1);
        gtk_window_present(GTK_WINDOW(win));
        return;
    }
    apply_css();
    style();
    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Settings");
    gtk_window_set_default_size(GTK_WINDOW(win), 780, 580);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    if (v) gtk_widget_set_visual(win, v);
    gtk_widget_set_app_paintable(win, TRUE);
    cls(win, "mac");
    g_signal_connect(win, "draw", G_CALLBACK(window_draw), NULL);
    g_signal_connect(win, "destroy", G_CALLBACK(closed), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key_press), NULL);

    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(left, SIDEBAR, -1);

    /* traffic lights in a strip that also drags the window */
    grab = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(grab), FALSE);
    g_signal_connect(grab, "button-press-event", G_CALLBACK(drag_window), NULL);
    lights = canvas(56, 14, G_CALLBACK(lights_draw), NULL);
    gtk_widget_set_halign(lights, GTK_ALIGN_START);
    gtk_widget_set_margin_start(lights, 17);
    gtk_widget_set_margin_top(lights, 16);
    gtk_widget_set_margin_bottom(lights, 20);
    gtk_widget_add_events(lights, GDK_BUTTON_PRESS_MASK | GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(lights, "button-press-event", G_CALLBACK(lights_press), NULL);
    g_signal_connect(lights, "enter-notify-event", G_CALLBACK(lights_hover), NULL);
    g_signal_connect(lights, "leave-notify-event", G_CALLBACK(lights_hover), NULL);
    gtk_container_add(GTK_CONTAINER(grab), lights);
    gtk_box_pack_start(GTK_BOX(left), grab, FALSE, FALSE, 0);

    search = gtk_entry_new();
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(search), GTK_ENTRY_ICON_PRIMARY, "system-search-symbolic");
    gtk_entry_set_placeholder_text(GTK_ENTRY(search), "Search");
    gtk_entry_set_width_chars(GTK_ENTRY(search), 10);
    gtk_widget_set_margin_start(search, 12);
    gtk_widget_set_margin_end(search, 12);
    gtk_widget_set_margin_bottom(search, 10);
    g_signal_connect(search, "changed", G_CALLBACK(searched), NULL);
    g_signal_connect(search, "activate", G_CALLBACK(search_enter), NULL);
    gtk_box_pack_start(GTK_BOX(left), search, FALSE, FALSE, 0);

    account = canvas(-1, 52, G_CALLBACK(account_draw), NULL);
    gtk_widget_set_margin_start(account, 10);
    gtk_widget_set_margin_end(account, 10);
    gtk_widget_set_margin_bottom(account, 8);
    gtk_widget_add_events(account, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(account, "button-press-event", G_CALLBACK(account_press), NULL);
    gtk_box_pack_start(GTK_BOX(left), account, FALSE, FALSE, 0);

    side = gtk_list_box_new();
    cls(side, "nav");
    gtk_widget_set_margin_start(side, 10);
    gtk_widget_set_margin_end(side, 10);
    gtk_widget_set_margin_bottom(side, 8);
    for (i = 0; i < NP; i++) {
        GtkWidget *r = gtk_list_box_row_new(), *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        g_object_set_data(G_OBJECT(r), "pane", GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(b), tile(panes[i].glyph, panes[i].c1, panes[i].c2, 24), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(b), lab(panes[i].name, NULL), TRUE, TRUE, 0);
        gtk_container_add(GTK_CONTAINER(r), b);
        gtk_list_box_insert(GTK_LIST_BOX(side), r, -1);
    }
    gtk_list_box_set_filter_func(GTK_LIST_BOX(side), row_matches, NULL, NULL);
    gtk_list_box_set_header_func(GTK_LIST_BOX(side), row_header, NULL, NULL);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), side);
    gtk_box_pack_start(GTK_BOX(left), scroll, TRUE, TRUE, 0);

    right = gtk_overlay_new();
    page_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(page_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(right), page_scroll);
    header = canvas(-1, 56, G_CALLBACK(header_draw), NULL);
    gtk_widget_set_valign(header, GTK_ALIGN_START);
    gtk_widget_add_events(header, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(header, "button-press-event", G_CALLBACK(header_press), NULL);
    gtk_overlay_add_overlay(GTK_OVERLAY(right), header);

    gtk_box_pack_start(GTK_BOX(h), left, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(h), right, TRUE, TRUE, 0);
    /* drawn after the children, not as a widget over them: a widget there takes every click */
    g_signal_connect_after(win, "draw", G_CALLBACK(edge_draw), NULL);
    gtk_container_add(GTK_CONTAINER(win), h);
    g_signal_connect(side, "row-selected", G_CALLBACK(row_selected), NULL);
    go(at, 0);                      /* before showing: the toolbar overlay needs a page to measure */
    gtk_widget_show_all(win);
    gtk_window_set_focus(GTK_WINDOW(win), NULL);
}
