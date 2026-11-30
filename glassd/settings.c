/* Settings window, laid out like MacShell's: coloured sidebar on the left, grouped cards on the right. */
#include "common.h"

typedef struct { const char *id, *name, *glyph, *c1, *c2; int gap; } Pane;
static const Pane panes[] = {
    { "wifi",          "Wi-Fi",            "\xef\x87\xab", "#3D9BFF", "#0A6CFF", 0 },
    { "bluetooth",     "Bluetooth",        "\xef\x8a\x94", "#3D9BFF", "#0A6CFF", 0 },
    { "general",       "General",          "\xef\x80\x93", "#8E8E93", "#636366", 1 },
    { "appearance",    "Appearance",       "\xef\x81\x82", "#3A3A3C", "#1C1C1E", 0 },
    { "wallpaper",     "Wallpaper",        "\xef\x80\xbe", "#5AC8FA", "#007AFF", 0 },
    { "displays",      "Displays",         "\xef\x86\x85", "#3D9BFF", "#0A6CFF", 0 },
    { "dock",          "Desktop & Dock",   "\xef\x84\x88", "#2C2C2E", "#1C1C1E", 1 },
    { "menubar",       "Menu Bar",         "\xef\x83\x89", "#3D9BFF", "#0A6CFF", 0 },
    { "widgets",       "Widgets",          "\xef\x80\x89", "#FF9F0A", "#FF7A00", 0 },
    { "notifications", "Notifications",    "\xef\x83\xb3", "#FF5E57", "#E8342A", 1 },
    { "sound",         "Sound",            "\xef\x80\xa8", "#FF5E7E", "#E8344F", 0 },
    { "keyboard",      "Keyboard",         "\xef\x84\x9c", "#A7A7AD", "#7C7C82", 1 },
    { "trackpad",      "Mouse & Trackpad", "\xef\x89\x85", "#A7A7AD", "#7C7C82", 0 },
    { "about",         "About",            "\xef\x81\x9a", "#A7A7AD", "#7C7C82", 1 },
};
#define NP ((int)G_N_ELEMENTS(panes))

static GtkWidget *win, *stack, *side;
static guint thumb_source;

static GtkWidget *lab(const char *s, const char *cls) {
    GtkWidget *l = gtk_label_new(s);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    if (cls) gtk_style_context_add_class(gtk_widget_get_style_context(l), cls);
    return l;
}

static GtkWidget *card(GtkWidget *page, const char *title) {
    GtkWidget *c = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(c), GTK_SELECTION_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(c), "card");
    if (title) gtk_box_pack_start(GTK_BOX(page), lab(title, "head"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), c, FALSE, FALSE, 0);
    return c;
}

static void row(GtkWidget *c, const char *name, GtkWidget *control) {
    GtkWidget *r = gtk_list_box_row_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(r), FALSE);
    gtk_box_pack_start(GTK_BOX(h), lab(name, NULL), TRUE, TRUE, 0);
    if (control) {
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_box_pack_end(GTK_BOX(h), control, FALSE, FALSE, 0);
    }
    gtk_container_add(GTK_CONTAINER(r), h);
    gtk_container_add(GTK_CONTAINER(c), r);
}

/* what to do after a value changes */
static void applied(const char *key) {
    if (g_str_has_prefix(key, "dock.")) dock_reload();
    else if (g_str_has_prefix(key, "widgets.")) widgets_reload();
    else if (g_str_has_prefix(key, "bar.")) apply_bar();
    else if (g_str_has_prefix(key, "input.") || !strcmp(key, "glass.blur") || !strcmp(key, "glass.liquid")) apply_hypr();
    else if (!strcmp(key, "glass.tint")) { dock_reload(); widgets_reload(); }
    else if (!strcmp(key, "accent")) { apply_css(); apply_bar(); widgets_reload(); }
}

static gboolean toggled(GtkSwitch *s, gboolean on, gpointer key) {
    (void)s;
    cfg_set_bool(key, on);
    applied(key);
    return FALSE;
}

