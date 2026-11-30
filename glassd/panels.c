/* Control centre (tile grid) and the Spotlight-style app grid. Created on open, destroyed on close. */
#include "common.h"

#define CW 336
#define CELL 72.0
#define GAP 10.0

enum { T_WIFI, T_BT, T_AIR, T_AWAKE, T_SHOT, T_NIGHT, T_FOCUS, T_LOCK, T_MEDIA, T_DISPLAY, T_SOUND, T_N };
typedef struct { int id, col, row, w, h; const char *label, *glyph; int on; char sub[64]; } Tile;

static Tile tiles[T_N] = {
    { T_WIFI,   0, 0, 2, 1, "Wi-Fi",      "\xef\x87\xab", 0, "" },
    { T_MEDIA,  2, 0, 2, 2, "Not Playing","\xef\x80\x81", 0, "" },
    { T_BT,     0, 1, 2, 1, "Bluetooth",  "\xef\x8a\x94", 0, "" },
    { T_AIR,    0, 2, 1, 1, "Airplane",   "\xef\x81\xb2", 0, "" },
    { T_AWAKE,  1, 2, 1, 1, "Awake",      "\xef\x83\xb4", 0, "" },
    { T_SHOT,   2, 2, 2, 1, "Screenshot", "\xef\x80\xb0", 0, "" },
    { T_NIGHT,  0, 3, 2, 1, "Night Shift","\xef\x86\x86", 0, "" },
    { T_LOCK,   2, 3, 2, 1, "Lock",       "\xef\x80\xa3", 0, "" },
    { T_DISPLAY,0, 4, 4, 1, "Display",    "\xef\x86\x85", 0, "" },
    { T_SOUND,  0, 5, 4, 1, "Sound",      "\xef\x80\xa8", 0, "" },
    { T_FOCUS,  0, 6, 4, 1, "Focus",      "\xef\x86\x86", 0, "" },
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
    s = run_out("bluetoothctl show | grep -c 'Powered: yes'"); tiles[2].on = atoi(s) > 0; set_sub(2, tiles[2].on ? "On" : "Off"); g_free(s);
    s = run_out("rfkill -n -o SOFT | grep -vc '^blocked'"); tiles[3].on = atoi(s) == 0; g_free(s);
    s = run_out("pgrep -f '^systemd-inhibit --what=idle --who=glassd' >/dev/null && echo 1"); tiles[4].on = *s == '1'; g_free(s);
    s = run_out("pgrep -x hyprsunset >/dev/null && echo 1"); tiles[6].on = *s == '1'; set_sub(6, tiles[6].on ? "On" : "Off"); g_free(s);
    s = run_out("brightnessctl -m -c backlight | cut -d, -f4 | tr -d %"); level_display = atof(s) / 100; g_free(s);
    s = run_out("wpctl get-volume @DEFAULT_AUDIO_SINK@ | awk '{print $2}'"); level_sound = MIN(1.0, atof(s)); g_free(s);
    s = run_out("playerctl metadata title 2>/dev/null"); set_sub(1, s); g_free(s);
    tiles[10].on = notify_dnd_get();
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
        pango_font_description_set_absolute_size(f, 15 * PANGO_SCALE);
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

static gboolean cc_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    int i, H = gtk_widget_get_allocated_height(w);
    GList *n;
    double ny = 8 + 7 * (CELL + GAP) + 4;
    (void)u;
    for (i = 0; i < T_N; i++) {
        Tile *t = &tiles[i];
        double x, y, tw, th;
        tile_rect(t, &x, &y, &tw, &th);
        glass(cr, x, y, tw, th, t->w == 1 ? 36 : 24, 0.46);
        if (t->id == T_DISPLAY || t->id == T_SOUND) {
            double v = t->id == T_DISPLAY ? level_display : level_sound, bx = x + 14, by = y + 38, bw = tw - 28;
            text(cr, t->label, x + 16, y + 11, 13, 600, 0.96, 0, 0);
            rrect(cr, bx, by, bw, 22, 11);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.18);
            cairo_fill(cr);
            rrect(cr, bx, by, 22 + (bw - 22) * v, 22, 11);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.94);
            cairo_fill(cr);
        } else if (t->id == T_MEDIA) {
            circle(cr, x + tw / 2, y + 40, 24, 0, t->glyph);
            text(cr, *t->sub ? t->sub : t->label, x + tw / 2, y + 76, 13, 600, 0.96, tw - 20, 1);
            circle(cr, x + tw / 2 - 46, y + 126, 15, 0, "\xef\x81\x88");
            circle(cr, x + tw / 2, y + 126, 15, 0, "\xef\x81\x8b");
            circle(cr, x + tw / 2 + 46, y + 126, 15, 0, "\xef\x81\x91");
        } else if (t->w == 1) {
            circle(cr, x + tw / 2, y + th / 2, 20, t->on, t->glyph);
        } else {
            circle(cr, x + 32, y + th / 2, 19, t->on, t->glyph);
            text(cr, t->label, x + 60, y + (*t->sub ? th / 2 - 17 : th / 2 - 9), 13, 600, 0.97, tw - 68, 0);
            if (*t->sub) text(cr, t->sub, x + 60, y + th / 2 + 2, 11.5, 500, 0.60, tw - 68, 0);
        }
    }
    for (n = notify_history(); n && ny + 62 < H; n = n->next, ny += 66) {
        char **p = g_strsplit(n->data, "\n", 2);
        glass(cr, 8, ny, CW - 16, 58, 18, 0.46);
        text(cr, p[0], 24, ny + 11, 12.5, 600, 0.96, CW - 48, 0);
        text(cr, p[1] ? p[1] : "", 24, ny + 30, 12, 400, 0.75, CW - 48, 0);
        g_strfreev(p);
    }
    return FALSE;
}

