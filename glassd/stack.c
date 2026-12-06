/* The Downloads stack in the Dock, as a macOS grid: the newest files in ~/Downloads above the Dock icon.
 * Click one to open it, drag one out into any app, "Open in Files" for the folder. Esc or a click outside closes.
 * Read when opened (one directory listing, small thumbnails only for pictures), freed when closed. */
#include "common.h"

#define COLS  5
#define MAXN  15
#define CELL  96.0
#define CELL_H 104.0
#define PAD   18.0
#define HEAD  46.0
#define FOOT  44.0

typedef struct { char *path, *name; GdkPixbuf *pix; gint64 mtime; } Entry;

static GtkWidget *win, *area;
static GPtrArray *files;
static double px, py, pw, ph;
static int hot = -1, pressed = -1, dragging;
static double press_x, press_y;
static char *folder;

static void entry_free(gpointer p) { Entry *e = p; g_free(e->path); g_free(e->name); g_clear_object(&e->pix); g_free(e); }

static gint newest_first(gconstpointer a, gconstpointer b) {
    const Entry *x = *(Entry *const *)a, *y = *(Entry *const *)b;
    return x->mtime < y->mtime ? 1 : x->mtime > y->mtime ? -1 : 0;
}

const char *stack_folder(void) {
    const char *d = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (!folder) folder = d && strcmp(d, g_get_home_dir()) ? g_strdup(d) : g_build_filename(g_get_home_dir(), "Downloads", NULL);
    return folder;
}

static GdkPixbuf *icon_for(const char *path, GFileInfo *fi) {
    const char *type = g_file_info_get_content_type(fi);
    GdkPixbuf *p = NULL;
    if (type && g_str_has_prefix(type, "image/") && g_file_info_get_size(fi) < 30 * 1024 * 1024)
        p = gdk_pixbuf_new_from_file_at_scale(path, 64, 64, TRUE, NULL);
    if (!p) {
        GIcon *ic = g_file_info_get_icon(fi);
        GtkIconInfo *ii = ic ? gtk_icon_theme_lookup_by_gicon(gtk_icon_theme_get_default(), ic, 64, GTK_ICON_LOOKUP_FORCE_SIZE) : NULL;
        if (ii) { p = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
    }
    return p;
}

static void scan(void) {
    GFile *dir = g_file_new_for_path(stack_folder());
    GFileEnumerator *en = g_file_enumerate_children(dir, "standard::*,time::modified,time::modified-usec", G_FILE_QUERY_INFO_NONE, NULL, NULL);
    GFileInfo *fi;
    guint i;
    files = g_ptr_array_new_with_free_func(entry_free);
    while (en && (fi = g_file_enumerator_next_file(en, NULL, NULL))) {
        const char *n = g_file_info_get_name(fi);
        if (*n != '.' && !g_str_has_suffix(n, ".part") && !g_str_has_suffix(n, ".crdownload") && !g_file_info_get_is_hidden(fi)) {
            Entry *e = g_new0(Entry, 1);
            e->name = g_strdup(g_file_info_get_display_name(fi));
            e->path = g_build_filename(stack_folder(), n, NULL);
            e->mtime = (gint64)g_file_info_get_attribute_uint64(fi, G_FILE_ATTRIBUTE_TIME_MODIFIED) * 1000000
                     + g_file_info_get_attribute_uint32(fi, G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC);
            g_ptr_array_add(files, e);
        }
        g_object_unref(fi);
    }
    if (en) g_object_unref(en);
    g_ptr_array_sort(files, newest_first);
    if (files->len > MAXN) g_ptr_array_set_size(files, MAXN);
    for (i = 0; i < files->len; i++) {                   /* icons only for the ones shown */
        Entry *e = files->pdata[i];
        GFile *f = g_file_new_for_path(e->path);
        GFileInfo *info = g_file_query_info(f, "standard::content-type,standard::icon,standard::size", G_FILE_QUERY_INFO_NONE, NULL, NULL);
        if (info) { e->pix = icon_for(e->path, info); g_object_unref(info); }
        g_object_unref(f);
    }
    g_object_unref(dir);
}

int stack_is_open(void) { return win != NULL; }

void stack_close(void) {
    if (!win) return;
    dock_refresh();                                  /* the Dock may hide again */
    gtk_widget_destroy(win);
    win = area = NULL;
    g_clear_pointer(&files, g_ptr_array_unref);
    hot = pressed = -1;
    dragging = 0;
    trim_later();
}

static void cell_pos(int i, double *x, double *y) {
    *x = px + PAD + (i % COLS) * CELL;
    *y = py + HEAD + (i / COLS) * CELL_H;
}

static int cell_at(double x, double y) {
    guint i;
    for (i = 0; files && i < files->len; i++) {
        double cx, cy;
        cell_pos(i, &cx, &cy);
        if (x >= cx && x < cx + CELL && y >= cy && y < cy + CELL_H) return i;
    }
    return -1;
}

static int on_footer(double x, double y) { return x >= px + pw - 150 && x < px + pw - 12 && y >= py + ph - FOOT + 6 && y < py + ph - 8; }

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    guint i;
    (void)w; (void)u;
    glass(cr, px, py, pw, ph, 20, 0.7);
    text(cr, "Downloads", px + PAD + 4, py + 15, 15, 700, 0.97, 0, 0);
    if (!files->len) text(cr, "No downloads yet", px + pw / 2, py + HEAD + 24, 13, 500, 0.6, 0, 1);
    for (i = 0; i < files->len; i++) {
        Entry *e = files->pdata[i];
        double x, y;
        cell_pos(i, &x, &y);
        if ((int)i == hot) { rrect(cr, x + 4, y, CELL - 8, CELL_H - 4, 12); cairo_set_source_rgba(cr, 1, 1, 1, 0.13); cairo_fill(cr); }
        if (e->pix) {
            int iw = gdk_pixbuf_get_width(e->pix), ih = gdk_pixbuf_get_height(e->pix);
            double s = MIN(56.0 / iw, 56.0 / ih);
            cairo_save(cr);
            cairo_translate(cr, x + (CELL - iw * s) / 2, y + 8 + (56 - ih * s) / 2);
            cairo_scale(cr, s, s);
            gdk_cairo_set_source_pixbuf(cr, e->pix, 0, 0);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        text(cr, e->name, x + CELL / 2, y + 70, 11, 500, 0.92, CELL - 10, 1);
    }
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_rectangle(cr, px + 12, py + ph - FOOT, pw - 24, 1);
    cairo_fill(cr);
    if (hot == -2) { rrect(cr, px + pw - 150, py + ph - FOOT + 6, 138, 30, 9); cairo_set_source_rgba(cr, 1, 1, 1, 0.14); cairo_fill(cr); }
    if (files->len) text(cr, "Space to preview", px + PAD + 4, py + ph - FOOT + 12, 11.5, 500, 0.4, 0, 0);
    text(cr, "Open in Files \xe2\x86\x92", px + pw - 22, py + ph - FOOT + 12, 12.5, 600, 0.9, 0, 2);
    return FALSE;
}

static void open_path(const char *path) {
    GFile *f = g_file_new_for_path(path);
    char *uri = g_file_get_uri(f);
    GdkAppLaunchContext *ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
    g_app_info_launch_default_for_uri(uri, G_APP_LAUNCH_CONTEXT(ctx), NULL);
    g_object_unref(ctx);
    g_free(uri);
    g_object_unref(f);
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    int h = on_footer(e->x, e->y) ? -2 : cell_at(e->x, e->y);
    (void)u;
    if (pressed >= 0 && !dragging && (e->state & GDK_BUTTON1_MASK) && hypot(e->x - press_x, e->y - press_y) > 6) {
        GtkTargetList *tl = gtk_target_list_new(NULL, 0);
        GdkDragContext *c;
        gtk_target_list_add_uri_targets(tl, 0);
        dragging = 1;
        c = gtk_drag_begin_with_coordinates(w, tl, GDK_ACTION_COPY | GDK_ACTION_MOVE, 1, (GdkEvent *)e, -1, -1);
        if (c && ((Entry *)files->pdata[pressed])->pix) gtk_drag_set_icon_pixbuf(c, ((Entry *)files->pdata[pressed])->pix, 28, 28);
        gtk_target_list_unref(tl);
    }
    if (h != hot) { hot = h; gtk_widget_queue_draw(area); }
    return TRUE;
}

static void drag_get(GtkWidget *w, GdkDragContext *c, GtkSelectionData *sd, guint info, guint t, gpointer u) {
    (void)w; (void)c; (void)info; (void)t; (void)u;
    if (files && pressed >= 0 && pressed < (int)files->len) {
        GFile *f = g_file_new_for_path(((Entry *)files->pdata[pressed])->path);
        char *uris[] = { g_file_get_uri(f), NULL };
        gtk_selection_data_set_uris(sd, uris);
        g_free(uris[0]);
        g_object_unref(f);
    }
}

static gboolean drag_end_later(gpointer u) { (void)u; stack_close(); return G_SOURCE_REMOVE; }
static void drag_end(GtkWidget *w, GdkDragContext *c, gpointer u) { (void)w; (void)c; (void)u; g_idle_add(drag_end_later, NULL); }

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    if (e->x < px || e->x > px + pw || e->y < py || e->y > py + ph) { stack_close(); return TRUE; }
    pressed = e->button == 1 ? cell_at(e->x, e->y) : -1;
    press_x = e->x; press_y = e->y;
    return TRUE;
}