static GtkWidget *sw(const char *key, int def) {
    GtkWidget *s = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(s), cfg_bool(key, def));
    gtk_widget_set_can_focus(s, FALSE);
    g_signal_connect(s, "state-set", G_CALLBACK(toggled), (gpointer)key);
    return s;
}

/* apply a slider once it has settled, not on every pixel */
static guint slide_timer;
static const char *slide_key;
static gboolean slide_apply(gpointer u) { (void)u; slide_timer = 0; applied(slide_key); return G_SOURCE_REMOVE; }
static void slid(GtkRange *r, gpointer key) {
    cfg_set_num(key, gtk_range_get_value(r));
    if (slide_timer) g_source_remove(slide_timer);
    slide_key = key;
    slide_timer = g_timeout_add(250, slide_apply, NULL);
}

static GtkWidget *scale(double lo, double hi, double step, double value) {
    GtkWidget *s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, lo, hi, step);
    gtk_scale_set_draw_value(GTK_SCALE(s), FALSE);
    gtk_widget_set_size_request(s, 210, -1);
    gtk_range_set_value(GTK_RANGE(s), value);
    return s;
}

static GtkWidget *sl(const char *key, double lo, double hi, double step, double def) {
    GtkWidget *s = scale(lo, hi, step, cfg_num(key, def));
    g_signal_connect(s, "value-changed", G_CALLBACK(slid), (gpointer)key);
    return s;
}

static void run_clicked(GtkButton *b, gpointer cmd) { (void)b; run(cmd); }
static GtkWidget *button(const char *text, const char *cmd) {
    GtkWidget *b = gtk_button_new_with_label(text);
    g_signal_connect(b, "clicked", G_CALLBACK(run_clicked), (gpointer)cmd);
    return b;
}

/* system values: set directly */
static void sys_slid(GtkRange *r, gpointer fmt) {
    static gint64 last;
    char cmd[128];
    if (g_get_monotonic_time() - last < 60000) return;
    last = g_get_monotonic_time();
    g_snprintf(cmd, sizeof cmd, fmt, (int)gtk_range_get_value(r));
    run(cmd);
}
static GtkWidget *sys_scale(const char *read, const char *write, double lo) {
    char *v = run_out(read);
    GtkWidget *s = scale(lo, 100, 1, atof(v));
    g_free(v);
    g_signal_connect(s, "value-changed", G_CALLBACK(sys_slid), (gpointer)write);
    return s;
}

static gboolean sys_toggled(GtkSwitch *s, gboolean on, gpointer cmds) {
    const char *const *c = cmds;
    (void)s;
    run(c[on ? 0 : 1]);
    return FALSE;
}
static GtkWidget *sys_sw(const char *check, const char *const *cmds) {
    GtkWidget *s = gtk_switch_new();
    char *v = run_out(check);
    gtk_switch_set_active(GTK_SWITCH(s), *v == '1');
    gtk_widget_set_can_focus(s, FALSE);
    g_free(v);
    g_signal_connect(s, "state-set", G_CALLBACK(sys_toggled), (gpointer)cmds);
    return s;
}

static gboolean dnd_toggled(GtkSwitch *s, gboolean on, gpointer u) { (void)s; (void)u; notify_dnd_set(on); return FALSE; }

static void accent_clicked(GtkButton *b, gpointer hex) { (void)b; cfg_set_str("accent", hex); applied("accent"); }
static gboolean dot_draw(GtkWidget *w, cairo_t *cr, gpointer hex) {
    GdkRGBA c;
    (void)w;
    gdk_rgba_parse(&c, hex);
    cairo_arc(cr, 9, 9, 8, 0, 2 * G_PI);
    gdk_cairo_set_source_rgba(cr, &c);
    cairo_fill(cr);
    return FALSE;
}

static void clock_label(GtkEntry *e, gpointer u) { (void)u; cfg_set_str("widgets.clockLabel", gtk_entry_get_text(e)); widgets_reload(); }

/* ---- wallpaper grid: thumbnails are decoded one per idle slot so the window never stalls ---- */
static GList *thumb_queue;
static GtkWidget *thumb_flow;

