/* Menu bar popups for sound and battery, laid out like macOS's.
 *   glassd sound    output volume, the output devices (click one to switch), and a volume for each app playing
 *   glassd battery  charge, time left, power source, Low Power Mode and the apps using the most energy
 * Built when opened, destroyed when closed; pactl and UPower are asked once per opening. */
#include "common.h"

static GtkWidget *win, *back;
static int showing_battery;
static guint throttle;
static char *pending_cmd;

void sound_close(void) {
    if (!win) return;
    gtk_widget_destroy(win);
    gtk_widget_destroy(back);
    win = back = NULL;
    if (throttle) { g_source_remove(throttle); throttle = 0; }
    g_clear_pointer(&pending_cmd, g_free);
    trim_later();
}

static gboolean flush(gpointer u) {
    (void)u;
    throttle = 0;
    if (pending_cmd) { run(pending_cmd); g_clear_pointer(&pending_cmd, g_free); }
    return G_SOURCE_REMOVE;
}

static void later(char *cmd) {               /* one pactl call per 50 ms while a slider moves */
    g_free(pending_cmd);
    pending_cmd = cmd;
    if (!throttle) throttle = g_timeout_add(50, flush, NULL);
}

static GtkWidget *label(const char *s, const char *cls) {
    GtkWidget *l = gtk_label_new(s);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 30);
    if (cls) gtk_style_context_add_class(gtk_widget_get_style_context(l), cls);
    return l;
}

static GtkWidget *scale(double v) {
    GtkWidget *s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    gtk_scale_set_draw_value(GTK_SCALE(s), FALSE);
    gtk_range_set_value(GTK_RANGE(s), v);
    gtk_widget_set_hexpand(s, TRUE);
    gtk_widget_set_can_focus(s, FALSE);
    return s;
}

static gboolean dismiss(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; sound_close(); return TRUE; }
static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)w; (void)u; if (e->keyval == GDK_KEY_Escape) { sound_close(); return TRUE; } return FALSE; }
static void to_settings(GtkButton *b, gpointer pane) { (void)b; sound_close(); settings_open(pane); }

static void open_panel(GtkWidget *content, int right_margin) {
    int i;
    back = layer_window("glassd-back", NULL, GTK_LAYER_SHELL_LAYER_TOP);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(back), i, TRUE);
    gtk_widget_add_events(back, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(back, "button-press-event", G_CALLBACK(dismiss), NULL);
    gtk_widget_show_all(back);
    win = glass_window("glassd-panel", content, 300, -1);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, 2);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, right_margin);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_widget_show_all(win);
}

static GtkWidget *footer(GtkWidget *v, const char *text, const char *pane) {
    GtkWidget *b = gtk_button_new_with_label(text);
    gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(b), "flat");
    gtk_widget_set_halign(b, GTK_ALIGN_START);
    gtk_widget_set_can_focus(b, FALSE);
    g_signal_connect(b, "clicked", G_CALLBACK(to_settings), (gpointer)pane);
    gtk_box_pack_start(GTK_BOX(v), b, FALSE, FALSE, 0);
    return b;
}

static GtkWidget *head(GtkWidget *v, const char *title) {
    GtkWidget *h = label(title, "head");
    gtk_widget_set_margin_start(h, 9);
    gtk_box_pack_start(GTK_BOX(v), h, FALSE, FALSE, 3);
    return h;
}

/* ───────────── sound ───────────── */

static void master_moved(GtkRange *r, gpointer u) {
    (void)u;
    later(g_strdup_printf("wpctl set-mute @DEFAULT_AUDIO_SINK@ 0; wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%%", (int)gtk_range_get_value(r)));
}

static void app_moved(GtkRange *r, gpointer idx) {
    later(g_strdup_printf("pactl set-sink-input-volume %d %d%%", GPOINTER_TO_INT(idx), (int)gtk_range_get_value(r)));
}

static void sink_clicked(GtkListBox *l, GtkListBoxRow *row, gpointer u) {
    const char *name = g_object_get_data(G_OBJECT(row), "sink");
    char *q, *cmd;
    (void)l; (void)u;
    if (!name) return;
    q = g_shell_quote(name);
    cmd = g_strdup_printf("pactl set-default-sink %s", q);   /* playing streams follow the default */
    run(cmd);
    g_free(cmd); g_free(q);
    sound_close();
}

static double first_channel_percent(JsonObject *o) {
    JsonObject *vol = json_object_get_object_member(o, "volume");
    GList *k = vol ? json_object_get_members(vol) : NULL;
    double v = 0;
    if (k) {
        JsonObject *ch = json_object_get_object_member(vol, k->data);
        if (ch) v = atof(json_object_get_string_member_with_default(ch, "value_percent", "0"));
    }
    g_list_free(k);
    return v;
}