static void cc_close(void) {
    if (cc_win) { gtk_widget_destroy(cc_win); gtk_widget_destroy(cc_back); cc_win = cc_back = cc_area = NULL; dragging = -1; }
}

static void slide(int i, double ex) {
    static gint64 last;
    double x, y, w, h, v;
    char cmd[128];
    tile_rect(&tiles[i], &x, &y, &w, &h);
    v = CLAMP((ex - x - 25) / (w - 50), 0, 1);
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
        case T_BT:    t->on ^= 1; run(t->on ? "bluetoothctl power on" : "bluetoothctl power off"); set_sub(i, t->on ? "On" : "Off"); break;
        case T_AIR:   t->on ^= 1; run(t->on ? "rfkill block all" : "rfkill unblock all"); break;
        case T_AWAKE: t->on ^= 1; run(t->on ? "setsid -f systemd-inhibit --what=idle --who=glassd --why=KeepAwake sleep infinity"
                                            : "pkill -f '^systemd-inhibit --what=idle --who=glassd'"); break;
        case T_NIGHT: t->on ^= 1; run(t->on ? "setsid -f hyprsunset -t 4000" : "pkill -x hyprsunset"); set_sub(i, t->on ? "On" : "Off"); break;
        case T_FOCUS: t->on ^= 1; notify_dnd_set(t->on); set_sub(i, t->on ? "On" : "Off"); break;
        case T_SHOT:  cc_close(); run("sleep 0.3; slurp | grim -g - - | wl-copy"); return TRUE;
        case T_LOCK:  cc_close(); run("~/.config/macshell/hypr/shell.sh lock"); return TRUE;
        case T_MEDIA:
            if (e->y > y + 105) run(e->x < x + w / 2 - 23 ? "playerctl previous" : e->x > x + w / 2 + 23 ? "playerctl next" : "playerctl play-pause");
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
    gtk_widget_set_size_request(cc_area, CW, 8 + 7 * (CELL + GAP) + 4 + MIN(3, (int)g_list_length(notify_history())) * 66);
    gtk_widget_add_events(cc_area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK);
    g_signal_connect(cc_area, "draw", G_CALLBACK(cc_draw), NULL);
    g_signal_connect(cc_area, "button-press-event", G_CALLBACK(cc_press), NULL);
    g_signal_connect(cc_area, "motion-notify-event", G_CALLBACK(cc_motion), NULL);
    g_signal_connect(cc_area, "button-release-event", G_CALLBACK(cc_release), NULL);
    g_signal_connect(cc_win, "key-press-event", G_CALLBACK(cc_key), NULL);
    gtk_container_add(GTK_CONTAINER(cc_win), cc_area);
    gtk_widget_show_all(cc_win);
}

/* ---------------- app grid ---------------- */
#define SW 480
#define SH 390
static GtkWidget *sp_win, *sp_flow, *sp_entry;

static void sp_close(void) { if (sp_win) { gtk_widget_destroy(sp_win); sp_win = NULL; } }

static void launch(GtkFlowBoxChild *c) {
    GAppInfo *a = g_object_get_data(G_OBJECT(c), "app");
    if (a) {
        GdkAppLaunchContext *ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
        g_app_info_launch(a, NULL, G_APP_LAUNCH_CONTEXT(ctx), NULL);
        g_object_unref(ctx);
    }
    sp_close();
}

static void activated(GtkFlowBox *f, GtkFlowBoxChild *c, gpointer u) { (void)f; (void)u; launch(c); }

static gboolean visible(GtkFlowBoxChild *c, gpointer u) {
    GAppInfo *a = g_object_get_data(G_OBJECT(c), "app");
    const char *q = gtk_entry_get_text(GTK_ENTRY(sp_entry));
    char *n, *k;
    gboolean r;
    (void)u;
    if (!*q) return TRUE;
    n = g_utf8_casefold(g_app_info_get_display_name(a), -1);
    k = g_utf8_casefold(q, -1);
    r = strstr(n, k) != NULL;
    g_free(n);
    g_free(k);
    return r;
}