static gboolean next_thumb(gpointer u) {
    char *path;
    GdkPixbuf *p;
    (void)u;
    if (!thumb_queue) { thumb_source = 0; return G_SOURCE_REMOVE; }
    path = thumb_queue->data;
    thumb_queue = g_list_delete_link(thumb_queue, thumb_queue);
    p = gdk_pixbuf_new_from_file_at_scale(path, 144, 81, TRUE, NULL);
    if (p) {
        GtkWidget *child = gtk_flow_box_child_new(), *img = gtk_image_new_from_pixbuf(p);
        gtk_container_add(GTK_CONTAINER(child), img);
        g_object_set_data_full(G_OBJECT(child), "path", g_strdup(path), g_free);
        gtk_container_add(GTK_CONTAINER(thumb_flow), child);
        gtk_widget_show_all(child);
        g_object_unref(p);
    }
    g_free(path);
    return G_SOURCE_CONTINUE;
}

static void scan(const char *dir, int depth) {
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *n;
    while (d && (n = g_dir_read_name(d)) && g_list_length(thumb_queue) < 60) {
        char *p = g_build_filename(dir, n, NULL), *low = g_ascii_strdown(n, -1);
        if (g_file_test(p, G_FILE_TEST_IS_DIR)) { if (depth) scan(p, depth - 1); g_free(p); }
        else if (g_str_has_suffix(low, ".jpg") || g_str_has_suffix(low, ".jpeg") || g_str_has_suffix(low, ".png")) thumb_queue = g_list_append(thumb_queue, p);
        else g_free(p);
        g_free(low);
    }
    if (d) g_dir_close(d);
}

