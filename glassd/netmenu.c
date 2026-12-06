/* Wi-Fi and Bluetooth menus. Network and device names are untrusted: they only ever travel as argv entries. */
#include "common.h"
#include <signal.h>

static GtkWidget *win, *back, *list, *status, *pw_box, *pw_entry;
static int is_bt;
static void bt_reset(void);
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
    sound_close();
    generation++;
    g_clear_pointer(&pending_ssid, g_free);
    bt_reset();
    if (win) { gtk_widget_destroy(win); gtk_widget_destroy(back); win = back = list = NULL; trim_later(); }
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

/* ---- Bluetooth: paired devices first, then whatever a running scan finds ---- */
static char *bt_paired, *bt_found;      /* last listings, kept so either can redraw the whole menu */
static int bt_on, bt_scanning, bt_busy;
static const char *bt_note;             /* the last action's failure, shown until the next action */

static int is_mac(const char *s) { return strlen(s) == 17 && strspn(s, "0123456789ABCDEFabcdef:") == 17; }

static void add_header(const char *text) {
    GtkWidget *row = gtk_list_box_row_new();
    gtk_container_add(GTK_CONTAINER(row), label(text, "dim"));
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_widget_set_can_focus(row, FALSE);
    gtk_list_box_insert(GTK_LIST_BOX(list), row, -1);
    gtk_widget_show_all(row);
}

static void bt_render(void) {
    char **p = g_strsplit(bt_paired ? bt_paired : "", "\n", -1), **d = g_strsplit(bt_found ? bt_found : "", "\n", -1);
    GHashTable *known = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    int i, pass, shown = 0, found = 0;
    clear_list();
    for (pass = 1; pass >= 0; pass--)       /* connected devices first */
        for (i = 0; p[i]; i++) {
            char **f = g_strsplit(p[i], "\t", 3);
            if (g_strv_length(f) == 3 && is_mac(f[0])) {
                int on = g_str_has_prefix(f[1], "yes");
                const char *bat = strchr(f[1], ':');
                g_hash_table_add(known, g_strdup(f[0]));
                if (on == pass && shown < 8 && g_utf8_validate(f[2], -1, NULL)) {
                    char *right = bat ? g_strdup_printf("%s%% \xc2\xb7 Connected", bat + 1) : g_strdup(on ? "Connected" : "Not connected");
                    add_row(f[2], right, on, f[0], "");
                    g_free(right);
                    shown++;
                }
            }
            g_strfreev(f);
        }
    for (i = 0; d[i] && found < 6; i++) {    /* "Device AA:BB:CC:DD:EE:FF Name" */
        char **f = g_strsplit(d[i], " ", 3);
        if (g_strv_length(f) == 3 && !strcmp(f[0], "Device") && is_mac(f[1]) && !g_hash_table_contains(known, f[1])
            && g_utf8_validate(f[2], -1, NULL)) {
            char *nameless = g_strdelimit(g_strdup(f[1]), ":", '-');
            if (strcmp(f[2], nameless)) {      /* devices that never sent a name only repeat their address */
                if (!found) add_header("Other devices");
                add_row(f[2], "Pair", 0, f[1], "new");
                found++;
            }
            g_free(nameless);
        }
        g_strfreev(f);
    }
    if (!bt_busy) gtk_label_set_text(GTK_LABEL(status), bt_note ? bt_note : found ? "" : "Searching for devices\xe2\x80\xa6");
    g_hash_table_destroy(known);
    g_strfreev(p);
    g_strfreev(d);
}

static void bt_paired_listed(const char *out, int ok) {
    (void)ok;
    g_free(bt_paired);
    bt_paired = g_strdup(out);
    bt_render();
}

static void bt_scan(void);
static gboolean bt_scan_later(gpointer gen) {
    if (GPOINTER_TO_UINT(gen) == generation && win) bt_scan();
    return G_SOURCE_REMOVE;
}

static void bt_found_listed(const char *out, int ok) {
    (void)ok;
    bt_scanning = 0;
    if (bt_found && !strcmp(bt_found, out)) return;   /* unchanged: leave the rows alone so hover and clicks are not lost */
    g_free(bt_found);
    bt_found = g_strdup(out);
    bt_render();
}

