/* "About This Computer", laid out like MacShell's About window. */
#include "common.h"

#define AW 280

typedef struct { const char *key, *label, *sub; } Row;
static const Row rows[] = {
    { "cpu", "Processor", "cpusub" }, { "gpu", "Graphics", NULL }, { "mem", "Memory", NULL },
    { "disk", "Storage", "disksub" }, { "kernel", "Kernel", NULL }, { "osver", NULL, NULL },
};

static GtkWidget *win;
static GHashTable *info;
static GdkPixbuf *logo;
static double more_y, site_y;

static const char *get(const char *k) { const char *v = k ? g_hash_table_lookup(info, k) : NULL; return v ? v : ""; }

/* the same facts MacShell shows: its own script when MacShell is installed */
static void gather(void) {
    char *script = g_build_filename(g_get_home_dir(), ".config/quickshell/MacShell/assets/about-info.sh", NULL), *cmd, *out, **l;
    static const char *const names[] = { NULL, "-logo", "", "distributor-logo", "start-here" };
    int i;
    cmd = g_file_test(script, G_FILE_TEST_EXISTS) ? g_strdup_printf("sh '%s'", script) : g_strdup(
        ". /etc/os-release; echo model=$(cat /sys/class/dmi/id/product_name 2>/dev/null); echo osname=$NAME; echo osver=Rolling; echo logo=$LOGO; "
        "echo kernel=$(uname -r); echo \"cpu=$(awk -F': ' '/^model name/{print $2; exit}' /proc/cpuinfo)\"; "
        "awk '/MemTotal/{printf \"mem=%.0f GB\\n\", $2/1048576}' /proc/meminfo; df -h / | awk 'NR==2{print \"disk=\"$2; print \"disksub=\"$4\" available\"}'");
    out = run_out(cmd);
    if (info) g_hash_table_destroy(info);
    info = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    l = g_strsplit(out, "\n", -1);
    for (i = 0; l[i]; i++) {
        char *eq = strchr(l[i], '=');
        if (eq) g_hash_table_insert(info, g_strndup(l[i], eq - l[i]), g_strdup(eq + 1));
    }
    g_clear_object(&logo);
    for (i = 0; i < (int)G_N_ELEMENTS(names) && !logo; i++) {
        char *n = i == 0 ? g_strdup(get("logo")) : i == 1 ? g_strconcat(get("osid"), "-logo", NULL) : i == 2 ? g_strdup(get("osid")) : g_strdup(names[i]);
        char *px = g_strdup_printf("/usr/share/pixmaps/%s.svg", n);
        if (*n) logo = gdk_pixbuf_new_from_file_at_size(px, 224, 224, NULL);
        if (*n && !logo) logo = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), n, 224, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        g_free(px);
        g_free(n);
    }
    g_strfreev(l);
    g_free(out);
    g_free(cmd);
    g_free(script);
}

