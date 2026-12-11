/* Shared drawing, layer-shell windows and Hyprland IPC. */
#include "common.h"
#include <gio/gunixsocketaddress.h>

void rrect(cairo_t *cr, double x, double y, double w, double h, double r) {
    if (r > h / 2) r = h / 2;
    if (r > w / 2) r = w / 2;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
}

/* Liquid glass, glass.strength 0..1: a clear slab whose curved edge gathers light. The inner band is bright
 * where light comes in (top left) and again where it leaves (bottom right), a dark hairline defines the edge,
 * a specular rim and a glint sit on the lit corner, and the body stays nearly clear. Blur is the compositor's. */
static void liquid(cairo_t *cr, double x, double y, double w, double h, double r, double tint, double s) {
    cairo_pattern_t *p;
    double band = MIN(MIN(w, h) / 2.0, 6 + 16 * s), d = MIN(w, h * 2.2);
    int i, n;
    if (r > MIN(w, h) / 2) r = MIN(w, h) / 2;
    cairo_save(cr);
    rrect(cr, x, y, w, h, r);
    cairo_set_source_rgba(cr, 0.10, 0.14, 0.22, CLAMP(tint * 0.86 * cfg_num("glass.tint", 1.0) * (1 - 0.6 * s), 0.06, 0.92));
    cairo_fill_preserve(cr);
    cairo_clip(cr);

    /* the body: brighter toward the top, a little light pooled at the bottom, clear in between */
    p = cairo_pattern_create_linear(x, y, x, y + h);
    cairo_pattern_add_color_stop_rgba(p, 0.00, 1, 1, 1, 0.05 + 0.12 * s);
    cairo_pattern_add_color_stop_rgba(p, 0.45, 1, 1, 1, 0.0);
    cairo_pattern_add_color_stop_rgba(p, 1.00, 1, 1, 1, 0.03 + 0.07 * s);
    cairo_set_source(cr, p);
    cairo_paint(cr);
    cairo_pattern_destroy(p);

    /* the lens: concentric rings that fade inward, lit along the diagonal and shadowed across it */
    n = MAX(4, (int)band);
    for (i = 0; i < n; i++) {
        double t = (double)i / n, a = (0.10 + 0.30 * s) * (1 - t) * (1 - t) * (1 - t);
        p = cairo_pattern_create_linear(x, y, x + d, y + d * h / MAX(w, 1) + h * 0.5);
        cairo_pattern_add_color_stop_rgba(p, 0.00, 1, 1, 1, a);
        cairo_pattern_add_color_stop_rgba(p, 0.30, 0.86, 0.93, 1, a * 0.55);
        cairo_pattern_add_color_stop_rgba(p, 0.55, 0.70, 0.80, 0.95, a * 0.35);
        cairo_pattern_add_color_stop_rgba(p, 0.80, 0.86, 0.93, 1, a * 0.60);
        cairo_pattern_add_color_stop_rgba(p, 1.00, 1, 1, 1, a * 0.90);
        rrect(cr, x + i, y + i, w - 2 * i, h - 2 * i, MAX(r - i, 0));
        cairo_set_source(cr, p);
        cairo_set_line_width(cr, 1.4);
        cairo_stroke(cr);
        cairo_pattern_destroy(p);
    }

    /* thickness: a soft shadow inside the lower edge */
    p = cairo_pattern_create_linear(x, y + h - band, x, y + h);
    cairo_pattern_add_color_stop_rgba(p, 0, 0, 0, 0, 0);
    cairo_pattern_add_color_stop_rgba(p, 1, 0.02, 0.04, 0.10, 0.06 + 0.12 * s);
    cairo_set_source(cr, p);
    cairo_paint(cr);
    cairo_pattern_destroy(p);

    /* the glint: a streak along the top edge, strongest toward the lit corner */
    p = cairo_pattern_create_linear(x, y, x + w, y);
    cairo_pattern_add_color_stop_rgba(p, 0.00, 1, 1, 1, 0.16 + 0.34 * s);
    cairo_pattern_add_color_stop_rgba(p, MIN(0.5, 120 / MAX(w, 1)), 1, 1, 1, 0.05 + 0.10 * s);
    cairo_pattern_add_color_stop_rgba(p, 1.00, 1, 1, 1, 0.0);
    {
        cairo_pattern_t *m = cairo_pattern_create_linear(x, y, x, y + MIN(h * 0.45, band * 1.3));
        cairo_pattern_add_color_stop_rgba(m, 0, 0, 0, 0, 1);
        cairo_pattern_add_color_stop_rgba(m, 0.25, 0, 0, 0, 0.6);
        cairo_pattern_add_color_stop_rgba(m, 1, 0, 0, 0, 0);
        cairo_set_source(cr, p);
        cairo_mask(cr, m);
        cairo_pattern_destroy(m);
    }
    cairo_pattern_destroy(p);
    cairo_restore(cr);

    /* edge definition against bright backdrops, then the specular rim */
    rrect(cr, x + 0.5, y + 0.5, w - 1, h - 1, MAX(r - 0.5, 0));
    cairo_set_source_rgba(cr, 0.02, 0.04, 0.10, 0.10 + 0.16 * s);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);
    rrect(cr, x + 1.1, y + 1.1, w - 2.2, h - 2.2, MAX(r - 1.1, 0));
    p = cairo_pattern_create_linear(x, y, x + d, y + d * h / MAX(w, 1) + h * 0.5);
    cairo_pattern_add_color_stop_rgba(p, 0.00, 1, 1, 1, 0.65 + 0.35 * s);
    cairo_pattern_add_color_stop_rgba(p, 0.20, 1, 1, 1, 0.30 + 0.20 * s);
    cairo_pattern_add_color_stop_rgba(p, 0.45, 0.9, 0.95, 1, 0.06);
    cairo_pattern_add_color_stop_rgba(p, 0.62, 0.9, 0.95, 1, 0.06);
    cairo_pattern_add_color_stop_rgba(p, 0.85, 1, 1, 1, 0.28 + 0.22 * s);
    cairo_pattern_add_color_stop_rgba(p, 1.00, 1, 1, 1, 0.55 + 0.35 * s);
    cairo_set_source(cr, p);
    cairo_set_line_width(cr, 1.0 + 0.6 * s);
    cairo_stroke(cr);
    cairo_pattern_destroy(p);
}

