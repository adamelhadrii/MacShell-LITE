/* Control centre (tile grid). Created on open, destroyed on close. */
#include "common.h"

#define CW 248
#define CELL 52.0
#define GAP 8.0
#define ROWS 6
#define NH 46              /* a notification in the list */
#define NMAX 2

enum { T_WIFI, T_BT, T_AIR, T_AWAKE, T_SHOT, T_NIGHT, T_FOCUS, T_LOCK, T_MEDIA, T_DISPLAY, T_SOUND, T_LOW, T_REC, T_PICK, T_MIC, T_N };
typedef struct { int id, col, row, w, h; const char *label, *glyph; int on; char sub[64]; } Tile;

static Tile tiles[T_N] = {
    { T_WIFI,   0, 0, 2, 1, "Wi-Fi",      "\xef\x87\xab", 0, "" },
    { T_MEDIA,  0, 2, 4, 1, "Not Playing","\xef\x80\x81", 0, "" },
    { T_BT,     2, 0, 2, 1, "Bluetooth",  "\xef\x8a\x94", 0, "" },
    { T_AIR,    0, 1, 1, 1, "Airplane",   "\xef\x81\xb2", 0, "" },
    { T_AWAKE,  1, 1, 1, 1, "Awake",      "\xef\x83\xb4", 0, "" },
    { T_SHOT,   3, 3, 1, 1, "Screenshot", "\xef\x80\xb0", 0, "" },
    { T_NIGHT,  2, 1, 1, 1, "Night Shift","\xef\x83\xab", 0, "" },
    { T_LOCK,   3, 4, 1, 1, "Lock",       "\xef\x80\xa3", 0, "" },
    { T_DISPLAY,0, 3, 3, 1, "Display",    "\xef\x86\x85", 0, "" },
    { T_SOUND,  0, 4, 3, 1, "Sound",      "\xef\x80\xa8", 0, "" },
    { T_FOCUS,  3, 1, 1, 1, "Focus",      "\xef\x86\x86", 0, "" },
    { T_LOW,    0, 5, 1, 1, "Low Power",  "\xef\x89\x83", 0, "" },
    { T_REC,    1, 5, 1, 1, "Record",     "\xef\x80\xbd", 0, "" },
    { T_PICK,   2, 5, 1, 1, "Color",      "\xef\x87\xbb", 0, "" },
    { T_MIC,    3, 5, 1, 1, "Microphone", "\xef\x84\xb0", 0, "" },
};

static GtkWidget *cc_win, *cc_area, *cc_back;
static double level_display, level_sound;
static int dragging = -1;

static void tile_rect(Tile *t, double *x, double *y, double *w, double *h) {
    *x = 8 + t->col * (CELL + GAP);
    *y = 8 + t->row * (CELL + GAP);
    *w = t->w * CELL + (t->w - 1) * GAP;
    *h = t->h * CELL + (t->h - 1) * GAP;
}

static void set_sub(int i, const char *s) { g_strlcpy(tiles[i].sub, s, sizeof tiles[i].sub); }

/* read once, when the panel opens */
static void read_state(void) {
    char *s;
    s = run_out("nmcli -t -f WIFI g"); tiles[0].on = !strcmp(s, "enabled"); g_free(s);
    s = run_out("nmcli -t -f ACTIVE,SSID dev wifi | sed -n 's/^yes://p' | head -n1");
    set_sub(0, !tiles[0].on ? "Off" : *s ? s : "On"); g_free(s);
    s = run_out("ls /sys/class/bluetooth/hci* >/dev/null 2>&1 && timeout 2 bluetoothctl show | grep -c 'Powered: yes'"); tiles[2].on = atoi(s) > 0; set_sub(2, tiles[2].on ? "On" : "Off"); g_free(s);
    s = run_out("rfkill -n -o SOFT | awk '/^unblocked/{n++} END{print NR?n+0:1}'"); tiles[3].on = atoi(s) == 0; g_free(s);
    s = run_out("pgrep -f '^systemd-inhibit --what=idle --who=glassd' >/dev/null && echo 1"); tiles[4].on = *s == '1'; g_free(s);
    s = run_out("pgrep -x hyprsunset >/dev/null && echo 1"); tiles[6].on = *s == '1'; set_sub(6, tiles[6].on ? "On" : "Off"); g_free(s);
    s = run_out("brightnessctl -m -c backlight | cut -d, -f4 | tr -d %"); level_display = atof(s) / 100; g_free(s);
    s = run_out("wpctl get-volume @DEFAULT_AUDIO_SINK@ | awk '{print $2}'"); level_sound = MIN(1.0, atof(s)); g_free(s);
    s = run_out("playerctl metadata title 2>/dev/null"); set_sub(1, s); g_free(s);
    tiles[10].on = notify_dnd_get();
    tiles[11].on = power_low_get();
    tiles[12].on = shot_recording();
    s = run_out("wpctl get-volume @DEFAULT_AUDIO_SOURCE@"); tiles[14].on = *s && !strstr(s, "MUTED"); g_free(s);
    set_sub(10, tiles[10].on ? "On" : "Off");
}

