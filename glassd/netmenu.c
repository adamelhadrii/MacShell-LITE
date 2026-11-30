/* Wi-Fi and Bluetooth menus. Network and device names are untrusted: they only ever travel as argv entries. */
#include "common.h"

static GtkWidget *win, *back, *list, *status, *pw_box, *pw_entry;
static int is_bt;
static guint generation;
static char *pending_ssid;

/* a glass pane drawn behind GTK widgets */
static gboolean pane_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    (void)u;
    glass(cr, 0, 0, gtk_widget_get_allocated_width(w), gtk_widget_get_allocated_height(w), 18, 0.58);
    return FALSE;
}

GtkWidget *glass_window(const char *ns, GtkWidget *child, int width, int height) {
    GtkWidget *w = layer_window(ns, NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    GtkWidget *frame = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(frame), FALSE);
    g_signal_connect(frame, "draw", G_CALLBACK(pane_draw), NULL);
    gtk_style_context_add_class(gtk_widget_get_style_context(w), "glass");
    gtk_widget_set_size_request(frame, width, height);
    gtk_container_add(GTK_CONTAINER(frame), child);
    gtk_container_add(GTK_CONTAINER(w), frame);
    return w;
}

static GtkWidget *label(const char *s, const char *cls) {
    GtkWidget *l = gtk_label_new(s);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 26);
    if (cls) gtk_style_context_add_class(gtk_widget_get_style_context(l), cls);
    return l;
}

void panel_close(void) {
    generation++;
    g_clear_pointer(&pending_ssid, g_free);
    if (win) { gtk_widget_destroy(win); gtk_widget_destroy(back); win = back = list = NULL; }
}

typedef void (*Done)(const char *out, int ok);
typedef struct { Done done; guint gen; } Job;

static void job_finished(GObject *src, GAsyncResult *res, gpointer data) {
    Job *j = data;
    char *out = NULL;
    int ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(src), res, &out, NULL, NULL) && g_subprocess_get_successful(G_SUBPROCESS(src));
    if (j->gen == generation && win && j->done) j->done(out ? out : "", ok);
    g_free(out);
    g_free(j);
    g_object_unref(src);
}

/* run argv without a shell, optionally feeding stdin */
static void spawn(const char *const *argv, const char *input, Done done) {
    GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    Job *j;
    if (!p) return;
    j = g_new(Job, 1);
    j->done = done;
    j->gen = generation;
    g_subprocess_communicate_utf8_async(p, input, NULL, job_finished, j);
}

static void refresh(void);

static void connected(const char *out, int ok) {
    (void)out;
    gtk_label_set_text(GTK_LABEL(status), ok ? "" : "Could not connect");
    refresh();
}

static void clear_list(void) {
    GList *l, *k = gtk_container_get_children(GTK_CONTAINER(list));
    for (l = k; l; l = l->next) gtk_widget_destroy(l->data);
    g_list_free(k);
}

static void add_row(const char *name, const char *right, int active, const char *id, const char *extra) {
    GtkWidget *row = gtk_list_box_row_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(h), label(active ? "\xe2\x9c\x93" : "  ", "head"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(h), label(name, active ? "head" : NULL), TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), label(right, "dim"), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(row), h);
    g_object_set_data_full(G_OBJECT(row), "id", g_strdup(id), g_free);
    g_object_set_data_full(G_OBJECT(row), "extra", g_strdup(extra), g_free);
    g_object_set_data(G_OBJECT(row), "active", GINT_TO_POINTER(active));
    gtk_widget_set_can_focus(row, FALSE);
    gtk_list_box_insert(GTK_LIST_BOX(list), row, -1);
    gtk_widget_show_all(row);
}

/* split one nmcli -t field, undoing its backslash escapes; returns the rest of the line */
static const char *field(const char *s, GString *out) {
    g_string_truncate(out, 0);
    for (; *s; s++) {
        if (*s == '\\' && s[1]) s++;
        else if (*s == ':') return s + 1;
        g_string_append_c(out, *s);
    }
    return s;
}