/* a sink is worth listing when something is plugged into it (or we cannot tell) */
static int plugged(JsonObject *o) {
    JsonArray *ports = json_object_has_member(o, "ports") ? json_object_get_array_member(o, "ports") : NULL;
    guint i;
    if (!ports || !json_array_get_length(ports)) return 1;
    for (i = 0; i < json_array_get_length(ports); i++)
        if (strcmp(json_object_get_string_member_with_default(json_array_get_object_element(ports, i), "availability", ""), "not available")) return 1;
    return 0;
}

/* "Alder Lake PCH-P High Definition Audio Controller Speaker" -> "Speakers"; Bluetooth names stay as they are */
static char *short_name(JsonObject *o) {
    JsonObject *p = json_object_get_object_member(o, "properties");
    const char *prof = p ? json_object_get_string_member_with_default(p, "device.profile.description", NULL) : NULL;
    const char *desc = json_object_get_string_member_with_default(o, "description", "Output");
    if (prof && *prof && strstr(json_object_get_string_member_with_default(o, "name", ""), "alsa_")) {
        if (!strcmp(prof, "Speaker")) return g_strdup("Speakers");
        if (g_str_has_suffix(prof, " Output")) return g_strndup(prof, strlen(prof) - 7);
        return g_strdup(prof);
    }
    return g_strdup(desc);
}

static void sound_open(void) {
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4), *list, *box, *s;
    JsonNode *sinks, *inputs;
    char *def, *out;
    double master;
    guint i;
    gtk_container_set_border_width(GTK_CONTAINER(v), 9);
    head(v, "Sound");
    out = run_out("wpctl get-volume @DEFAULT_AUDIO_SINK@");
    master = strchr(out, ' ') ? g_ascii_strtod(strchr(out, ' '), NULL) * 100 : 50;
    g_free(out);
    box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    s = scale(MIN(100, master));
    g_signal_connect(s, "value-changed", G_CALLBACK(master_moved), NULL);
    gtk_box_pack_start(GTK_BOX(box), s, TRUE, TRUE, 9);
    gtk_box_pack_start(GTK_BOX(v), box, FALSE, FALSE, 2);

    gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
    head(v, "Output");
    def = run_out("pactl get-default-sink");
    out = run_out("pactl -f json list sinks");
    sinks = json_from_string(out, NULL);
    g_free(out);
    list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    g_signal_connect(list, "row-activated", G_CALLBACK(sink_clicked), NULL);
    for (i = 0; sinks && JSON_NODE_HOLDS_ARRAY(sinks) && i < json_array_get_length(json_node_get_array(sinks)); i++) {
        JsonObject *o = json_array_get_object_element(json_node_get_array(sinks), i);
        const char *name = json_object_get_string_member_with_default(o, "name", "");
        char *desc;
        GtkWidget *row, *h;
        if (strcmp(name, def) && !plugged(o)) continue;
        desc = short_name(o);
        row = gtk_list_box_row_new();
        h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        const char *glyph = strstr(name, "bluez") ? "\xef\x80\xa5" : strstr(name, "Headphones") || strstr(name, "headset") ? "\xef\x80\xa5"
                          : strstr(name, "hdmi") || strstr(name, "HDMI") ? "\xef\x89\xac" : "\xef\x80\xa8";
        GtkWidget *ic = gtk_label_new(glyph), *tick = gtk_label_new(!strcmp(name, def) ? "\xe2\x9c\x93" : "");
        gtk_style_context_add_class(gtk_widget_get_style_context(ic), "dim");
        gtk_widget_set_size_request(ic, 18, -1);
        gtk_box_pack_start(GTK_BOX(h), ic, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(h), label(desc, NULL), TRUE, TRUE, 0);
        gtk_box_pack_end(GTK_BOX(h), tick, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(row), h);
        g_object_set_data_full(G_OBJECT(row), "sink", g_strdup(name), g_free);
        gtk_container_add(GTK_CONTAINER(list), row);
        g_free(desc);
    }
    gtk_box_pack_start(GTK_BOX(v), list, FALSE, FALSE, 0);
    if (!sinks || !JSON_NODE_HOLDS_ARRAY(sinks) || !json_array_get_length(json_node_get_array(sinks))) {
        GtkWidget *l = label("No output devices found", "dim");
        gtk_widget_set_margin_start(l, 9);
        gtk_box_pack_start(GTK_BOX(v), l, FALSE, FALSE, 2);
    }
    if (sinks) json_node_unref(sinks);
    g_free(def);

    out = run_out("pactl -f json list sink-inputs");
    inputs = json_from_string(out, NULL);
    g_free(out);
    if (inputs && JSON_NODE_HOLDS_ARRAY(inputs) && json_array_get_length(json_node_get_array(inputs))) {
        gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
        head(v, "Applications");
        for (i = 0; i < json_array_get_length(json_node_get_array(inputs)); i++) {
            JsonObject *o = json_array_get_object_element(json_node_get_array(inputs), i);
            JsonObject *p = json_object_get_object_member(o, "properties");
            const char *app = p ? json_object_get_string_member_with_default(p, "application.name", "App") : "App";
            const char *icon = p ? json_object_get_string_member_with_default(p, "application.icon_name",
                                   json_object_get_string_member_with_default(p, "application.process.binary", "audio-x-generic")) : "audio-x-generic";
            GtkWidget *rowb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *img, *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *sc;
            GdkPixbuf *pix = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), icon, 26, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
            if (!pix) pix = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), "audio-x-generic", 26, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
            img = pix ? gtk_image_new_from_pixbuf(pix) : gtk_label_new("");
            if (pix) g_object_unref(pix);
            sc = scale(MIN(100, first_channel_percent(o)));
            g_signal_connect(sc, "value-changed", G_CALLBACK(app_moved), GINT_TO_POINTER((int)json_object_get_int_member(o, "index")));
            gtk_box_pack_start(GTK_BOX(col), label(app, "dim"), FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(col), sc, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(rowb), img, FALSE, FALSE, 9);
            gtk_box_pack_start(GTK_BOX(rowb), col, TRUE, TRUE, 0);
            gtk_widget_set_margin_end(rowb, 9);
            gtk_box_pack_start(GTK_BOX(v), rowb, FALSE, FALSE, 2);
        }
    }
    if (inputs) json_node_unref(inputs);
    footer(v, "Sound Settings\xe2\x80\xa6", "sound");
    open_panel(v, 120);
}