/* glass.liquid off: the plain frosted look, a tinted pane with a faint sheen and rim */
void glass(cairo_t *cr, double x, double y, double w, double h, double r, double tint) {
    cairo_pattern_t *p;
    int i;
    if (cfg_bool("glass.liquid", 1)) { liquid(cr, x, y, w, h, r, tint, CLAMP(cfg_num("glass.strength", 0.6), 0, 1)); return; }
    cairo_save(cr);
    rrect(cr, x, y, w, h, r);
    cairo_set_source_rgba(cr, 0.10, 0.15, 0.25, CLAMP(tint * 0.86 * cfg_num("glass.tint", 1.0), 0.07, 0.92));
    cairo_fill_preserve(cr);
    p = cairo_pattern_create_linear(x, y, x + MIN(w, h * 2), y + h);
    cairo_pattern_add_color_stop_rgba(p, 0.00, 1, 1, 1, 0.13);
    cairo_pattern_add_color_stop_rgba(p, 0.32, 1, 1, 1, 0.025);
    cairo_pattern_add_color_stop_rgba(p, 0.68, 1, 1, 1, 0.00);
    cairo_pattern_add_color_stop_rgba(p, 1.00, 1, 1, 1, 0.08);
    cairo_set_source(cr, p);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(p);

    cairo_clip(cr);                                   /* inner glow stays inside the slab */
    for (i = 6; i >= 1; i--) {
        rrect(cr, x, y, w, h, r);
        cairo_set_source_rgba(cr, 0.90, 0.96, 1, 0.017);
        cairo_set_line_width(cr, i * 2.2);
        cairo_stroke(cr);
    }
    cairo_restore(cr);

    rrect(cr, x + 0.6, y + 0.6, w - 1.2, h - 1.2, r - 0.6);
    p = cairo_pattern_create_linear(x, y, x + MIN(w, h * 3), y + h);
    cairo_pattern_add_color_stop_rgba(p, 0.00, 1, 1, 1, 0.72);
    cairo_pattern_add_color_stop_rgba(p, 0.22, 0.92, 0.97, 1, 0.24);
    cairo_pattern_add_color_stop_rgba(p, 0.52, 0.85, 0.92, 1, 0.08);
    cairo_pattern_add_color_stop_rgba(p, 0.82, 0.92, 0.97, 1, 0.24);
    cairo_pattern_add_color_stop_rgba(p, 1.00, 1, 1, 1, 0.55);
    cairo_set_source(cr, p);
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);
    cairo_pattern_destroy(p);
}

