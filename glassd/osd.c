/* Volume and brightness popup: `glassd volume up|down|mute`, `glassd brightness up|down`.
 * It makes the change and shows a glass capsule with a segmented level bar, laid out like MacShell's. */
#include "common.h"

#define OW 256
#define OH 67
#define SEGMENTS 22

static GtkWidget *win, *area;
static double level, alpha;
static int is_sun, muted, leaving, kind;   /* kind: 0 level bar, 1 microphone, 2 caps lock */
static char label[48];
static guint hide_timer, fade_timer;

static void speaker(cairo_t *cr, double x, double y) {
    int i, waves = muted ? 0 : level < 0.34 ? 1 : level < 0.67 ? 2 : 3;
    cairo_move_to(cr, x + 1, y - 4);
    cairo_line_to(cr, x + 5, y - 4);
    cairo_line_to(cr, x + 11, y - 9);
    cairo_line_to(cr, x + 11, y + 9);
    cairo_line_to(cr, x + 5, y + 4);
    cairo_line_to(cr, x + 1, y + 4);
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_set_line_width(cr, 1.8);
    for (i = 0; i < waves; i++) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + 11, y, 4 + i * 4, -G_PI / 3.6, G_PI / 3.6);
        cairo_stroke(cr);
    }
    if (muted) {
        cairo_move_to(cr, x + 15, y - 4); cairo_line_to(cr, x + 23, y + 4);
        cairo_move_to(cr, x + 23, y - 4); cairo_line_to(cr, x + 15, y + 4);
        cairo_stroke(cr);
    }
}

static void sun(cairo_t *cr, double x, double y) {
    int i;
    cairo_arc(cr, x, y, 5, 0, 2 * G_PI);
    cairo_fill(cr);
    cairo_set_line_width(cr, 2);
    for (i = 0; i < 8; i++) {
        double a = i * G_PI / 4;
        cairo_move_to(cr, x + cos(a) * 8, y + sin(a) * 8);
        cairo_line_to(cr, x + cos(a) * 11, y + sin(a) * 11);
        cairo_stroke(cr);
    }
}

static void mic(cairo_t *cr, double x, double y) {
    rrect(cr, x - 5, y - 13, 10, 17, 5);
    cairo_fill(cr);
    cairo_set_line_width(cr, 1.8);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x, y - 3, 9, 0, G_PI);
    cairo_stroke(cr);
    cairo_move_to(cr, x, y + 6); cairo_line_to(cr, x, y + 11);
    cairo_move_to(cr, x - 5, y + 11); cairo_line_to(cr, x + 5, y + 11);
    cairo_stroke(cr);
    if (muted) {
        cairo_set_line_width(cr, 2.2);
        cairo_move_to(cr, x - 11, y - 13); cairo_line_to(cr, x + 11, y + 12);
        cairo_stroke(cr);
    }
}

static void caps(cairo_t *cr, double x, double y) {
    cairo_set_line_width(cr, 1.8);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, x, y - 13);
    cairo_line_to(cr, x + 11, y - 1); cairo_line_to(cr, x + 5, y - 1); cairo_line_to(cr, x + 5, y + 5);
    cairo_line_to(cr, x - 5, y + 5); cairo_line_to(cr, x - 5, y - 1); cairo_line_to(cr, x - 11, y - 1);
    cairo_close_path(cr);
    if (!muted) cairo_fill_preserve(cr);
    cairo_stroke(cr);
    cairo_rectangle(cr, x - 5, y + 9, 10, 3);
    if (!muted) cairo_fill(cr); else cairo_stroke(cr);
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double segw = (OW - 62 - 24 - (SEGMENTS - 1) * 3) / (double)SEGMENTS;
    int i;
    (void)w; (void)u;
    cairo_push_group(cr);
    glass(cr, 0, 0, OW, OH, OH / 2.0, 0.46);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    if (kind) {                                      /* an icon and a word, no bar */
        if (kind == 1) mic(cr, 34, OH / 2.0);
        else caps(cr, 34, OH / 2.0);
        text(cr, label, 64, OH / 2.0 - 9, 14, 600, 0.95, 0, 0);
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha);
        return FALSE;
    }
    if (is_sun) sun(cr, 32, OH / 2.0);
    else speaker(cr, 20, OH / 2.0);
    for (i = 0; i < SEGMENTS; i++) {                 /* the last lit segment is as bright as its share */
        rrect(cr, 62 + i * (segw + 3), OH / 2.0 - 2, segw, 4, 2);
        cairo_set_source_rgba(cr, 1, 1, 1, CLAMP((muted ? 0 : level * SEGMENTS - i) * 0.95, 0.28, 0.95));
        cairo_fill(cr);
    }
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, alpha);
    return FALSE;
}

