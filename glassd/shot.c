/* Screenshots and screen recording, the macOS way.
 *   glassd shot full | area | window | menu | record [full|area] | stop
 * Super+Shift+3 / 4 / 5 drive it. A shot is saved to ~/Pictures/Screenshots and copied to the clipboard; a
 * floating thumbnail slides in at the bottom right: click opens it, drag it into another app, right-click for
 * more. Super+Shift+5 opens a glass toolbar with the capture modes, recording and options (timer, cursor,
 * where to save, thumbnail, microphone). While recording, a stop button sits in the menu bar. */
#include "common.h"
#include <glib/gstdio.h>
#include <signal.h>

#define TW 236.0
#define BAR_W 496.0
#define BAR_H 60.0

static GtkWidget *thumb_win, *thumb_area, *bar_win, *bar_area;
static GdkPixbuf *thumb_pix;
static char *thumb_file;
static double thumb_h, slide;
static guint thumb_timer, slide_tick;
static int thumb_video, bar_hot = -1, thumb_hover;
static GPid rec_pid;
static char *rec_file;
static gint64 rec_start;

static char *rec_flag(void) { return g_build_filename(g_get_user_runtime_dir(), "glassd-rec", NULL); }

static char *folder(int video) {
    const char *base = g_get_user_special_dir(video ? G_USER_DIRECTORY_VIDEOS : G_USER_DIRECTORY_PICTURES);
    char *d = base && strcmp(base, g_get_home_dir()) ? g_build_filename(base, video ? "Screen Recordings" : "Screenshots", NULL)
                                                      : g_build_filename(g_get_home_dir(), video ? "Videos" : "Pictures", video ? "Screen Recordings" : "Screenshots", NULL);
    const char *custom = cfg_str(video ? "shot.videoDir" : "shot.dir", "");
    if (*custom) { g_free(d); d = g_strdup(custom); }
    g_mkdir_with_parents(d, 0755);
    return d;
}

static char *new_name(int video) {
    GDateTime *now = g_date_time_new_now_local();
    char *stamp = g_date_time_format(now, "%Y-%m-%d at %H.%M.%S"), *dir = folder(video);
    char *n = g_strdup_printf("%s %s.%s", video ? "Screen Recording" : "Screenshot", stamp, video ? "mp4" : "png");
    char *p = g_build_filename(dir, n, NULL);
    g_free(n); g_free(dir); g_free(stamp);
    g_date_time_unref(now);
    return p;
}

static char *focused_output(void) {
    JsonNode *m = hypr_json("j/monitors");
    char *name = NULL;
    guint i;
    for (i = 0; m && JSON_NODE_HOLDS_ARRAY(m) && i < json_array_get_length(json_node_get_array(m)); i++) {
        JsonObject *o = json_array_get_object_element(json_node_get_array(m), i);
        if (json_object_get_boolean_member_with_default(o, "focused", FALSE)) name = g_strdup(json_object_get_string_member(o, "name"));
    }
    if (m) json_node_unref(m);
    return name ? name : g_strdup("");
}

/* "x,y wxh" lines for every window on a visible desktop: slurp -r snaps to them */
static char *window_boxes(void) {
    JsonNode *c = hypr_json("j/clients"), *m = hypr_json("j/monitors");
    GString *s = g_string_new(NULL);
    guint i, j;
    for (i = 0; c && JSON_NODE_HOLDS_ARRAY(c) && i < json_array_get_length(json_node_get_array(c)); i++) {
        JsonObject *o = json_array_get_object_element(json_node_get_array(c), i);
        JsonArray *at = json_object_get_array_member(o, "at"), *sz = json_object_get_array_member(o, "size");
        gint64 ws = json_object_get_int_member(json_object_get_object_member(o, "workspace"), "id");
        int shown = 0;
        for (j = 0; m && JSON_NODE_HOLDS_ARRAY(m) && j < json_array_get_length(json_node_get_array(m)); j++) {
            JsonObject *mo = json_array_get_object_element(json_node_get_array(m), j);
            JsonObject *sp = json_object_get_object_member(mo, "specialWorkspace");
            if (json_object_get_int_member(json_object_get_object_member(mo, "activeWorkspace"), "id") == ws ||
                (sp && json_object_get_int_member(sp, "id") == ws && ws != 0)) shown = 1;
        }
        if (!shown || !at || !sz) continue;
        g_string_append_printf(s, "%" G_GINT64_FORMAT ",%" G_GINT64_FORMAT " %" G_GINT64_FORMAT "x%" G_GINT64_FORMAT "\n",
                               json_array_get_int_element(at, 0), json_array_get_int_element(at, 1),
                               json_array_get_int_element(sz, 0), json_array_get_int_element(sz, 1));
    }
    if (c) json_node_unref(c);
    if (m) json_node_unref(m);
    return g_string_free(s, FALSE);
}