static void picked(GtkFlowBox *f, GtkFlowBoxChild *c, gpointer u) {
    const char *argv[] = { "awww", "img", "--transition-type", "grow", "--transition-duration", "0.7", g_object_get_data(G_OBJECT(c), "path"), NULL };
    (void)f; (void)u;
    g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void build(const char *id, GtkWidget *page) {
    GtkWidget *c;
    char *s;
    if (!strcmp(id, "wifi")) {
        static const char *const w[] = { "nmcli radio wifi on", "nmcli radio wifi off" };
        c = card(page, NULL);
        row(c, "Wi-Fi", sys_sw("[ \"$(nmcli radio wifi)\" = enabled ] && echo 1", w));
        s = run_out("nmcli -t -f ACTIVE,SSID dev wifi | sed -n 's/^yes://p' | head -n1");
        row(c, "Network", lab(*s ? s : "Not connected", "dim"));
        g_free(s);
        row(c, "Choose a network", button("Open Wi-Fi menu", "glassd wifi"));
        row(c, "Edit saved networks", button("Open\xe2\x80\xa6", "kitty --class nmtui -e nmtui"));
    } else if (!strcmp(id, "bluetooth")) {
        static const char *const b[] = { "bluetoothctl power on", "bluetoothctl power off" };
        c = card(page, NULL);
        row(c, "Bluetooth", sys_sw("bluetoothctl show | grep -q 'Powered: yes' && echo 1", b));
        row(c, "Paired devices", button("Open Bluetooth menu", "glassd bluetooth"));
        row(c, "Pair a new device", button("Open\xe2\x80\xa6", "kitty --class bluetoothctl -e bluetoothctl"));
    } else if (!strcmp(id, "general")) {
        c = card(page, "Shell");
        row(c, "Show Dock", sw("dock.enabled", 1));
        row(c, "Show desktop widgets", sw("widgets.enabled", 1));
        row(c, "Restart the shell", button("Restart", "setsid -f sh -c '~/.config/macshell/hypr/shell.sh stop; sleep 1; hyprctl dispatch \"hl.dsp.exec_cmd(\\\"~/.config/macshell/hypr/shell.sh start\\\")\"'"));
    } else if (!strcmp(id, "appearance")) {
        static const char *const colours[] = { "#0a84ff", "#bf5af2", "#ff375f", "#ff453a", "#ff9f0a", "#ffd60a", "#32d74b", "#8e8e93" };
        GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        guint i;
        for (i = 0; i < G_N_ELEMENTS(colours); i++) {
            GtkWidget *b = gtk_button_new(), *d = gtk_drawing_area_new();
            gtk_widget_set_size_request(d, 18, 18);
            g_signal_connect(d, "draw", G_CALLBACK(dot_draw), (gpointer)colours[i]);
            gtk_container_add(GTK_CONTAINER(b), d);
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "flat");
            g_signal_connect(b, "clicked", G_CALLBACK(accent_clicked), (gpointer)colours[i]);
            gtk_box_pack_start(GTK_BOX(h), b, FALSE, FALSE, 0);
        }
        c = card(page, "Accent colour");
        row(c, "Accent", h);
        c = card(page, "Liquid Glass");
        row(c, "Liquid refraction", sw("glass.liquid", 1));
        row(c, "Tint of Dock and widgets", sl("glass.tint", 0.3, 2.0, 0.05, 1.0));
        row(c, "Menu bar tint", sl("bar.tint", 0.05, 0.7, 0.01, 0.22));
        row(c, "Blur radius", sl("glass.blur", 1, 10, 1, 6));
    } else if (!strcmp(id, "wallpaper")) {
        char *dir = g_build_filename(g_get_home_dir(), "Pictures/Wallpapers", NULL);
        thumb_flow = gtk_flow_box_new();
        gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(thumb_flow), 3);
        gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(thumb_flow), 3);
        gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(thumb_flow), GTK_SELECTION_NONE);
        gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(thumb_flow), TRUE);
        g_signal_connect(thumb_flow, "child-activated", G_CALLBACK(picked), NULL);
        gtk_box_pack_start(GTK_BOX(page), lab("Pictures in ~/Pictures/Wallpapers. Click one to use it.", "dim"), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(page), thumb_flow, FALSE, FALSE, 0);
        scan(dir, 2);
        thumb_source = g_idle_add(next_thumb, NULL);
        g_free(dir);
    } else if (!strcmp(id, "displays")) {
        static const char *const n[] = { "setsid -f hyprsunset -t 4000", "pkill -x hyprsunset" };
        c = card(page, NULL);
        row(c, "Brightness", sys_scale("brightnessctl -m -c backlight | cut -d, -f4 | tr -d %", "brightnessctl -q -c backlight set %d%%", 2));
        row(c, "Night Shift", sys_sw("pgrep -x hyprsunset >/dev/null && echo 1", n));
    } else if (!strcmp(id, "dock")) {
        c = card(page, "Dock");
        row(c, "Size", sl("dock.iconSize", 32, 80, 1, 49));
        row(c, "Magnification", sw("dock.magnify", 1));
        row(c, "Magnification amount", sl("dock.magnification", 1.1, 2.0, 0.05, 1.5));
        row(c, "Spacing", sl("dock.spacing", 0, 16, 1, 6));
        row(c, "Distance from the edge", sl("dock.margin", 0, 24, 1, 5));
        row(c, "Hide when a window needs the space", sw("dock.autohide", 1));
    } else if (!strcmp(id, "menubar")) {
        c = card(page, "Clock");
        row(c, "24-hour time", sw("bar.clock24", 1));
        row(c, "Show date", sw("bar.date", 1));
        row(c, "Show seconds", sw("bar.seconds", 0));
        c = card(page, "Status items");
        row(c, "Battery percentage", sw("bar.percent", 1));
    } else if (!strcmp(id, "widgets")) {
        GtkWidget *e = gtk_entry_new();
        c = card(page, "Desktop widgets");
        row(c, "Clock", sw("widgets.clock", 1));
        row(c, "Calendar", sw("widgets.calendar", 1));
        row(c, "Now Playing", sw("widgets.player", 1));
        row(c, "Picture", sw("widgets.image", 1));
        gtk_entry_set_text(GTK_ENTRY(e), cfg_str("widgets.clockLabel", "RIY"));
        gtk_entry_set_max_length(GTK_ENTRY(e), 5);
        gtk_entry_set_width_chars(GTK_ENTRY(e), 6);
        g_signal_connect(e, "activate", G_CALLBACK(clock_label), NULL);
        row(c, "Clock label (press Return)", e);
    } else if (!strcmp(id, "notifications")) {
        GtkWidget *d = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(d), notify_dnd_get());
        gtk_widget_set_can_focus(d, FALSE);
        g_signal_connect(d, "state-set", G_CALLBACK(dnd_toggled), NULL);
        c = card(page, NULL);
        row(c, "Do Not Disturb", d);
        row(c, "Banner time (seconds)", sl("notify.seconds", 2, 20, 1, 6));
        row(c, "Try it", button("Send test", "notify-send 'Settings' 'This is a test notification'"));
    } else if (!strcmp(id, "sound")) {
        static const char *const m[] = { "wpctl set-mute @DEFAULT_AUDIO_SINK@ 1", "wpctl set-mute @DEFAULT_AUDIO_SINK@ 0" };
        c = card(page, "Output");
        row(c, "Volume", sys_scale("wpctl get-volume @DEFAULT_AUDIO_SINK@ | awk '{print $2*100}'", "wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%%", 0));
        row(c, "Mute", sys_sw("wpctl get-volume @DEFAULT_AUDIO_SINK@ | grep -q MUTED && echo 1", m));
    } else if (!strcmp(id, "keyboard")) {
        c = card(page, NULL);
        row(c, "Key repeat rate", sl("input.rate", 10, 60, 1, 25));
        row(c, "Delay until repeat (ms)", sl("input.delay", 150, 900, 10, 600));
    } else if (!strcmp(id, "trackpad")) {
        c = card(page, "Pointer");
        row(c, "Tracking speed", sl("input.sensitivity", -1, 1, 0.05, 0));
        c = card(page, "Trackpad");
        row(c, "Tap to click", sw("input.tap", 1));
        row(c, "Natural scrolling", sw("input.natural", 0));
        row(c, "Ignore while typing", sw("input.dwt", 1));
        row(c, "Scroll speed", sl("input.scroll", 0.2, 2.0, 0.05, 1.0));
    } else if (!strcmp(id, "about")) {
        c = card(page, "Light shell");
        s = run_out(". /etc/os-release; echo \"$PRETTY_NAME, $(uname -r)\"");
        row(c, "System", lab(s, "dim"));
        g_free(s);
        s = run_out("for p in $(pgrep -x waybar; pgrep -x glassd); do awk '/^VmRSS/{print $2}' /proc/$p/status; done | awk '{s+=$1} END{printf \"%.0f MB\", s/1024}'");
        row(c, "Memory used by the shell (RSS)", lab(s, "dim"));
        g_free(s);
        row(c, "Back to MacShell", lab("~/.config/macshell/install.sh --deactivate", "dim"));
    }
}