/* y is the top of the line; align: 0 left, 1 centred on x, 2 right edge at x */
void text(cairo_t *cr, const char *s, double x, double y, double size, int weight, double alpha, double maxw, int align) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
    int tw, th;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_font_description_set_weight(f, weight);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, s ? s : "", -1);
    if (maxw > 0) {
        pango_layout_set_width(l, maxw * PANGO_SCALE);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        pango_layout_set_single_paragraph_mode(l, TRUE);
    }
    pango_layout_get_pixel_size(l, &tw, &th);
    if (align == 1) x -= (maxw > 0 ? maxw : tw) / 2.0;
    if (align == 2) x -= (maxw > 0 ? maxw : tw);
    if (maxw > 0 && align == 1) pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.30 * alpha);
    cairo_move_to(cr, x, y + 1);
    pango_cairo_show_layout(cr, l);
    cairo_set_source_rgba(cr, 1, 1, 1, alpha);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
}

static gboolean clear_bg(GtkWidget *w, cairo_t *cr, gpointer d) {
    (void)w; (void)d;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    return FALSE;
}

GtkWidget *layer_window(const char *ns, GdkMonitor *mon, GtkLayerShellLayer layer) {
    GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    GdkVisual *v = gdk_screen_get_rgba_visual(gdk_screen_get_default());
    if (v) gtk_widget_set_visual(w, v);
    gtk_widget_set_app_paintable(w, TRUE);
    g_signal_connect(w, "draw", G_CALLBACK(clear_bg), NULL);
    gtk_layer_init_for_window(GTK_WINDOW(w));
    gtk_layer_set_namespace(GTK_WINDOW(w), ns);
    gtk_layer_set_layer(GTK_WINDOW(w), layer);
    if (mon) gtk_layer_set_monitor(GTK_WINDOW(w), mon);
    return w;
}

void input_rect(GtkWidget *win, int x, int y, int w, int h) {
    cairo_rectangle_int_t r = { x, y, w, h };
    cairo_region_t *reg = cairo_region_create_rectangle(&r);
    gtk_widget_input_shape_combine_region(win, reg);
    cairo_region_destroy(reg);
}

char *hypr(const char *request) {
    const char *sig = g_getenv("HYPRLAND_INSTANCE_SIGNATURE");
    char *path, buf[4096];
    GString *out;
    GSocketClient *client;
    GSocketAddress *addr;
    GSocketConnection *conn;
    gssize n;
    if (!sig) return NULL;
    path = g_strdup_printf("%s/hypr/%s/.socket.sock", g_get_user_runtime_dir(), sig);
    client = g_socket_client_new();
    addr = g_unix_socket_address_new(path);
    conn = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, NULL);
    g_object_unref(addr);
    g_object_unref(client);
    g_free(path);
    if (!conn) return NULL;
    g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(conn)), request, strlen(request), NULL, NULL, NULL);
    out = g_string_new(NULL);
    while ((n = g_input_stream_read(g_io_stream_get_input_stream(G_IO_STREAM(conn)), buf, sizeof buf, NULL, NULL)) > 0)
        g_string_append_len(out, buf, n);
    g_object_unref(conn);
    return g_string_free(out, FALSE);
}

JsonNode *hypr_json(const char *request) {
    char *s = hypr(request);
    JsonNode *n = s ? json_from_string(s, NULL) : NULL;
    g_free(s);
    return n;
}

void hypr_dispatch(const char *what) {
    char *req = g_strdup_printf("dispatch %s", what);
    g_free(hypr(req));
    g_free(req);
}

/* ---- one shell on every Hyprland ----
 * Hyprland with a Lua config (hyprland.lua) takes Lua dispatchers: hl.dsp.focus({ ... }).
 * Older Hyprland, and any setup on hyprland.conf, takes the classic form: focuswindow address:0x...
 * Ask the running compositor once which one it speaks. GLASSD_HYPR=lua or =classic overrides. */