/* ───────────── the floating thumbnail ───────────── */

static void thumb_close(void) {
    if (thumb_timer) g_source_remove(thumb_timer);
    thumb_timer = 0;
    if (thumb_win) gtk_widget_destroy(thumb_win);
    thumb_win = thumb_area = NULL;
    g_clear_object(&thumb_pix);
    g_clear_pointer(&thumb_file, g_free);
    slide_tick = 0;
    trim_later();
}

static gboolean thumb_expire(gpointer u) { (void)u; thumb_timer = 0; if (!thumb_hover) thumb_close(); return G_SOURCE_REMOVE; }

static gboolean thumb_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double off = (1 - slide) * (TW + 40), h = thumb_h;
    (void)w; (void)u;
    cairo_translate(cr, off, 0);
    glass(cr, 0, 0, TW + 12, h + 12, 14, 0.45);
    if (thumb_pix) {
        cairo_save(cr);
        rrect(cr, 6, 6, TW, h, 9);
        cairo_clip(cr);
        cairo_translate(cr, 6, 6);
        cairo_scale(cr, TW / gdk_pixbuf_get_width(thumb_pix), h / gdk_pixbuf_get_height(thumb_pix));
        gdk_cairo_set_source_pixbuf(cr, thumb_pix, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    if (thumb_video) {                                   /* a play badge on recordings */
        cairo_arc(cr, 6 + TW / 2, 6 + h / 2, 20, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
        cairo_fill(cr);
        cairo_move_to(cr, 6 + TW / 2 - 6, 6 + h / 2 - 10);
        cairo_line_to(cr, 6 + TW / 2 + 11, 6 + h / 2);
        cairo_line_to(cr, 6 + TW / 2 - 6, 6 + h / 2 + 10);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
        cairo_fill(cr);
    }
    return FALSE;
}

static gboolean slide_step(GtkWidget *w, GdkFrameClock *fc, gpointer u) {
    (void)fc; (void)u;
    slide += (1 - slide) * 0.22;
    if (1 - slide < 0.003) slide = 1;
    gtk_widget_queue_draw(w);
    if (slide >= 1) { slide_tick = 0; return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

enum { T_OPEN = 1, T_COPY, T_SHOW, T_DELETE, T_CLOSE };

static void thumb_menu_done(int id, gpointer data) {
    char *f = data, *q = g_shell_quote(f), *cmd = NULL;
    switch (id) {
    case T_OPEN:   cmd = g_strdup_printf("xdg-open %s", q); break;
    case T_COPY:   cmd = g_strdup_printf("wl-copy --type %s < %s", g_str_has_suffix(f, ".mp4") ? "text/uri-list" : "image/png", q); break;
    case T_SHOW:   cmd = g_strdup_printf("nautilus --select %s 2>/dev/null || xdg-open \"$(dirname %s)\"", q, q); break;
    case T_DELETE: cmd = g_strdup_printf("gio trash %s", q); break;
    }
    if (id == T_COPY && g_str_has_suffix(f, ".mp4")) { g_free(cmd); cmd = g_strdup_printf("printf 'file://%%s\\n' %s | wl-copy --type text/uri-list", q); }
    if (cmd) run(cmd);
    g_free(cmd); g_free(q);
    thumb_close();
}

static gboolean thumb_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->type != GDK_BUTTON_PRESS || !thumb_file) return FALSE;
    if (e->button == 3) {
        static const MenuItem m[] = { { "Open", T_OPEN, 0, NULL }, { "Copy", T_COPY, 0, NULL }, { "Show in Files", T_SHOW, 0, NULL },
                                      { NULL, 0, MENU_SEP, NULL }, { "Delete", T_DELETE, 0, NULL }, { "Close", T_CLOSE, 0, NULL } };
        GdkMonitor *mon = gdk_display_get_monitor_at_window(gdk_display_get_default(), gtk_widget_get_window(thumb_win));
        GdkRectangle g;
        gdk_monitor_get_geometry(mon, &g);
        if (thumb_timer) { g_source_remove(thumb_timer); thumb_timer = 0; }
        menu_popup(mon, g.width - TW - 40, g.height - thumb_h - 30, 1, m, G_N_ELEMENTS(m), thumb_menu_done, g_strdup(thumb_file), g_free);
        return TRUE;
    }
    return FALSE;
}

static gboolean thumb_release(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (e->button == 1 && thumb_file) {
        char *q = g_shell_quote(thumb_file), *cmd = g_strdup_printf("xdg-open %s", q);
        run(cmd);
        g_free(cmd); g_free(q);
        thumb_close();
    }
    return TRUE;
}

static gboolean thumb_cross(GtkWidget *w, GdkEventCrossing *e, gpointer u) {
    (void)w; (void)u;
    thumb_hover = e->type == GDK_ENTER_NOTIFY;
    if (!thumb_hover && !thumb_timer) thumb_timer = g_timeout_add(2500, thumb_expire, NULL);
    return FALSE;
}

static void drag_get(GtkWidget *w, GdkDragContext *c, GtkSelectionData *sd, guint info, guint t, gpointer u) {
    char *uri = thumb_file ? g_filename_to_uri(thumb_file, NULL, NULL) : NULL;
    char *uris[] = { uri, NULL };
    (void)w; (void)c; (void)info; (void)t; (void)u;
    if (uri) gtk_selection_data_set_uris(sd, uris);
    g_free(uri);
}

static void drag_end(GtkWidget *w, GdkDragContext *c, gpointer u) { (void)w; (void)c; (void)u; thumb_close(); }

static void thumb_show(const char *file, GdkPixbuf *pix, int video) {
    GtkTargetEntry t = { "text/uri-list", 0, 0 };
    thumb_close();
    if (!cfg_bool("shot.thumbnail", 1)) return;
    thumb_file = g_strdup(file);
    thumb_pix = pix;
    thumb_video = video;
    thumb_h = pix ? CLAMP(TW * gdk_pixbuf_get_height(pix) / gdk_pixbuf_get_width(pix), 60, 300) : TW * 9 / 16;
    thumb_win = layer_window("glassd-thumb", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_anchor(GTK_WINDOW(thumb_win), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(thumb_win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(thumb_win), GTK_LAYER_SHELL_EDGE_BOTTOM, 18);
    gtk_layer_set_margin(GTK_WINDOW(thumb_win), GTK_LAYER_SHELL_EDGE_RIGHT, 18);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(thumb_win), -1);
    thumb_area = gtk_drawing_area_new();
    gtk_widget_set_size_request(thumb_area, TW + 12, thumb_h + 12);
    gtk_widget_add_events(thumb_area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(thumb_area, "draw", G_CALLBACK(thumb_draw), NULL);
    g_signal_connect(thumb_area, "button-press-event", G_CALLBACK(thumb_press), NULL);
    g_signal_connect(thumb_area, "button-release-event", G_CALLBACK(thumb_release), NULL);
    g_signal_connect(thumb_area, "enter-notify-event", G_CALLBACK(thumb_cross), NULL);
    g_signal_connect(thumb_area, "leave-notify-event", G_CALLBACK(thumb_cross), NULL);
    gtk_drag_source_set(thumb_area, GDK_BUTTON1_MASK, &t, 1, GDK_ACTION_COPY);
    g_signal_connect(thumb_area, "drag-data-get", G_CALLBACK(drag_get), NULL);
    g_signal_connect(thumb_area, "drag-end", G_CALLBACK(drag_end), NULL);
    gtk_container_add(GTK_CONTAINER(thumb_win), thumb_area);
    slide = 0;
    gtk_widget_show_all(thumb_win);
    slide_tick = gtk_widget_add_tick_callback(thumb_area, slide_step, NULL, NULL);
    thumb_timer = g_timeout_add(6000, thumb_expire, NULL);
}

/* ───────────── taking the picture ───────────── */

static void taken(GObject *src, GAsyncResult *res, gpointer data) {
    char *file = data;
    GdkPixbuf *pix;
    g_subprocess_wait_finish(G_SUBPROCESS(src), res, NULL);
    g_object_unref(src);
    if (!g_file_test(file, G_FILE_TEST_EXISTS)) { g_free(file); return; }       /* cancelled with Escape */
    {
        char *q = g_shell_quote(file), *cmd = g_strdup_printf("wl-copy --type image/png < %s", q);
        run(cmd);
        g_free(cmd); g_free(q);
    }
    if (cfg_bool("shot.sound", 1)) run("canberra-gtk-play -i screen-capture 2>/dev/null || paplay /usr/share/sounds/freedesktop/stereo/screen-capture.oga 2>/dev/null");
    pix = gdk_pixbuf_new_from_file_at_scale(file, 480, -1, TRUE, NULL);
    thumb_show(file, pix, 0);
    g_free(file);
}

static void capture(const char *how) {
    char *file = new_name(0), *q = g_shell_quote(file), *cmd = NULL, *delay;
    const char *cur = cfg_bool("shot.cursor", 0) ? "-c " : "";
    int timer = (int)cfg_num("shot.timer", 0);
    if (!cfg_bool("shot.save", 1)) {                          /* still needs a file for the thumbnail */
        char *tmp = g_build_filename(g_get_user_runtime_dir(), "glassd-shot.png", NULL);
        g_free(file); g_free(q);
        file = tmp; q = g_shell_quote(file);
    }
    delay = timer > 0 ? g_strdup_printf("sleep %d; ", timer) : g_strdup("sleep 0.15; ");   /* let menus and this toolbar fade */
    if (!strcmp(how, "full")) {
        char *out = focused_output(), *oq = g_shell_quote(out);
        cmd = g_strdup_printf("%sgrim %s-o %s %s", delay, cur, oq, q);
        g_free(out); g_free(oq);
    } else if (!strcmp(how, "window")) {
        char *boxes = window_boxes(), *bq = g_shell_quote(boxes);
        cmd = g_strdup_printf("g=$(printf '%%s' %s | slurp -r -b '#00000040' -c '#0a84ffff' -B '#0a84ff30') && %sgrim %s-g \"$g\" %s", bq, delay, cur, q);
        g_free(boxes); g_free(bq);
    } else
        cmd = g_strdup_printf("g=$(slurp -d -b '#00000040' -c '#ffffffd0' -w 1) && %sgrim %s-g \"$g\" %s", delay, cur, q);
    {
        const char *argv[] = { "/bin/sh", "-c", cmd, NULL };
        GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
        if (p) g_subprocess_wait_async(p, NULL, taken, g_strdup(file));
    }
    g_free(delay); g_free(cmd); g_free(q); g_free(file);
}

/* ───────────── recording ───────────── */

static void bar_signal(void) { run("pkill -RTMIN+9 -x waybar"); }

static void recorded(GPid pid, gint status, gpointer u) {
    char *file = rec_file, *flag = rec_flag();
    (void)status; (void)u;
    g_spawn_close_pid(pid);
    rec_pid = 0;
    rec_file = NULL;
    g_unlink(flag);
    g_free(flag);
    bar_signal();
    if (file && g_file_test(file, G_FILE_TEST_EXISTS)) {
        char *still = g_build_filename(g_get_user_runtime_dir(), "glassd-rec.png", NULL), *q = g_shell_quote(file), *sq = g_shell_quote(still);
        char *cmd = g_strdup_printf("ffmpeg -loglevel quiet -y -i %s -frames:v 1 -vf scale=480:-1 %s", q, sq);
        GdkPixbuf *pix;
        g_free(run_out(cmd));
        pix = gdk_pixbuf_new_from_file(still, NULL);
        g_unlink(still);
        thumb_show(file, pix, 1);
        g_free(cmd); g_free(q); g_free(sq); g_free(still);
    }
    g_free(file);
}

static void record_begin(const char *geometry) {
    char *flag = rec_flag(), *out = focused_output();
    GPtrArray *a = g_ptr_array_new();
    GError *err = NULL;
    rec_file = new_name(1);
    g_ptr_array_add(a, "wf-recorder");
    g_ptr_array_add(a, "-y");
    if (geometry) { g_ptr_array_add(a, "-g"); g_ptr_array_add(a, (char *)geometry); }
    else { g_ptr_array_add(a, "-o"); g_ptr_array_add(a, out); }
    if (cfg_bool("shot.audio", 0)) g_ptr_array_add(a, "--audio");
    g_ptr_array_add(a, "-f");
    g_ptr_array_add(a, rec_file);
    g_ptr_array_add(a, NULL);
    if (g_spawn_async(NULL, (char **)a->pdata, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, &rec_pid, &err)) {
        char *t = g_strdup_printf("%" G_GINT64_FORMAT, g_get_real_time() / 1000000);
        rec_start = g_get_monotonic_time();
        g_file_set_contents(flag, t, -1, NULL);
        g_free(t);
        g_child_watch_add(rec_pid, recorded, NULL);
        bar_signal();
    } else {
        g_clear_pointer(&rec_file, g_free);
        if (err) g_error_free(err);
    }
    g_ptr_array_free(a, TRUE);
    g_free(out);
    g_free(flag);
}

static void area_picked(GObject *src, GAsyncResult *res, gpointer u) {
    char *out = NULL;
    (void)u;
    if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(src), res, &out, NULL, NULL) && out && *g_strstrip(out)) record_begin(out);
    g_free(out);
    g_object_unref(src);
}

static void record(const char *how) {
    if (rec_pid) return;
    if (how && !strcmp(how, "area")) {
        const char *argv[] = { "slurp", "-d", "-b", "#00000040", "-c", "#ff453aff", "-w", "1", NULL };
        GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
        if (p) g_subprocess_communicate_utf8_async(p, NULL, NULL, area_picked, NULL);
    } else record_begin(NULL);
}

static void record_stop(void) { if (rec_pid) kill(rec_pid, SIGINT); }

/* ───────────── the Super+Shift+5 toolbar ───────────── */

enum { B_FULL, B_WINDOW, B_AREA, B_TEXT, B_REC_FULL, B_REC_AREA, B_OPTIONS, B_CLOSE, B_N };
static const char *bar_glyph[B_N] = { "\xf3\xb0\x8d\xb9", "\xef\x8b\x90", "\xf3\xb0\x86\x9f", "\xef\x80\xb1", "\xef\x80\xbd", "\xf3\xb0\x91\x8b", "", "\xef\x80\x8d" };
static const char *bar_tip[B_N] = { "Capture Entire Screen", "Capture Window", "Capture Selection", "Copy Text from Selection", "Record Entire Screen", "Record Selection", "Options", "Close" };

static void bar_rect(int i, double *x, double *w) {
    static const double xs[B_N] = { 52, 96, 140, 184, 240, 284, 340, 10 };
    *x = xs[i]; *w = i == B_OPTIONS ? 96 : i == B_CLOSE ? 34 : 40;
}

static void bar_close(void) {
    if (bar_win) { gtk_widget_destroy(bar_win); bar_win = bar_area = NULL; bar_hot = -1; trim_later(); }
}

static gboolean bar_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    int i;
    double ar, ag, ab;
    (void)w; (void)u;
    accent(&ar, &ag, &ab);
    glass(cr, 0, 0, BAR_W - 52, BAR_H, 16, 0.55);
    for (i = 0; i < B_N; i++) {
        double x, bw;
        bar_rect(i, &x, &bw);
        if (i == bar_hot) { rrect(cr, x, 10, bw, 40, 9); cairo_set_source_rgba(cr, 1, 1, 1, 0.16); cairo_fill(cr); }
        if (i == B_OPTIONS) {
            char lab[48];
            int t = (int)cfg_num("shot.timer", 0);
            g_snprintf(lab, sizeof lab, "Options%s", t ? (t == 5 ? " · 5s" : " · 10s") : "");
            text(cr, lab, x + bw / 2, 21, 12, 600, 0.92, 0, 1);
            continue;
        }
        {
            PangoLayout *l = pango_cairo_create_layout(cr);
            PangoFontDescription *f = pango_font_description_from_string("Symbols Nerd Font");
            int tw, th;
            pango_font_description_set_absolute_size(f, (i == B_CLOSE ? 13 : 18) * PANGO_SCALE);
            pango_layout_set_font_description(l, f);
            pango_layout_set_text(l, bar_glyph[i], -1);
            pango_layout_get_pixel_size(l, &tw, &th);
            if (i == B_REC_FULL || i == B_REC_AREA) cairo_set_source_rgba(cr, 1, 0.33, 0.30, 0.95);
            else cairo_set_source_rgba(cr, 1, 1, 1, 0.92);
            cairo_move_to(cr, x + bw / 2 - tw / 2.0, 30 - th / 2.0);
            pango_cairo_show_layout(cr, l);
            pango_font_description_free(f);
            g_object_unref(l);
        }
    }
    cairo_set_source_rgba(cr, 1, 1, 1, 0.2);
    cairo_rectangle(cr, 230, 16, 1, 28); cairo_rectangle(cr, 332, 16, 1, 28); cairo_rectangle(cr, 46, 16, 1, 28);
    cairo_fill(cr);
    if (bar_hot >= 0 && bar_hot != B_OPTIONS) text(cr, bar_tip[bar_hot], (BAR_W - 52) / 2, BAR_H + 6, 11.5, 600, 0.95, 0, 1);
    return FALSE;
}

static int bar_hit(double x, double y) {
    int i;
    if (y < 8 || y > 52) return -1;
    for (i = 0; i < B_N; i++) { double bx, bw; bar_rect(i, &bx, &bw); if (x >= bx && x <= bx + bw) return i; }
    return -1;
}

static gboolean bar_motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    int h = bar_hit(e->x, e->y);
    (void)w; (void)u;
    if (h != bar_hot) { bar_hot = h; gtk_widget_queue_draw(bar_area); }
    return TRUE;
}