static void circle(cairo_t *cr, double x, double y, double r, int on, const char *glyph) {
    cairo_arc(cr, x, y, r, 0, 2 * G_PI);
    if (on) { double ar, ag, ab; accent(&ar, &ag, &ab); cairo_set_source_rgba(cr, ar, ag, ab, 0.95); }
    else cairo_set_source_rgba(cr, 1, 1, 1, 0.16);
    cairo_fill(cr);
    {
        PangoLayout *l = pango_cairo_create_layout(cr);
        PangoFontDescription *f = pango_font_description_from_string("Symbols Nerd Font");
        int w, h;
        pango_font_description_set_absolute_size(f, MIN(r * 0.85, 14) * PANGO_SCALE);
        pango_layout_set_font_description(l, f);
        pango_layout_set_text(l, glyph, -1);
        pango_layout_get_pixel_size(l, &w, &h);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_move_to(cr, x - w / 2.0, y - h / 2.0);
        pango_cairo_show_layout(cr, l);
        pango_font_description_free(f);
        g_object_unref(l);
    }
}

/* a slider's track inside its tile */
static void track(double x, double w, double *bx, double *bw) { *bx = x + 38; *bw = w - 50; }

static gboolean cc_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    int i, H = gtk_widget_get_allocated_height(w);
    GList *n;
    double ny = 8 + ROWS * (CELL + GAP);
    (void)u;
    for (i = 0; i < T_N; i++) {
        Tile *t = &tiles[i];
        double x, y, tw, th;
        tile_rect(t, &x, &y, &tw, &th);
        glass(cr, x, y, tw, th, t->w == 1 ? CELL / 2 : 18, 0.46);
        if (t->id == T_DISPLAY || t->id == T_SOUND) {
            double v = t->id == T_DISPLAY ? level_display : level_sound, bx, bw, by = y + th / 2 - 7;
            track(x, tw, &bx, &bw);
            circle(cr, x + 20, y + th / 2, 12, 0, t->glyph);
            rrect(cr, bx, by, bw, 14, 7);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.18);
            cairo_fill(cr);
            rrect(cr, bx, by, 14 + (bw - 14) * v, 14, 7);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.94);
            cairo_fill(cr);
        } else if (t->id == T_MEDIA) {
            text(cr, *t->sub ? t->sub : t->label, x + 16, y + th / 2 - 8, 12, 600, 0.96, tw - 120, 0);
            circle(cr, x + tw - 86, y + th / 2, 13, 0, "\xef\x81\x88");
            circle(cr, x + tw - 55, y + th / 2, 13, 0, "\xef\x81\x8b");
            circle(cr, x + tw - 24, y + th / 2, 13, 0, "\xef\x81\x91");
        } else if (t->w == 1) {
            circle(cr, x + tw / 2, y + th / 2, 16, t->on, t->glyph);
        } else {
            circle(cr, x + 22, y + th / 2, 14, t->on, t->glyph);
            text(cr, t->label, x + 42, y + (*t->sub ? th / 2 - 15 : th / 2 - 8), 11.5, 600, 0.97, tw - 46, 0);
            if (*t->sub) text(cr, t->sub, x + 42, y + th / 2 + 1, 10, 500, 0.60, tw - 48, 0);
        }
    }
    for (n = notify_history(); n && ny + NH <= H; n = n->next, ny += NH + 4) {
        Note *nt = n->data;
        glass(cr, 8, ny, CW - 16, NH, 15, 0.46);
        note_picture(cr, nt, 16, ny + 9, 28);
        text(cr, nt->summary, 52, ny + 7, 11.5, 600, 0.96, CW - 72, 0);
        text(cr, nt->body, 52, ny + 24, 11, 400, 0.75, CW - 72, 0);
    }
    return FALSE;
}

static void cc_close(void) {
    if (cc_win) { gtk_widget_destroy(cc_win); gtk_widget_destroy(cc_back); cc_win = cc_back = cc_area = NULL; dragging = -1; trim_later(); }
}

static void slide(int i, double ex) {
    static gint64 last;
    double x, y, w, h, v;
    char cmd[128];
    tile_rect(&tiles[i], &x, &y, &w, &h);
    {
        double bx, bw;
        track(x, w, &bx, &bw);
        v = CLAMP((ex - bx - 7) / (bw - 14), 0, 1);
    }
    if (tiles[i].id == T_DISPLAY) level_display = v = MAX(v, 0.02);
    else level_sound = v;
    gtk_widget_queue_draw(cc_area);
    if (g_get_monotonic_time() - last < 40000) return;
    last = g_get_monotonic_time();
    if (tiles[i].id == T_DISPLAY) g_snprintf(cmd, sizeof cmd, "brightnessctl -q -c backlight set %d%%", (int)(v * 100));
    else g_snprintf(cmd, sizeof cmd, "wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%%", (int)(v * 100));
    run(cmd);
}