static gboolean fade(gpointer u) {
    (void)u;
    alpha = CLAMP(alpha + (leaving ? -0.1 : 0.14), 0, 1);
    if (leaving && alpha <= 0) {                     /* gone: nothing stays around between key presses */
        gtk_widget_destroy(win);
        win = area = NULL;
        fade_timer = 0;
        return G_SOURCE_REMOVE;
    }
    gtk_widget_queue_draw(area);
    if (!leaving && alpha >= 1) { fade_timer = 0; return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

static void start_fade(int out) {
    leaving = out;
    if (!fade_timer) fade_timer = g_timeout_add(16, fade, NULL);
}

static gboolean hide(gpointer u) {
    (void)u;
    hide_timer = 0;
    start_fade(1);
    return G_SOURCE_REMOVE;
}

static void show(void) {
    if (!win) {
        win = layer_window("glassd-osd", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);   /* the focused screen, above fullscreen */
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
        gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
        gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, 22);
        gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
        area = gtk_drawing_area_new();
        gtk_widget_set_size_request(area, OW, OH);
        g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
        gtk_container_add(GTK_CONTAINER(win), area);
        alpha = 0;
        gtk_widget_realize(win);
        input_rect(win, 0, 0, 0, 0);                 /* clicks go straight through */
        gtk_widget_show_all(win);
    }
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, 34 + notify_height());   /* under any banners */
    gtk_widget_queue_draw(area);
    start_fade(0);
    if (hide_timer) g_source_remove(hide_timer);
    hide_timer = g_timeout_add(1500, hide, NULL);
}

void osd_command(const char *what, const char *how) {
    int up = how && !strcmp(how, "up"), down = how && !strcmp(how, "down");
    char *out;
    if (!strcmp(what, "mic")) {                      /* glassd mic [mute|show] */
        if (how && !strcmp(how, "mute")) g_free(run_out("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle"));
        out = run_out("wpctl get-volume @DEFAULT_AUDIO_SOURCE@");
        muted = strstr(out, "MUTED") != NULL;
        g_free(out);
        kind = 1;
        g_strlcpy(label, muted ? "Microphone Off" : "Microphone On", sizeof label);
        show();
        return;
    }
    if (!strcmp(what, "caps")) {                     /* the bind fires on release, after the state changed */
        JsonNode *d = hypr_json("j/devices");
        JsonArray *kb = d && JSON_NODE_HOLDS_OBJECT(d) ? json_object_get_array_member(json_node_get_object(d), "keyboards") : NULL;
        guint i;
        int on = 0;
        for (i = 0; kb && i < json_array_get_length(kb); i++) {
            JsonObject *k = json_array_get_object_element(kb, i);
            on |= json_object_get_boolean_member_with_default(k, "capsLock", FALSE);
        }
        if (d) json_node_unref(d);
        muted = !on;
        kind = 2;
        g_strlcpy(label, on ? "Caps Lock On" : "Caps Lock Off", sizeof label);
        show();
        return;
    }
    kind = 0;
    if (!strcmp(what, "volume")) {
        const char *s;
        if (up || down) {                            /* changing the volume also unmutes */
            g_free(run_out("wpctl set-mute @DEFAULT_AUDIO_SINK@ 0"));
            g_free(run_out(up ? "wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+" : "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-"));
        } else if (how && !strcmp(how, "mute")) g_free(run_out("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle"));
        else return;
        out = run_out("wpctl get-volume @DEFAULT_AUDIO_SINK@");      /* "Volume: 0.45 [MUTED]" */
        if ((s = strchr(out, ' '))) {
            level = CLAMP(g_ascii_strtod(s, NULL), 0, 1);
            muted = strstr(out, "MUTED") != NULL;
            is_sun = 0;
            show();
        }
        g_free(out);
    } else if (!strcmp(what, "brightness") && (up || down)) {
        char **f;
        out = run_out(up ? "brightnessctl -m -c backlight -e4 -n2 set 5%+" : "brightnessctl -m -c backlight -e4 -n2 set 5%-");
        f = g_strsplit(out, ",", -1);                /* device,class,raw,percent%,max */
        if (g_strv_length(f) >= 5) {
            level = CLAMP(atof(f[3]) / 100, 0, 1);
            muted = 0;
            is_sun = 1;
            show();
        }
        g_strfreev(f);
        g_free(out);
    }
}