enum { O_T0 = 1, O_T5, O_T10, O_SAVE, O_CLIP, O_THUMB, O_CURSOR, O_AUDIO, O_SOUND, O_FOLDER };

static void options_done(int id, gpointer u) {
    (void)u;
    switch (id) {
    case O_T0: cfg_set_num("shot.timer", 0); break;
    case O_T5: cfg_set_num("shot.timer", 5); break;
    case O_T10: cfg_set_num("shot.timer", 10); break;
    case O_SAVE: cfg_set_bool("shot.save", 1); break;
    case O_CLIP: cfg_set_bool("shot.save", 0); break;
    case O_THUMB: cfg_set_bool("shot.thumbnail", !cfg_bool("shot.thumbnail", 1)); break;
    case O_CURSOR: cfg_set_bool("shot.cursor", !cfg_bool("shot.cursor", 0)); break;
    case O_AUDIO: cfg_set_bool("shot.audio", !cfg_bool("shot.audio", 0)); break;
    case O_SOUND: cfg_set_bool("shot.sound", !cfg_bool("shot.sound", 1)); break;
    case O_FOLDER: { char *d = folder(0), *q = g_shell_quote(d), *c = g_strdup_printf("xdg-open %s", q); run(c); g_free(c); g_free(q); g_free(d); bar_close(); return; }
    }
    if (bar_area) gtk_widget_queue_draw(bar_area);
}