static void select_pane(GtkListBox *b, GtkListBoxRow *r, gpointer u) {
    const Pane *p;
    GtkWidget *scroll, *page;
    (void)b; (void)u;
    if (!r) return;
    p = &panes[gtk_list_box_row_get_index(r)];
    if (thumb_source) { g_source_remove(thumb_source); thumb_source = 0; }
    g_list_free_full(thumb_queue, g_free);
    thumb_queue = NULL;
    if ((scroll = gtk_stack_get_child_by_name(GTK_STACK(stack), p->id))) gtk_widget_destroy(scroll);   /* rebuild: values stay fresh */
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);
    gtk_box_pack_start(GTK_BOX(page), lab(p->name, "title"), FALSE, FALSE, 0);
    build(p->id, page);
    gtk_container_add(GTK_CONTAINER(scroll), page);
    gtk_stack_add_named(GTK_STACK(stack), scroll, p->id);
    gtk_widget_show_all(scroll);
    gtk_stack_set_visible_child(GTK_STACK(stack), scroll);
}

static gboolean icon_draw(GtkWidget *w, cairo_t *cr, gpointer data) {
    const Pane *p = data;
    GdkRGBA a, b;
    cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, 0, 22);
    PangoLayout *l = gtk_widget_create_pango_layout(w, p->glyph);
    PangoFontDescription *f = pango_font_description_from_string("Symbols Nerd Font");
    int tw, th;
    gdk_rgba_parse(&a, p->c1);
    gdk_rgba_parse(&b, p->c2);
    cairo_pattern_add_color_stop_rgb(g, 0, a.red, a.green, a.blue);
    cairo_pattern_add_color_stop_rgb(g, 1, b.red, b.green, b.blue);
    rrect(cr, 0, 0, 22, 22, 6);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    pango_font_description_set_absolute_size(f, 12 * PANGO_SCALE);
    pango_layout_set_font_description(l, f);
    pango_layout_get_pixel_size(l, &tw, &th);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, 11 - tw / 2.0, 11 - th / 2.0);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
    return FALSE;
}

