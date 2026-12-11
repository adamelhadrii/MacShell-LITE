/* Desktop icons: the files in ~/Desktop as a grid down the right side of the main screen, the way macOS lays
 * them out. Off by default (desktop.icons). Click selects, double-click opens, right-click gives a menu.
 * One small bottom-layer window that only exists while the setting is on. */
#include "common.h"

#define CELL_W 92.0
#define CELL_H 100.0
#define ICON_PX 56
#define EDGE 12.0
#define TOP 34.0
#define BOTTOM 96.0              /* room kept for the Dock */

typedef struct { char *path, *name, *uri; GdkPixbuf *pix; int app; } Icon;

static GtkWidget *win, *area;
static GPtrArray *icons;
static GFileMonitor *mon;
static guint rebuild_id;
static int selected = -1, rows = 1;

static void icon_free(gpointer p) {
    Icon *i = p;
    g_free(i->path); g_free(i->name); g_free(i->uri);
    g_clear_object(&i->pix);
    g_free(i);
}

static GdkPixbuf *themed_icon(GIcon *g, const char *fallback) {
    GtkIconTheme *t = gtk_icon_theme_get_default();
    GdkPixbuf *p = NULL;
    if (g) {
        GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(t, g, ICON_PX, GTK_ICON_LOOKUP_FORCE_SIZE);
        if (ii) { p = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
    }
    if (!p) p = gtk_icon_theme_load_icon(t, fallback, ICON_PX, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    return p;
}

static gint by_name(gconstpointer a, gconstpointer b) {
    const Icon *x = *(Icon *const *)a, *y = *(Icon *const *)b;
    return g_utf8_collate(x->name, y->name);
}

static void scan(void) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
    GFile *d = g_file_new_for_path(dir ? dir : g_get_home_dir());
    GFileEnumerator *en = g_file_enumerate_children(d, "standard::name,standard::display-name,standard::icon,standard::type,"
                                                    "standard::is-hidden,standard::content-type,thumbnail::path", G_FILE_QUERY_INFO_NONE, NULL, NULL);
    GFileInfo *fi;
    g_ptr_array_set_size(icons, 0);
    while (en && (fi = g_file_enumerator_next_file(en, NULL, NULL))) {
        Icon *i;
        const char *thumb, *ct;
        char *path;
        if (g_file_info_get_is_hidden(fi) || g_str_has_suffix(g_file_info_get_name(fi), "~")) { g_object_unref(fi); continue; }
        i = g_new0(Icon, 1);
        path = g_build_filename(dir, g_file_info_get_name(fi), NULL);
        i->path = path;
        i->uri = g_filename_to_uri(path, NULL, NULL);
        i->name = g_strdup(g_file_info_get_display_name(fi));
        ct = g_file_info_get_content_type(fi);
        thumb = g_file_info_get_attribute_byte_string(fi, "thumbnail::path");
        if (ct && !strcmp(ct, "application/x-desktop")) {          /* a launcher: the app's name and icon */
            GDesktopAppInfo *a = g_desktop_app_info_new_from_filename(path);
            if (a) {
                i->app = 1;
                g_free(i->name);
                i->name = g_strdup(g_app_info_get_name(G_APP_INFO(a)));
                i->pix = themed_icon(g_app_info_get_icon(G_APP_INFO(a)), "application-x-executable");
                g_object_unref(a);
            }
        }
        if (!i->pix && thumb) {
            GdkPixbuf *p = gdk_pixbuf_new_from_file_at_scale(thumb, ICON_PX, ICON_PX, TRUE, NULL);
            if (p) i->pix = p;
        }
        if (!i->pix) i->pix = themed_icon(g_file_info_get_icon(fi), g_file_info_get_file_type(fi) == G_FILE_TYPE_DIRECTORY ? "folder" : "text-x-generic");
        g_ptr_array_add(icons, i);
        g_object_unref(fi);
    }
    if (en) g_object_unref(en);
    g_object_unref(d);
    g_ptr_array_sort(icons, by_name);
}

static void cell_pos(guint k, double *x, double *y, double width) {
    guint col = k / rows, row = k % rows;
    *x = width - (col + 1) * CELL_W;          /* columns fill from the right edge, rows from the top */
    *y = row * CELL_H;
}

static int hit(double x, double y, double width) {
    guint k;
    for (k = 0; k < icons->len; k++) {
        double cx, cy;
        cell_pos(k, &cx, &cy, width);
        if (x >= cx && x < cx + CELL_W && y >= cy && y < cy + CELL_H) return (int)k;
    }
    return -1;
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), ar, ag, ab;
    guint k;
    (void)u;
    accent(&ar, &ag, &ab);
    for (k = 0; k < icons->len; k++) {
        Icon *i = icons->pdata[k];
        double x, y;
        PangoLayout *l;
        PangoFontDescription *f;
        int tw, th;
        cell_pos(k, &x, &y, W);
        l = pango_cairo_create_layout(cr);
        f = pango_font_description_from_string(UI_FONT);
        pango_font_description_set_absolute_size(f, 11.5 * PANGO_SCALE);
        pango_font_description_set_weight(f, 500);
        pango_layout_set_font_description(l, f);
        pango_font_description_free(f);
        pango_layout_set_text(l, i->name, -1);
        pango_layout_set_width(l, (int)((CELL_W - 10) * PANGO_SCALE));
        pango_layout_set_height(l, -2);                       /* two lines, then "..." */
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        pango_layout_get_pixel_size(l, &tw, &th);
        if ((int)k == selected) {
            rrect(cr, x + (CELL_W - ICON_PX) / 2 - 5, y + 4, ICON_PX + 10, ICON_PX + 10, 9);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.20);
            cairo_fill(cr);
            rrect(cr, x + (CELL_W - tw) / 2 - 5, y + ICON_PX + 18, tw + 10, th + 2, 6);
            cairo_set_source_rgba(cr, ar, ag, ab, 0.95);
            cairo_fill(cr);
        }
        if (i->pix) {
            gdk_cairo_set_source_pixbuf(cr, i->pix, x + (CELL_W - gdk_pixbuf_get_width(i->pix)) / 2.0,
                                        y + 9 + (ICON_PX - gdk_pixbuf_get_height(i->pix)) / 2.0);
            cairo_paint(cr);
        }
        cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
        cairo_move_to(cr, x + 5, y + ICON_PX + 20);
        pango_cairo_show_layout(cr, l);
        cairo_set_source_rgba(cr, 1, 1, 1, 1);
        cairo_move_to(cr, x + 5, y + ICON_PX + 19);
        pango_cairo_show_layout(cr, l);
        g_object_unref(l);
    }
    return FALSE;
}