static void options(void) {
    int t = (int)cfg_num("shot.timer", 0), save = cfg_bool("shot.save", 1);
    MenuItem m[] = {
        { "Save to", 0, MENU_HEAD, NULL },
        { "Screenshots folder", O_SAVE, save ? MENU_CHECK : 0, NULL },
        { "Clipboard only", O_CLIP, save ? 0 : MENU_CHECK, NULL },
        { NULL, 0, MENU_SEP, NULL },
        { "Timer", 0, MENU_HEAD, NULL },
        { "None", O_T0, t == 0 ? MENU_CHECK : 0, NULL },
        { "5 Seconds", O_T5, t == 5 ? MENU_CHECK : 0, NULL },
        { "10 Seconds", O_T10, t == 10 ? MENU_CHECK : 0, NULL },
        { NULL, 0, MENU_SEP, NULL },
        { "Options", 0, MENU_HEAD, NULL },
        { "Show Floating Thumbnail", O_THUMB, cfg_bool("shot.thumbnail", 1) ? MENU_CHECK : 0, NULL },
        { "Show Mouse Pointer", O_CURSOR, cfg_bool("shot.cursor", 0) ? MENU_CHECK : 0, NULL },
        { "Record Microphone", O_AUDIO, cfg_bool("shot.audio", 0) ? MENU_CHECK : 0, NULL },
        { "Shutter Sound", O_SOUND, cfg_bool("shot.sound", 1) ? MENU_CHECK : 0, NULL },
        { NULL, 0, MENU_SEP, NULL },
        { "Open Screenshots Folder", O_FOLDER, 0, NULL },
    };
    GdkMonitor *mon = gdk_display_get_monitor_at_window(gdk_display_get_default(), gtk_widget_get_window(bar_win));
    GdkRectangle g;
    gdk_monitor_get_geometry(mon, &g);
    menu_popup(mon, g.width / 2 - (BAR_W - 52) / 2 + 340, g.height - 40 - BAR_H - 24 - 8, 1, m, G_N_ELEMENTS(m), options_done, NULL, NULL);
}