int hypr_is_lua(void) {
    static int lua = -1;
    if (lua < 0) {
        const char *env = g_getenv("GLASSD_HYPR");
        char *r;
        if (env && *env) return lua = !g_strcmp0(env, "lua");
        r = hypr("dispatch hl.dsp.no_op()");
        if (!r) {                                  /* no answer yet: guess from the config, ask again next time */
            char *p = g_build_filename(g_get_user_config_dir(), "hypr/hyprland.lua", NULL);
            int guess = g_file_test(p, G_FILE_TEST_EXISTS);
            g_free(p);
            return guess;
        }
        lua = g_str_has_prefix(g_strstrip(r), "ok");
        g_free(r);
    }
    return lua;
}

static void hy(const char *lua, const char *classic) { hypr_dispatch(hypr_is_lua() ? lua : classic); }

static int numeric(const char *s) {
    if (!s || !*s) return 0;
    for (; *s; s++) if (!g_ascii_isdigit(*s) && *s != '-') return 0;
    return 1;
}

void hy_focus_window(const char *addr) {
    char *l = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", addr), *c = g_strdup_printf("focuswindow address:%s", addr);
    hy(l, c);
    g_free(l); g_free(c);
}

void hy_focus_workspace(const char *ws) {
    char *l = g_strdup_printf(numeric(ws) ? "hl.dsp.focus({ workspace = %s })" : "hl.dsp.focus({ workspace = '%s' })", ws);
    char *c = g_strdup_printf("workspace %s", ws);
    hy(l, c);
    g_free(l); g_free(c);
}

/* follow: 1 go along, 0 stay, -1 Hyprland's default (which goes along) */
void hy_move_window(const char *ws, int follow) {
    char *l = g_strdup_printf(numeric(ws) ? "hl.dsp.window.move({ workspace = %s%s })" : "hl.dsp.window.move({ workspace = '%s'%s })",
                              ws, follow < 0 ? "" : follow ? ", follow = true" : ", follow = false");
    char *c = g_strdup_printf("%s %s", follow == 0 ? "movetoworkspacesilent" : "movetoworkspace", ws);
    hy(l, c);
    g_free(l); g_free(c);
}

void hy_move_window_id(gint64 ws, int follow) {
    char *s = g_strdup_printf("%" G_GINT64_FORMAT, ws);
    hy_move_window(s, follow);
    g_free(s);
}

void hy_close(void)        { hy("hl.dsp.window.close()", "killactive"); }
void hy_exit(void)         { hy("hl.dsp.exit()", "exit"); }
void hy_float_toggle(void) { hy("hl.dsp.window.float({ action = \"toggle\" })", "togglefloating"); }
void hy_pin(void)          { hy("hl.dsp.window.pin()", "pin"); }
void hy_to_top(void)       { hy("hl.dsp.window.bring_to_top()", "alterzorder top"); }
void hy_maximize(void)     { hy("hl.dsp.window.fullscreen({ mode = \"maximized\" })", "fullscreen 1"); }
void hy_dpms(int on)       { hy(on ? "hl.dsp.dpms({ action = \"on\" })" : "hl.dsp.dpms({ action = \"off\" })", on ? "dpms on" : "dpms off"); }

/* the same, as a shell command for other programs to run (hypridle, sh -c) */
char *hy_dpms_cmd(int on) {
    if (hypr_is_lua()) return g_strdup_printf("hyprctl dispatch 'hl.dsp.dpms({ action = \"%s\" })'", on ? "on" : "off");
    return g_strdup_printf("hyprctl dispatch dpms %s", on ? "on" : "off");
}

void run(const char *cmd) {
    const char *argv[] = { "/bin/sh", "-c", cmd, NULL };
    g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
}

char *run_out(const char *cmd) {
    const char *argv[] = { "/bin/sh", "-c", cmd, NULL };
    char *out = NULL;
    if (!g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, NULL, NULL))
        return g_strdup("");
    return g_strstrip(out);
}

JsonNode *load_json(const char *rel) {
    char *path = g_build_filename(g_get_home_dir(), rel, NULL), *data = NULL;
    JsonNode *n = NULL;
    if (g_file_get_contents(path, &data, NULL, NULL)) n = json_from_string(data, NULL);
    g_free(data);
    g_free(path);
    return n;
}