static gboolean window_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    (void)u;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    glass(cr, 0, 0, gtk_widget_get_allocated_width(w), gtk_widget_get_allocated_height(w), 18, 0.60);    /* Hyprland refracts behind it */
    return FALSE;
}

static void closed(GtkWidget *w, gpointer u) {
    (void)w; (void)u;
    if (thumb_source) { g_source_remove(thumb_source); thumb_source = 0; }
    g_list_free_full(thumb_queue, g_free);
    thumb_queue = NULL;
    win = NULL;
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)u; if (e->keyval == GDK_KEY_Escape) { gtk_widget_destroy(w); return TRUE; } return FALSE; }

void settings_open(const char *pane) {
    GtkWidget *h, *scroll;
    GdkVisual *v = gdk_screen_get_rgba_visual(gdk_screen_get_default());
    int i, at = 2;
    for (i = 0; pane && i < NP; i++) if (!strcmp(pane, panes[i].id)) at = i;
    if (win) {
        gtk_list_box_select_row(GTK_LIST_BOX(side), gtk_list_box_get_row_at_index(GTK_LIST_BOX(side), at));
        gtk_window_present(GTK_WINDOW(win));
        return;
    }
    apply_css();
    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Settings");
    gtk_window_set_default_size(GTK_WINDOW(win), 720, 500);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    if (v) gtk_widget_set_visual(win, v);
    gtk_widget_set_app_paintable(win, TRUE);
    g_signal_connect(win, "draw", G_CALLBACK(window_draw), NULL);
    g_signal_connect(win, "destroy", G_CALLBACK(closed), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_style_context_add_class(gtk_widget_get_style_context(win), "glass");
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    side = gtk_list_box_new();
    for (i = 0; i < NP; i++) {
        GtkWidget *r = gtk_list_box_row_new(), *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 9), *ic = gtk_drawing_area_new();
        gtk_widget_set_size_request(ic, 22, 22);
        g_signal_connect(ic, "draw", G_CALLBACK(icon_draw), (gpointer)&panes[i]);
        gtk_box_pack_start(GTK_BOX(b), ic, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(b), lab(panes[i].name, NULL), TRUE, TRUE, 0);
        gtk_container_add(GTK_CONTAINER(r), b);
        if (panes[i].gap) gtk_widget_set_margin_top(r, 10);
        gtk_list_box_insert(GTK_LIST_BOX(side), r, -1);
    }
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_style_context_add_class(gtk_widget_get_style_context(scroll), "sidebar");
    gtk_widget_set_size_request(scroll, 200, -1);
    gtk_container_set_border_width(GTK_CONTAINER(side), 8);
    gtk_container_add(GTK_CONTAINER(scroll), side);
    stack = gtk_stack_new();
    gtk_box_pack_start(GTK_BOX(h), scroll, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(h), stack, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(win), h);
    g_signal_connect(side, "row-selected", G_CALLBACK(select_pane), NULL);
    gtk_widget_show_all(win);
    gtk_list_box_select_row(GTK_LIST_BOX(side), gtk_list_box_get_row_at_index(GTK_LIST_BOX(side), at));
}