static gboolean bar_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    int h = bar_hit(e->x, e->y);
    (void)w; (void)u;
    if (e->type != GDK_BUTTON_PRESS || e->button != 1) return TRUE;
    switch (h) {
    case B_FULL: bar_close(); capture("full"); break;
    case B_WINDOW: bar_close(); capture("window"); break;
    case B_AREA: bar_close(); capture("area"); break;
    case B_TEXT: bar_close(); text_grab(); break;
    case B_REC_FULL: bar_close(); record("full"); break;
    case B_REC_AREA: bar_close(); record("area"); break;
    case B_OPTIONS: options(); break;
    case B_CLOSE: bar_close(); break;
    }
    return TRUE;
}

static gboolean bar_key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Escape) bar_close();
    else if (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) { bar_close(); capture("area"); }
    return TRUE;
}

static void toolbar(void) {
    if (bar_win) { bar_close(); return; }
    bar_win = layer_window("glassd-shotbar", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_anchor(GTK_WINDOW(bar_win), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(bar_win), GTK_LAYER_SHELL_EDGE_BOTTOM, 40);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(bar_win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(bar_win), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    bar_area = gtk_drawing_area_new();
    gtk_widget_set_size_request(bar_area, BAR_W - 52, BAR_H + 24);
    gtk_widget_add_events(bar_area, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(bar_area, "draw", G_CALLBACK(bar_draw), NULL);
    g_signal_connect(bar_area, "motion-notify-event", G_CALLBACK(bar_motion), NULL);
    g_signal_connect(bar_area, "button-press-event", G_CALLBACK(bar_press), NULL);
    g_signal_connect(bar_win, "key-press-event", G_CALLBACK(bar_key), NULL);
    gtk_container_add(GTK_CONTAINER(bar_win), bar_area);
    gtk_widget_show_all(bar_win);
}

void shot_command(const char *how, const char *arg) {
    if (!how || !strcmp(how, "menu")) { if (rec_pid) record_stop(); else toolbar(); }
    else if (!strcmp(how, "full") || !strcmp(how, "area") || !strcmp(how, "window")) capture(how);
    else if (!strcmp(how, "record")) { if (rec_pid) record_stop(); else record(arg); }
    else if (!strcmp(how, "stop")) record_stop();
}

int shot_recording(void) { return rec_pid != 0; }