static void wifi_listed(const char *out, int ok) {
    char **lines = g_strsplit(out, "\n", -1);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GString *use = g_string_new(NULL), *sig = g_string_new(NULL), *sec = g_string_new(NULL), *ssid = g_string_new(NULL);
    int i, shown = 0, pass;
    if (!ok) gtk_label_set_text(GTK_LABEL(status), "NetworkManager did not answer");
    clear_list();
    for (pass = 1; pass >= 0; pass--)            /* the connected network first */
        for (i = 0; lines[i] && shown < 9; i++) {
            const char *r = field(field(field(lines[i], use), sig), sec);
            int active = use->str[0] == '*', n = atoi(sig->str);
            char right[32];
            field(r, ssid);
            if (!ssid->len || active != pass || g_hash_table_contains(seen, ssid->str) || !g_utf8_validate(ssid->str, -1, NULL)) continue;
            g_hash_table_add(seen, g_strdup(ssid->str));
            g_snprintf(right, sizeof right, "%s%s", sec->len ? "\xf0\x9f\x94\x92 " : "", n > 70 ? "\xe2\x96\x82\xe2\x96\x84\xe2\x96\x86" : n > 40 ? "\xe2\x96\x82\xe2\x96\x84" : "\xe2\x96\x82");
            add_row(ssid->str, right, active, ssid->str, sec->str);
            shown++;
        }
    if (ok) gtk_label_set_text(GTK_LABEL(status), shown ? "" : "No networks found");
    g_string_free(use, TRUE); g_string_free(sig, TRUE); g_string_free(sec, TRUE); g_string_free(ssid, TRUE);
    g_hash_table_destroy(seen);
    g_strfreev(lines);
}

static void bt_listed(const char *out, int ok) {
    char **lines = g_strsplit(out, "\n", -1);
    int i, shown = 0;
    (void)ok;
    clear_list();
    for (i = 0; lines[i] && shown < 10; i++) {
        char **f = g_strsplit(lines[i], "\t", 3);
        if (g_strv_length(f) == 3 && strlen(f[0]) == 17) {
            int on = !strcmp(f[1], "yes");
            add_row(f[2], on ? "Connected" : "Not connected", on, f[0], "");
            shown++;
        }
        g_strfreev(f);
    }
    gtk_label_set_text(GTK_LABEL(status), shown ? "" : "No paired devices");
    g_strfreev(lines);
}

static void refresh(void) {
    /* cached results appear at once; a second pass rescans (several seconds) and updates the list */
    static const char *const wifi[] = { "nmcli", "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID", "device", "wifi", "list", "--rescan", "no", NULL };
    static const char *const rescan[] = { "nmcli", "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID", "device", "wifi", "list", "--rescan", "auto", NULL };
    static const char *const bt[] = { "sh", "-c",
        "bluetoothctl devices Paired | while read -r _ mac name; do "
        "c=$(bluetoothctl info \"$mac\" | awk '/Connected:/{print $2}'); printf '%s\\t%s\\t%s\\n' \"$mac\" \"$c\" \"$name\"; done", NULL };
    spawn(is_bt ? bt : wifi, NULL, is_bt ? bt_listed : wifi_listed);
    if (!is_bt) spawn(rescan, NULL, wifi_listed);
}

static GHashTable *saved;
static void saved_listed(const char *out, int ok) {
    char **l = g_strsplit(out, "\n", -1);
    GString *name = g_string_new(NULL);
    int i;
    (void)ok;
    g_hash_table_remove_all(saved);
    for (i = 0; l[i]; i++) { field(l[i], name); if (name->len) g_hash_table_add(saved, g_strdup(name->str)); }
    g_string_free(name, TRUE);
    g_strfreev(l);
}

static void row_clicked(GtkListBox *box, GtkListBoxRow *row, gpointer u) {
    const char *id = g_object_get_data(G_OBJECT(row), "id"), *sec = g_object_get_data(G_OBJECT(row), "extra");
    int active = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "active"));
    (void)box; (void)u;
    if (is_bt) {
        const char *argv[] = { "bluetoothctl", active ? "disconnect" : "connect", id, NULL };
        gtk_label_set_text(GTK_LABEL(status), active ? "Disconnecting\xe2\x80\xa6" : "Connecting\xe2\x80\xa6");
        spawn(argv, NULL, connected);
        return;
    }
    if (active) return;
    if (g_hash_table_contains(saved, id)) {
        const char *argv[] = { "nmcli", "connection", "up", "id", id, NULL };
        gtk_label_set_text(GTK_LABEL(status), "Connecting\xe2\x80\xa6");
        spawn(argv, NULL, connected);
    } else if (*sec) {
        g_free(pending_ssid);
        pending_ssid = g_strdup(id);
        gtk_label_set_text(GTK_LABEL(status), "Enter the password, then press Return");
        gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);   /* only to type the password */
        gtk_widget_show(pw_box);
        gtk_widget_grab_focus(pw_entry);
    } else {
        const char *argv[] = { "nmcli", "device", "wifi", "connect", id, NULL };
        gtk_label_set_text(GTK_LABEL(status), "Connecting\xe2\x80\xa6");
        spawn(argv, NULL, connected);
    }
}