static gboolean cc_press(GtkWidget *gw, GdkEventButton *e, gpointer u) {
    int i;
    (void)gw; (void)u;
    for (i = 0; i < T_N; i++) {
        Tile *t = &tiles[i];
        double x, y, w, h;
        tile_rect(t, &x, &y, &w, &h);
        if (e->x < x || e->x > x + w || e->y < y || e->y > y + h) continue;
        switch (t->id) {
        case T_WIFI:  t->on ^= 1; run(t->on ? "nmcli radio wifi on" : "nmcli radio wifi off"); set_sub(i, t->on ? "On" : "Off"); break;
        case T_BT:    t->on ^= 1; run(t->on ? "rfkill unblock bluetooth; timeout 5 bluetoothctl power on" : "timeout 5 bluetoothctl power off"); set_sub(i, t->on ? "On" : "Off"); break;
        case T_AIR:   t->on ^= 1; run(t->on ? "rfkill block all" : "rfkill unblock all"); break;
        case T_AWAKE: t->on ^= 1; run(t->on ? "setsid -f systemd-inhibit --what=idle --who=glassd --why=KeepAwake sleep infinity"
                                            : "pkill -f '^systemd-inhibit --what=idle --who=glassd'"); break;
        case T_NIGHT: t->on ^= 1; nightshift_set(t->on); set_sub(i, t->on ? "On" : "Off"); break;
        case T_FOCUS: t->on ^= 1; notify_dnd_set(t->on); set_sub(i, t->on ? "On" : "Off"); break;
        case T_SHOT:  cc_close(); shot_command("menu", NULL); return TRUE;
        case T_LOW:   t->on ^= 1; power_low_set(t->on); break;
        case T_REC:   cc_close(); shot_command("record", "full"); return TRUE;
        case T_PICK:  cc_close(); color_pick(); return TRUE;
        case T_MIC:   t->on ^= 1; run("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle"); osd_command("mic", "show"); break;
        case T_LOCK:  cc_close(); run("~/.config/macshell/hypr/shell.sh lock"); return TRUE;
        case T_MEDIA:
            if (e->x > x + w - 102) run(e->x < x + w - 70 ? "playerctl previous" : e->x > x + w - 39 ? "playerctl next" : "playerctl play-pause");
            break;
        default: dragging = i; slide(i, e->x); return TRUE;
        }
        gtk_widget_queue_draw(cc_area);
    }
    return TRUE;
}

static gboolean cc_motion(GtkWidget *w, GdkEventMotion *e, gpointer u) { (void)w; (void)u; if (dragging >= 0) slide(dragging, e->x); return TRUE; }
static gboolean cc_release(GtkWidget *w, GdkEventButton *e, gpointer u) {
    (void)w; (void)u;
    if (dragging >= 0) { g_usleep(45000); slide(dragging, e->x); dragging = -1; }
    return TRUE;
}
static gboolean backdrop(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; cc_close(); return TRUE; }
static gboolean cc_key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)w; (void)u; if (e->keyval == GDK_KEY_Escape) cc_close(); return TRUE; }

void cc_toggle(void) {
    int i;
    if (cc_win) { cc_close(); return; }
    panel_close();
    read_state();
    cc_back = layer_window("glassd-back", NULL, GTK_LAYER_SHELL_LAYER_TOP);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(cc_back), i, TRUE);
    gtk_widget_add_events(cc_back, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(cc_back, "button-press-event", G_CALLBACK(backdrop), NULL);
    gtk_widget_show_all(cc_back);

    cc_win = layer_window("glassd-panel", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_anchor(GTK_WINDOW(cc_win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(cc_win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(cc_win), GTK_LAYER_SHELL_EDGE_RIGHT, 6);
    gtk_layer_set_margin(GTK_WINDOW(cc_win), GTK_LAYER_SHELL_EDGE_TOP, 2);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(cc_win), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    cc_area = gtk_drawing_area_new();
    gtk_widget_set_size_request(cc_area, CW, 8 + ROWS * (CELL + GAP) + MIN(NMAX, (int)g_list_length(notify_history())) * (NH + 4));
    gtk_widget_add_events(cc_area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK);
    g_signal_connect(cc_area, "draw", G_CALLBACK(cc_draw), NULL);
    g_signal_connect(cc_area, "button-press-event", G_CALLBACK(cc_press), NULL);
    g_signal_connect(cc_area, "motion-notify-event", G_CALLBACK(cc_motion), NULL);
    g_signal_connect(cc_area, "button-release-event", G_CALLBACK(cc_release), NULL);
    g_signal_connect(cc_win, "key-press-event", G_CALLBACK(cc_key), NULL);
    gtk_container_add(GTK_CONTAINER(cc_win), cc_area);
    gtk_widget_show_all(cc_win);
}