/* Discovery runs only while a bluetoothctl client holds it. One long scan stays open as long as the menu does:
   classic inquiry (headphones, speakers, phones) needs about 10 s per round, plus name requests afterwards,
   so short restarted scans never finish finding those devices. The device list is polled meanwhile. */
static GSubprocess *bt_scanner;
static guint bt_poll_id;

static gboolean bt_poll(gpointer u) {
    /* sorted by name so the rows keep their places as devices come and go */
    static const char *const argv[] = { "sh", "-c", "timeout 3 bluetoothctl devices | sort -f -k3", NULL };
    (void)u;
    if (!win || !is_bt || !bt_on) { bt_poll_id = 0; return G_SOURCE_REMOVE; }
    if (!bt_scanning && !bt_busy) { bt_scanning = 1; spawn(argv, NULL, bt_found_listed); }
    return G_SOURCE_CONTINUE;
}

static void bt_scan_stop(void) {
    if (bt_scanner) { g_subprocess_send_signal(bt_scanner, SIGTERM); g_clear_object(&bt_scanner); }  /* bluez ends discovery when the client goes */
    if (bt_poll_id) { g_source_remove(bt_poll_id); bt_poll_id = 0; }
}

static void bt_scanner_exited(GObject *src, GAsyncResult *res, gpointer gen) {
    g_subprocess_wait_finish(G_SUBPROCESS(src), res, NULL);
    if (G_SUBPROCESS(src) != bt_scanner) return;     /* stopped on purpose */
    g_clear_object(&bt_scanner);                      /* its own timeout ran out: carry on while the menu is open */
    if (GPOINTER_TO_UINT(gen) == generation && win) g_timeout_add(500, bt_scan_later, gen);
}

static void bt_scan(void) {
    /* --timeout caps the scan if glassd itself dies; it is restarted when it runs out */
    static const char *const argv[] = { "bluetoothctl", "--timeout", "120", "scan", "on", NULL };
    if (bt_busy || !bt_on || !win || !is_bt) return;
    if (!bt_scanner) {
        bt_scanner = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
        if (bt_scanner) g_subprocess_wait_async(bt_scanner, NULL, bt_scanner_exited, GUINT_TO_POINTER(generation));
    }
    if (!bt_poll_id) bt_poll_id = g_timeout_add(1500, bt_poll, NULL);
    bt_poll(NULL);
}

static void bt_reset(void) {
    bt_scan_stop();
    g_clear_pointer(&bt_paired, g_free);
    g_clear_pointer(&bt_found, g_free);
    bt_scanning = bt_busy = 0;
    bt_note = NULL;
}

static const char *bt_failed;
static void bt_acted(const char *out, int ok) {
    (void)out;
    bt_busy = 0;
    bt_note = ok ? NULL : bt_failed;
    refresh();
    bt_scan();
}

static void bt_powered(const char *out, int ok) {
    (void)out;
    bt_on = ok;
    if (!ok) { gtk_label_set_text(GTK_LABEL(status), "Could not turn Bluetooth on"); return; }
    bt_note = NULL;
    refresh();
    bt_scan();
}

