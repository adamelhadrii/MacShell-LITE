/* Quick Look: Space on a file in Spotlight or the Downloads stack shows it without opening an app.
 * Pictures as themselves, text and code as text, a PDF's first page (pdftoppm) and a video's frame (ffmpeg)
 * when those are installed, anything else as a big icon with its kind, size and date.
 * Space or Esc closes, Return opens it in its app. Made when asked, freed when closed. */
#include "common.h"
#include <glib/gstdio.h>

static GtkWidget *win, *area;
static char *path, *name, *kind, *details, *body;
static GdkPixbuf *pic;
static int is_text;

static int has_prog(const char *p) { char *f = g_find_program_in_path(p); int ok = f != NULL; g_free(f); return ok; }

void quicklook_close(void) {
    if (!win) return;
    gtk_widget_destroy(win);
    win = area = NULL;
    g_clear_object(&pic);
    g_clear_pointer(&path, g_free); g_clear_pointer(&name, g_free); g_clear_pointer(&kind, g_free);
    g_clear_pointer(&details, g_free); g_clear_pointer(&body, g_free);
    is_text = 0;
    trim_later();
}

int quicklook_is_open(void) { return win != NULL; }

/* a picture made by a tool into a temporary file, then read back */
static GdkPixbuf *render_with(const char *tool_cmd, const char *tmp, int maxw, int maxh) {
    GdkPixbuf *p;
    g_free(run_out(tool_cmd));
    p = gdk_pixbuf_new_from_file_at_scale(tmp, maxw, maxh, TRUE, NULL);
    g_unlink(tmp);
    return p;
}