static void open_icon(Icon *i) {
    if (i->app) {
        GDesktopAppInfo *a = g_desktop_app_info_new_from_filename(i->path);
        if (a) { g_app_info_launch(G_APP_INFO(a), NULL, NULL, NULL); g_object_unref(a); return; }
    }
    g_app_info_launch_default_for_uri(i->uri, NULL, NULL);
}

enum { D_OPEN = 1, D_TRASH, D_COPY, D_FOLDER };

static void picked(int id, gpointer data) {
    Icon *i = selected >= 0 && selected < (int)icons->len ? icons->pdata[selected] : NULL;
    char *q;
    (void)data;
    switch (id) {
    case D_OPEN: if (i) open_icon(i); break;
    case D_TRASH:
        if (i) { q = g_shell_quote(i->path); { char *c = g_strdup_printf("gio trash %s", q); run(c); g_free(c); } g_free(q); }
        break;
    case D_COPY:
        if (i) { q = g_shell_quote(i->path); { char *c = g_strdup_printf("printf %%s %s | wl-copy", q); run(c); g_free(c); } g_free(q); }
        break;
    case D_FOLDER: {
        const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
        char *c;
        q = g_shell_quote(dir ? dir : g_get_home_dir());
        c = g_strdup_printf("xdg-open %s", q);
        run(c);
        g_free(c); g_free(q);
        break; }
    }
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int k = hit(e->x, e->y, gtk_widget_get_allocated_width(w));
    (void)u;
    if (e->type == GDK_2BUTTON_PRESS || e->type == GDK_3BUTTON_PRESS) {
        if (e->button == 1 && k >= 0) open_icon(icons->pdata[k]);
        return TRUE;
    }
    selected = k;
    gtk_widget_queue_draw(area);
    if (e->button == 3) {
        MenuItem m[6];
        int n = 0;
        if (k >= 0) {
            m[n++] = (MenuItem){ "Open", D_OPEN, 0, NULL };
            m[n++] = (MenuItem){ "Copy Path", D_COPY, 0, NULL };
            m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
            m[n++] = (MenuItem){ "Move to Trash", D_TRASH, 0, NULL };
        } else m[n++] = (MenuItem){ "Open Desktop Folder", D_FOLDER, 0, NULL };
        menu_popup_at_pointer(m, n, picked, NULL, NULL);
    }
    return TRUE;
}