static void refresh(void) {
    /* cached results appear at once; a second pass rescans (several seconds) and updates the list */
    static const char *const wifi[] = { "nmcli", "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID", "device", "wifi", "list", "--rescan", "no", NULL };
    static const char *const rescan[] = { "nmcli", "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID", "device", "wifi", "list", "--rescan", "auto", NULL };
    /* one "Connected" lookup for all devices: `info` also prints BREDR./LE.Connected lines */
    static const char *const bt[] = { "sh", "-c",
        "c=$(timeout 3 bluetoothctl devices Connected); timeout 3 bluetoothctl devices Paired | while read -r _ mac name; do "
        "case \"$c\" in *\"$mac\"*) on=yes; b=$(timeout 2 bluetoothctl info \"$mac\" | sed -n 's/.*Battery Percentage:.*(\\([0-9]*\\)).*/\\1/p'); [ -n \"$b\" ] && on=\"yes:$b\";; *) on=no;; esac; printf '%s\\t%s\\t%s\\n' \"$mac\" \"$on\" \"$name\"; done", NULL };
    spawn(is_bt ? bt : wifi, NULL, is_bt ? bt_paired_listed : wifi_listed);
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
        /* bluetoothctl's exit status is unreliable (pair can exit 0 having paired nothing), so each script checks `info` at the end */
        static const char *const pair =
            "timeout 3 bluetoothctl pairable on >/dev/null 2>&1; "
            "timeout 30 bluetoothctl --agent NoInputNoOutput --timeout 25 pair \"$1\" >/dev/null 2>&1; "
            "timeout 3 bluetoothctl info \"$1\" | grep -q '^[[:space:]]Paired: yes' || exit 1; "
            "timeout 5 bluetoothctl trust \"$1\" >/dev/null 2>&1; "
            "timeout 20 bluetoothctl connect \"$1\" >/dev/null 2>&1; "
            "timeout 3 bluetoothctl info \"$1\" | grep -q '^[[:space:]]Connected: yes'";
        static const char *const conn =
            "timeout 20 bluetoothctl connect \"$1\" >/dev/null 2>&1; timeout 3 bluetoothctl info \"$1\" | grep -q '^[[:space:]]Connected: yes'";
        static const char *const disc =
            "timeout 10 bluetoothctl disconnect \"$1\" >/dev/null 2>&1; ! timeout 3 bluetoothctl info \"$1\" | grep -q '^[[:space:]]Connected: yes'";
        int is_new = sec && !strcmp(sec, "new");
        const char *argv[] = { "sh", "-c", is_new ? pair : active ? disc : conn, "sh", id, NULL };
        if (bt_busy || !id || !is_mac(id)) return;
        bt_busy = 1;
        bt_note = NULL;
        bt_failed = is_new ? "Could not pair. Put the device in pairing mode and try again"
                  : active ? "Could not disconnect" : "Could not connect. Is the device on and nearby?";
        gtk_label_set_text(GTK_LABEL(status), is_new ? "Pairing\xe2\x80\xa6" : active ? "Disconnecting\xe2\x80\xa6" : "Connecting\xe2\x80\xa6");
        bt_scan_stop();          /* pairing goes better with discovery off; bt_acted starts it again */
        spawn(argv, NULL, bt_acted);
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
    const char *bt[] = { "sh", "-c", on ? "rfkill unblock bluetooth 2>/dev/null; timeout 5 bluetoothctl power on >/dev/null 2>&1 && "
                                          "timeout 3 bluetoothctl show | grep -q 'Powered: yes'"
                                        : "timeout 5 bluetoothctl power off", NULL };
    (void)s; (void)u;
    clear_list();
    gtk_label_set_text(GTK_LABEL(status), on ? "Looking\xe2\x80\xa6" : "Off");
    if (is_bt) { generation++; bt_reset(); bt_on = 0; }   /* drop listings still on their way */
    spawn(is_bt ? bt : wifi, NULL, on ? (is_bt ? bt_powered : connected) : NULL);
    return FALSE;
}

static void share_clicked(GtkButton *b, gpointer u) {
    (void)b; (void)u;
    panel_close();
    share_wifi();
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
    s = run_out(is_bt ? "ls /sys/class/bluetooth/hci* >/dev/null 2>&1 && timeout 2 bluetoothctl show | grep -c 'Powered: yes'" : "nmcli radio wifi");
    on = is_bt ? atoi(s) > 0 : !strcmp(s, "enabled");
    bt_on = is_bt && on;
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
    gtk_label_set_ellipsize(GTK_LABEL(status), PANGO_ELLIPSIZE_NONE);
    gtk_label_set_line_wrap(GTK_LABEL(status), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(status), 34);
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
    if (!is_bt) {                                    /* the connected network as a QR code */
        GtkWidget *share = gtk_button_new_with_label("Share Wi-Fi\xe2\x80\xa6");
        gtk_style_context_add_class(gtk_widget_get_style_context(share), "flat");
        gtk_widget_set_halign(share, GTK_ALIGN_START);
        gtk_widget_set_can_focus(share, FALSE);
        g_signal_connect(share, "clicked", G_CALLBACK(share_clicked), NULL);
        gtk_box_pack_start(GTK_BOX(v), share, FALSE, FALSE, 0);
    }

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
    if (is_bt) bt_scan();
}