static gboolean release(GtkWidget *w, GdkEventButton *e, gpointer u) {
    char *open = NULL;
    (void)w; (void)u;
    if (e->button != 1 || dragging) return TRUE;
    if (on_footer(e->x, e->y)) open = g_strdup(stack_folder());
    else if (pressed >= 0 && pressed == cell_at(e->x, e->y)) open = g_strdup(((Entry *)files->pdata[pressed])->path);
    pressed = -1;
    if (open) { stack_close(); open_path(open); g_free(open); }
    return TRUE;
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_space && files && hot >= 0 && hot < (int)files->len) quicklook_open(((Entry *)files->pdata[hot])->path);
    if (e->keyval == GDK_KEY_Escape) stack_close();
    return TRUE;
}

/* cx: the Dock icon's centre; bottom: the top of the Dock, in monitor coordinates */
void stack_toggle(GdkMonitor *mon, double cx, double bottom) {
    GdkRectangle g;
    int i, rows;
    if (win) { stack_close(); return; }
    panel_close();
    scan();
    gdk_monitor_get_geometry(mon, &g);
    rows = MAX(1, ((int)files->len + COLS - 1) / COLS);
    pw = PAD * 2 + COLS * CELL;
    ph = HEAD + rows * CELL_H + FOOT;
    px = CLAMP(cx - pw / 2, 8, g.width - pw - 8);
    py = bottom - ph - 10;
    win = layer_window("glassd-stack", mon, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    area = gtk_drawing_area_new();
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(area, "button-release-event", G_CALLBACK(release), NULL);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), NULL);
    g_signal_connect(area, "drag-data-get", G_CALLBACK(drag_get), NULL);
    g_signal_connect(area, "drag-end", G_CALLBACK(drag_end), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
}