static void changed(GtkEditable *e, gpointer u) { (void)e; (void)u; gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(sp_flow)); }

static void enter_key(GtkEntry *e, gpointer u) {
    GList *l, *kids = gtk_container_get_children(GTK_CONTAINER(sp_flow));
    (void)e; (void)u;
    for (l = kids; l; l = l->next)
        if (visible(l->data, NULL)) { launch(l->data); break; }
    g_list_free(kids);
}

static gboolean sp_key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)w; (void)u; if (e->keyval == GDK_KEY_Escape) { sp_close(); return TRUE; } return FALSE; }

static gboolean sp_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    (void)u;
    glass(cr, 0, 0, gtk_widget_get_allocated_width(w), gtk_widget_get_allocated_height(w), 22, 0.55);
    return FALSE;
}

static int by_name(gconstpointer a, gconstpointer b) { return g_utf8_collate(g_app_info_get_display_name((GAppInfo *)a), g_app_info_get_display_name((GAppInfo *)b)); }

void spot_toggle(void) {
    static GtkCssProvider *css;
    GtkWidget *frame, *box, *scroll;
    GList *apps, *l;
    if (sp_win) { sp_close(); return; }
    if (!css) {
        css = gtk_css_provider_new();
        gtk_css_provider_load_from_data(css,
            "#spot, #spot * { font-family: 'Open Runde', Inter, sans-serif; color: rgba(255,255,255,0.94); background: transparent; border: none; box-shadow: none; text-shadow: none; }"
            "#spot entry { font-size: 17px; padding: 8px 6px; border-bottom: 1px solid rgba(255,255,255,0.18); caret-color: white; }"
            "#spot flowboxchild { border-radius: 14px; padding: 8px 2px; }"
            "#spot flowboxchild:hover, #spot flowboxchild:selected { background-color: rgba(255,255,255,0.14); }"
            "#spot label { font-size: 11px; }", -1, NULL);
        gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), 800);
    }
    sp_win = layer_window("glassd-spot", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_widget_set_name(sp_win, "spot");
    gtk_layer_set_keyboard_mode(GTK_WINDOW(sp_win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    frame = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(frame), FALSE);
    g_signal_connect(frame, "draw", G_CALLBACK(sp_draw), NULL);
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 14);
    sp_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(sp_entry), "Applications");
    gtk_box_pack_start(GTK_BOX(box), sp_entry, FALSE, FALSE, 0);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    sp_flow = gtk_flow_box_new();
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(sp_flow), 5);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(sp_flow), 5);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(sp_flow), TRUE);
    gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(sp_flow), TRUE);
    gtk_widget_set_valign(sp_flow, GTK_ALIGN_START);
    apps = g_list_sort(g_app_info_get_all(), by_name);
    for (l = apps; l; l = l->next) {
        GAppInfo *a = l->data;
        GtkWidget *child, *v, *img, *lab;
        GIcon *icon;
        if (!g_app_info_should_show(a)) continue;
        child = gtk_flow_box_child_new();
        v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        icon = g_app_info_get_icon(a);
        img = icon ? gtk_image_new_from_gicon(icon, GTK_ICON_SIZE_DIALOG) : gtk_image_new_from_icon_name("application-x-executable", GTK_ICON_SIZE_DIALOG);
        gtk_image_set_pixel_size(GTK_IMAGE(img), 46);
        lab = gtk_label_new(g_app_info_get_display_name(a));
        gtk_label_set_ellipsize(GTK_LABEL(lab), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(lab), 11);
        gtk_box_pack_start(GTK_BOX(v), img, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(v), lab, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(child), v);
        g_object_set_data_full(G_OBJECT(child), "app", g_object_ref(a), g_object_unref);
        gtk_container_add(GTK_CONTAINER(sp_flow), child);
    }
    g_list_free_full(apps, g_object_unref);
    gtk_flow_box_set_filter_func(GTK_FLOW_BOX(sp_flow), visible, NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), sp_flow);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(frame), box);
    gtk_widget_set_size_request(frame, SW, SH);
    gtk_container_add(GTK_CONTAINER(sp_win), frame);
    g_signal_connect(sp_flow, "child-activated", G_CALLBACK(activated), NULL);
    g_signal_connect(sp_entry, "changed", G_CALLBACK(changed), NULL);
    g_signal_connect(sp_entry, "activate", G_CALLBACK(enter_key), NULL);
    g_signal_connect(sp_win, "key-press-event", G_CALLBACK(sp_key), NULL);
    gtk_widget_show_all(sp_win);
    gtk_widget_grab_focus(sp_entry);
}