/* ───────────── battery ───────────── */

static void low_switched(GtkSwitch *s, gboolean on, gpointer u) { (void)s; (void)u; power_low_set(on); }

static void battery_open(void) {
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4), *h, *sw;
    char *pct = run_out("cat /sys/class/power_supply/BAT*/capacity 2>/dev/null | head -n1");
    char *st = run_out("cat /sys/class/power_supply/BAT*/status 2>/dev/null | head -n1");
    char *left = run_out("upower -i /org/freedesktop/UPower/devices/DisplayDevice | sed -n 's/^ *time to \\(empty\\|full\\): *//p'");
    char *top = run_out("ps -eo comm=,%cpu= --sort=-%cpu | awk '$2 > 2.0 && $1 !~ /^(ps|awk|sh|glassd)$/ && !seen[$1]++ {print $1}' | head -n 4");
    char *title, **apps;
    int i, charging = !strcmp(st, "Charging") || !strcmp(st, "Full") || !strcmp(st, "Not charging");
    gtk_container_set_border_width(GTK_CONTAINER(v), 9);
    title = g_strdup_printf("Battery  %s%%", *pct ? pct : "?");
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(h), label(title, "head"), TRUE, TRUE, 9);
    gtk_box_pack_start(GTK_BOX(v), h, FALSE, FALSE, 3);
    {
        char *line = g_strdup_printf("Power Source: %s", charging ? "Power Adapter" : "Battery");
        GtkWidget *l = label(line, "dim");
        gtk_widget_set_margin_start(l, 9);
        gtk_box_pack_start(GTK_BOX(v), l, FALSE, FALSE, 0);
        g_free(line);
        if (*left) {
            line = g_strdup_printf(!strcmp(st, "Charging") ? "%s until full" : "%s remaining", left);
            l = label(line, "dim");
            gtk_widget_set_margin_start(l, 9);
            gtk_box_pack_start(GTK_BOX(v), l, FALSE, FALSE, 0);
            g_free(line);
        }
    }
    gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(h), label("Low Power Mode", NULL), TRUE, TRUE, 9);
    sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sw), power_low_get());
    gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
    gtk_widget_set_can_focus(sw, FALSE);
    g_signal_connect(sw, "state-set", G_CALLBACK(low_switched), NULL);
    gtk_box_pack_end(GTK_BOX(h), sw, FALSE, FALSE, 9);
    gtk_box_pack_start(GTK_BOX(v), h, FALSE, FALSE, 3);
    gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
    head(v, "Using Significant Energy");
    apps = g_strsplit(top, "\n", -1);
    for (i = 0; apps[i]; i++) {
        GtkWidget *l;
        if (!*apps[i]) continue;
        l = label(apps[i], NULL);
        gtk_widget_set_margin_start(l, 9);
        gtk_box_pack_start(GTK_BOX(v), l, FALSE, FALSE, 1);
    }
    if (!*top) {
        GtkWidget *l = label("No Apps Using Significant Energy", "dim");
        gtk_widget_set_margin_start(l, 9);
        gtk_box_pack_start(GTK_BOX(v), l, FALSE, FALSE, 1);
    }
    g_strfreev(apps);
    footer(v, "Battery Settings\xe2\x80\xa6", "battery");
    open_panel(v, 150);
    g_free(title); g_free(pct); g_free(st); g_free(left); g_free(top);
}

void sound_toggle(const char *what) {
    int bat = what && !strcmp(what, "battery"), same = win && showing_battery == bat;
    panel_close();
    if (same) return;
    apply_css();
    showing_battery = bat;
    if (bat) battery_open();
    else sound_open();
}