static void load(int maxw, int maxh) {
    GFile *f = g_file_new_for_path(path);
    GFileInfo *fi = g_file_query_info(f, "standard::*,time::modified", G_FILE_QUERY_INFO_NONE, NULL, NULL);
    const char *type = fi ? g_file_info_get_content_type(fi) : NULL;
    char *q = g_shell_quote(path), *tmpdir = g_build_filename(g_get_user_runtime_dir(), "glassd-ql", NULL);
    g_mkdir_with_parents(tmpdir, 0700);
    name = g_path_get_basename(path);
    kind = type ? g_content_type_get_description(type) : g_strdup("File");
    if (fi) {
        GDateTime *d = g_file_info_get_modification_date_time(fi);
        char *when = d ? g_date_time_format(d, "%e %b %Y at %H:%M") : g_strdup(""), *size = g_format_size(g_file_info_get_size(fi));
        details = g_file_info_get_file_type(fi) == G_FILE_TYPE_DIRECTORY ? g_strdup_printf("%s \xc2\xb7 Modified %s", kind, g_strstrip(when))
                                                                         : g_strdup_printf("%s \xc2\xb7 %s \xc2\xb7 Modified %s", kind, size, g_strstrip(when));
        if (d) g_date_time_unref(d);
        g_free(when); g_free(size);
    }
    if (type && g_str_has_prefix(type, "image/")) pic = gdk_pixbuf_new_from_file_at_scale(path, maxw, maxh, TRUE, NULL);
    else if (type && !strcmp(type, "application/pdf") && has_prog("pdftoppm")) {
        char *base = g_build_filename(tmpdir, "page", NULL), *tmp = g_strconcat(base, ".png", NULL);
        char *cmd = g_strdup_printf("timeout 4 pdftoppm -png -r 90 -singlefile -f 1 -l 1 %s '%s'", q, base);
        pic = render_with(cmd, tmp, maxw, maxh);
        g_free(cmd); g_free(tmp); g_free(base);
    } else if (type && g_str_has_prefix(type, "video/") && has_prog("ffmpeg")) {
        char *tmp = g_build_filename(tmpdir, "frame.png", NULL);
        char *cmd = g_strdup_printf("timeout 4 ffmpeg -loglevel quiet -y -ss 1 -i %s -frames:v 1 -vf scale=1280:-2 '%s'", q, tmp);
        pic = render_with(cmd, tmp, maxw, maxh);
        g_free(cmd); g_free(tmp);
    } else if (type && (g_content_type_is_a(type, "text/plain") || g_str_has_prefix(type, "text/"))) {
        char buf[16385];
        FILE *fp = fopen(path, "rb");
        size_t n = fp ? fread(buf, 1, sizeof buf - 1, fp) : 0;
        if (fp) fclose(fp);
        buf[n] = 0;
        body = g_utf8_make_valid(buf, n);
        is_text = 1;
    }
    if (!pic && !is_text && fi) {                      /* the file's icon, big */
        GIcon *ic = g_file_info_get_icon(fi);
        GtkIconInfo *ii = ic ? gtk_icon_theme_lookup_by_gicon(gtk_icon_theme_get_default(), ic, 192, GTK_ICON_LOOKUP_FORCE_SIZE) : NULL;
        if (ii) { pic = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
    }
    if (fi) g_object_unref(fi);
    g_object_unref(f);
    g_free(q);
    g_rmdir(tmpdir);
    g_free(tmpdir);
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    int W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w);
    double pw, ph, px, py, cw, ch;
    (void)u;
    cairo_set_source_rgba(cr, 0, 0, 0, 0.35);
    cairo_paint(cr);
    if (is_text) { pw = MIN(W - 160, 900); ph = MIN(H - 160, 760); }
    else if (pic && gdk_pixbuf_get_width(pic) > 200) { pw = gdk_pixbuf_get_width(pic) + 32; ph = gdk_pixbuf_get_height(pic) + 104; }
    else { pw = 460; ph = 360; }
    pw = MAX(pw, 380);
    px = (W - pw) / 2; py = (H - ph) / 2;
    glass(cr, px, py, pw, ph, 18, 0.72);
    text(cr, name, px + pw / 2, py + 14, 13.5, 700, 0.97, pw - 40, 1);
    cw = pw - 32; ch = ph - 104;
    if (is_text) {
        PangoLayout *l = pango_cairo_create_layout(cr);
        PangoFontDescription *f = pango_font_description_from_string("monospace 10");
        cairo_save(cr);
        rrect(cr, px + 16, py + 44, cw, ch, 10);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.35);
        cairo_fill_preserve(cr);
        cairo_clip(cr);
        pango_layout_set_font_description(l, f);
        pango_layout_set_width(l, (int)(cw - 24) * PANGO_SCALE);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_text(l, body, -1);
        cairo_set_source_rgba(cr, 0.92, 0.92, 0.95, 1);
        cairo_move_to(cr, px + 28, py + 54);
        pango_cairo_show_layout(cr, l);
        cairo_restore(cr);
        pango_font_description_free(f);
        g_object_unref(l);
    } else if (pic) {
        double iw = gdk_pixbuf_get_width(pic), ih = gdk_pixbuf_get_height(pic);
        cairo_save(cr);
        rrect(cr, px + (pw - iw) / 2, py + 44 + (ch - ih) / 2, iw, ih, iw > 200 ? 8 : 0);
        cairo_clip(cr);
        gdk_cairo_set_source_pixbuf(cr, pic, px + (pw - iw) / 2, py + 44 + (ch - ih) / 2);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    if (details) text(cr, details, px + pw / 2, py + ph - 50, 11.5, 500, 0.65, pw - 40, 1);
    text(cr, "Return to open \xc2\xb7 Space to close", px + pw / 2, py + ph - 28, 11, 500, 0.45, 0, 1);
    return FALSE;
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) {
        GFile *f = g_file_new_for_path(path);
        char *uri = g_file_get_uri(f);
        g_app_info_launch_default_for_uri(uri, NULL, NULL);
        g_free(uri);
        g_object_unref(f);
        quicklook_close();
        return TRUE;
    }
    if (e->keyval == GDK_KEY_space || e->keyval == GDK_KEY_Escape) quicklook_close();
    return TRUE;
}

static gboolean click(GtkWidget *w, GdkEventButton *e, gpointer u) { (void)w; (void)e; (void)u; quicklook_close(); return TRUE; }

void quicklook_open(const char *file) {
    GdkRectangle g;
    int i;
    if (win) quicklook_close();
    if (!file || !g_file_test(file, G_FILE_TEST_EXISTS)) return;
    path = g_strdup(file);
    gdk_monitor_get_geometry(gdk_display_get_primary_monitor(gdk_display_get_default()) ? gdk_display_get_primary_monitor(gdk_display_get_default())
                                                                                        : gdk_display_get_monitor(gdk_display_get_default(), 0), &g);
    load(MIN(g.width - 200, 1200), MIN(g.height - 260, 800));
    win = layer_window("glassd-quicklook", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    area = gtk_drawing_area_new();
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(click), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
}