/* wrapped text; returns its height. align: 0 left, 1 centred in w, 2 right-aligned in w */
static int para(cairo_t *cr, const char *s, double x, double y, double w, double size, int weight, double alpha, int align) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
    int h;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_font_description_set_weight(f, weight);
    pango_layout_set_font_description(l, f);
    pango_layout_set_width(l, w * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(l, align == 1 ? PANGO_ALIGN_CENTER : align == 2 ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
    pango_layout_set_text(l, s, -1);
    pango_layout_get_pixel_size(l, NULL, &h);
    alpha = MIN(1.0, alpha * 1.35);                       /* brighter than on a solid window */
    cairo_set_source_rgba(cr, 0, 0, 0, 0.35 * alpha);
    cairo_move_to(cr, x, y + 1);
    pango_cairo_show_layout(cr, l);
    cairo_set_source_rgba(cr, 0.97, 0.97, 0.98, alpha);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
    return h;
}

/* draws everything and returns the height used, so the window can be sized to fit */
static int paint(cairo_t *cr, int h) {
    static const double lights[3][3] = { { 1.0, 0.37, 0.34 }, { 1, 1, 1 }, { 1, 1, 1 } };
    double y = 40, x = 20, cw = AW - 40;
    char buf[160];
    guint i;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    glass(cr, 0, 0, AW, h, 18, 0.56);
    for (i = 0; i < 3; i++) {
        cairo_arc(cr, 20 + 21 * i, 20, 6.5, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, lights[i][0], lights[i][1], lights[i][2], i ? 0.14 : 1);
        cairo_fill(cr);
    }
    if (logo) {
        cairo_save(cr);
        cairo_translate(cr, (AW - 112) / 2.0, y + 3);
        cairo_scale(cr, 112.0 / gdk_pixbuf_get_width(logo), 112.0 / gdk_pixbuf_get_height(logo));
        gdk_cairo_set_source_pixbuf(cr, logo, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    y += 118 + 20;
    y += para(cr, "MacShell-LITE", x, y, cw, 24, 700, 1.0, 1) + 3;
    y += para(cr, get("sub"), x, y, cw, 12, 400, 0.38, 1) + 22;
    for (i = 0; i < G_N_ELEMENTS(rows); i++) {
        const char *v = get(rows[i].key), *label = rows[i].label ? rows[i].label : get("osname");
        char *value;
        double vh;
        if (!*v) continue;
        value = g_strdup(v);
        g_strdelimit(value, "|", '\n');
        para(cr, label, x, y, 96, 12, 600, 1.0, 2);
        vh = para(cr, value, x + 104, y, cw - 104, 12, 400, 1.0, 0);
        if (*get(rows[i].sub)) vh += para(cr, get(rows[i].sub), x + 104, y + vh, cw - 104, 11, 400, 0.55, 0);
        y += vh + 5;
        g_free(value);
    }
    y += 13;
    more_y = y;
    rrect(cr, (AW - 106) / 2.0, y, 106, 24, 7);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_fill(cr);
    para(cr, "More Info\xe2\x80\xa6", x, y + 4, cw, 12, 400, 1.0, 1);
    y += 24 + 20;
    site_y = y;
    g_snprintf(buf, sizeof buf, "%s Website", *get("osname") ? get("osname") : "Linux");
    y += para(cr, buf, x, y, cw, 11, 400, 0.55, 1) + 10;
    y += para(cr, "Linux\xc2\xae is a registered trademark of Linus Torvalds.\nMacShell-LITE", x, y, cw, 10, 400, 0.38, 1);
    return y + 26;
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    (void)u;
    paint(cr, gtk_widget_get_allocated_height(w));
    return TRUE;
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->button != 1) return TRUE;
    if (e->y < 32 && e->x < 30) gtk_widget_destroy(win);
    else if (e->y >= more_y && e->y <= more_y + 24 && fabs(e->x - AW / 2.0) < 53) { gtk_widget_destroy(win); settings_open("about"); }
    else if (e->y >= site_y && e->y <= site_y + 15 && g_str_has_prefix(get("home"), "https://"))
        g_app_info_launch_default_for_uri(get("home"), NULL, NULL);
    else gtk_window_begin_move_drag(GTK_WINDOW(win), e->button, e->x_root, e->y_root, e->time);
    return TRUE;
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)u; if (e->keyval == GDK_KEY_Escape) { gtk_widget_destroy(w); return TRUE; } return FALSE; }
static void closed(GtkWidget *w, gpointer u) { (void)w; (void)u; win = NULL; trim_later(); }

void about_open(void) {
    GdkVisual *v = gdk_screen_get_rgba_visual(gdk_screen_get_default());
    cairo_surface_t *s;
    cairo_t *cr;
    GtkWidget *area;
    int h;
    if (win) { gtk_window_present(GTK_WINDOW(win)); return; }
    gather();
    s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, AW, 900);      /* measuring pass */
    cr = cairo_create(s);
    h = paint(cr, 900);
    cairo_destroy(cr);
    cairo_surface_destroy(s);

    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "About This Computer");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
    if (v) gtk_widget_set_visual(win, v);
    gtk_widget_set_app_paintable(win, TRUE);
    area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, AW, h);
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    g_signal_connect(win, "destroy", G_CALLBACK(closed), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
}