static void password(GtkEntry *e, gpointer u) {
    const char *argv[] = { "nmcli", "--ask", "device", "wifi", "connect", pending_ssid, NULL };
    char *in;
    (void)u;
    if (!pending_ssid) return;
    in = g_strdup_printf("%s\n", gtk_entry_get_text(e));       /* stdin, so it never shows in the process list */
    gtk_label_set_text(GTK_LABEL(status), "Connecting\xe2\x80\xa6");
    spawn(argv, in, connected);
    memset(in, 0, strlen(in));
    g_free(in);
    gtk_entry_set_text(e, "");
    gtk_widget_hide(pw_box);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
}

static gboolean power(GtkSwitch *s, gboolean on, gpointer u) {
    const char *wifi[] = { "nmcli", "radio", "wifi", on ? "on" : "off", NULL };
    const char *bt[] = { "bluetoothctl", "power", on ? "on" : "off", NULL };
    (void)s; (void)u;
    clear_list();
    gtk_label_set_text(GTK_LABEL(status), on ? "Looking\xe2\x80\xa6" : "Off");
    spawn(is_bt ? bt : wifi, NULL, on ? connected : NULL);
    return FALSE;
}

static void open_settings(GtkButton *b, gpointer u) {
    int bt = is_bt;
    (void)b; (void)u;
    panel_close();
    settings_open(bt ? "bluetooth" : "wifi");
}

static gboolean dismiss(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; panel_close(); return TRUE; }
static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) { (void)w; (void)u; if (e->keyval == GDK_KEY_Escape) { panel_close(); return TRUE; } return FALSE; }

void net_menu_toggle(int bluetooth) {
    GtkWidget *v, *head, *sw, *more;
    char *s;
    int i, on, same = win && is_bt == bluetooth;
    panel_close();
    if (same) return;
    is_bt = bluetooth;
    if (!saved) saved = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    apply_css();
    back = layer_window("glassd-back", NULL, GTK_LAYER_SHELL_LAYER_TOP);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(back), i, TRUE);
    gtk_widget_add_events(back, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(back, "button-press-event", G_CALLBACK(dismiss), NULL);
    gtk_widget_show_all(back);

    v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(v), 9);
    head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(head), label(is_bt ? "Bluetooth" : "Wi-Fi", "head"), TRUE, TRUE, 9);
    sw = gtk_switch_new();
    gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
    s = run_out(is_bt ? "bluetoothctl show | grep -c 'Powered: yes'" : "nmcli radio wifi");
    on = is_bt ? atoi(s) > 0 : !strcmp(s, "enabled");
    g_free(s);
    gtk_switch_set_active(GTK_SWITCH(sw), on);
    gtk_widget_set_can_focus(sw, FALSE);
    g_signal_connect(sw, "state-set", G_CALLBACK(power), NULL);
    gtk_box_pack_end(GTK_BOX(head), sw, FALSE, FALSE, 9);
    gtk_box_pack_start(GTK_BOX(v), head, FALSE, FALSE, 3);
    gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
    list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    g_signal_connect(list, "row-activated", G_CALLBACK(row_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(v), list, FALSE, FALSE, 0);
    status = label(on ? "Looking\xe2\x80\xa6" : "Off", "dim");
    gtk_box_pack_start(GTK_BOX(v), status, FALSE, FALSE, 3);
    pw_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    pw_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(pw_entry), FALSE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(pw_entry), "Password");
    g_signal_connect(pw_entry, "activate", G_CALLBACK(password), NULL);
    gtk_box_pack_start(GTK_BOX(pw_box), pw_entry, TRUE, TRUE, 6);
    gtk_box_pack_start(GTK_BOX(v), pw_box, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(v), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);
    more = gtk_button_new_with_label(is_bt ? "Bluetooth Settings\xe2\x80\xa6" : "Wi-Fi Settings\xe2\x80\xa6");
    gtk_style_context_add_class(gtk_widget_get_style_context(more), "flat");
    gtk_widget_set_halign(more, GTK_ALIGN_START);
    gtk_widget_set_can_focus(more, FALSE);
    g_signal_connect(more, "clicked", G_CALLBACK(open_settings), NULL);
    gtk_box_pack_start(GTK_BOX(v), more, FALSE, FALSE, 0);

    win = glass_window("glassd-panel", v, 290, -1);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, 2);
    gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, is_bt ? 90 : 60);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_widget_show_all(win);
    gtk_widget_hide(pw_box);
    if (!is_bt) {
        static const char *const names[] = { "nmcli", "-t", "-f", "NAME", "connection", "show", NULL };
        spawn(names, NULL, saved_listed);
    }
    if (on) refresh();
}