static void destroy(void) {
    if (win) gtk_widget_destroy(win);
    win = area = NULL;
    selected = -1;
}

static void build(void) {
    GdkDisplay *dpy = gdk_display_get_default();
    GdkMonitor *m = gdk_display_get_primary_monitor(dpy);
    GdkRectangle g;
    int cols, w, h;
    destroy();
    if (!cfg_bool("desktop.icons", 0)) return;
    if (!m) m = gdk_display_get_monitor(dpy, 0);
    if (!m) return;
    gdk_monitor_get_geometry(m, &g);
    scan();
    if (!icons->len) return;
    rows = MAX(1, (int)((g.height - TOP - BOTTOM) / CELL_H));
    cols = (int)((icons->len + rows - 1) / rows);
    cols = MIN(cols, MAX(1, (int)((g.width / 2) / CELL_W)));
    {                                                          /* more files than fit: the grid just stops */
        guint fit = (guint)(rows * cols);
        if (icons->len > fit) g_ptr_array_set_size(icons, fit);
    }
    w = (int)(cols * CELL_W);
    h = (int)(MIN((guint)rows, icons->len) * CELL_H);
    win = layer_window("glassd-desktop", m, GTK_LAYER_SHELL_LAYER_BOTTOM);
    area = gtk_drawing_area_new();
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, (int)TOP);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, (int)EDGE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_widget_set_size_request(area, w, h);
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
}

static gboolean do_rebuild(gpointer u) {
    (void)u;
    rebuild_id = 0;
    build();
    trim_later();
    return G_SOURCE_REMOVE;
}

static void changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent ev, gpointer u) {
    (void)m; (void)f; (void)o; (void)ev; (void)u;
    if (!rebuild_id) rebuild_id = g_timeout_add(250, do_rebuild, NULL);   /* a copy touches a file many times */
}

static void watch(void) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
    if (mon) { g_object_unref(mon); mon = NULL; }
    if (!cfg_bool("desktop.icons", 0) || !dir) return;
    {
        GFile *d = g_file_new_for_path(dir);
        mon = g_file_monitor_directory(d, G_FILE_MONITOR_NONE, NULL, NULL);
        g_object_unref(d);
        if (mon) g_signal_connect(mon, "changed", G_CALLBACK(changed), NULL);
    }
}

void desk_reload(void) {
    if (!icons) icons = g_ptr_array_new_with_free_func(icon_free);
    watch();
    build();
    trim_later();
}

void desk_command(const char *how) {
    if (!how || !strcmp(how, "toggle")) cfg_set_bool("desktop.icons", !cfg_bool("desktop.icons", 0));
    else if (!strcmp(how, "on")) cfg_set_bool("desktop.icons", 1);
    else if (!strcmp(how, "off")) cfg_set_bool("desktop.icons", 0);
    desk_reload();
}

static void monitors_changed(GdkDisplay *dpy, GdkMonitor *m, gpointer u) { (void)dpy; (void)m; (void)u; desk_reload(); }

void desk_init(void) {
    desk_reload();
    g_signal_connect(gdk_display_get_default(), "monitor-added", G_CALLBACK(monitors_changed), NULL);
    g_signal_connect(gdk_display_get_default(), "monitor-removed", G_CALLBACK(monitors_changed), NULL);
}
