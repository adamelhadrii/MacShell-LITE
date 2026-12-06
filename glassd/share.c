/* Share Wi-Fi: the connected network as a QR code a phone camera joins with, from the Wi-Fi menu.
 * NetworkManager gives the name and password (nmcli -s), qrencode draws the code. Click the password to show it,
 * Esc or a click outside closes. Made when asked, freed when closed. */
#include "common.h"
#include <glib/gstdio.h>

#define CW 340.0
#define CH 470.0

static GtkWidget *win, *area;
static GdkPixbuf *qr;
static char *ssid, *pass;
static int reveal;

void share_close(void) {
    if (win) gtk_widget_destroy(win);
    win = area = NULL;
    g_clear_object(&qr);
    if (pass) memset(pass, 0, strlen(pass));
    g_clear_pointer(&ssid, g_free); g_clear_pointer(&pass, g_free);
    reveal = 0;
    trim_later();
}

/* the WIFI: format escapes \ ; , : and " */
static void esc(GString *s, const char *v) {
    for (; *v; v++) { if (strchr("\\;,:\"", *v)) g_string_append_c(s, '\\'); g_string_append_c(s, *v); }
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), x = (W - CW) / 2, y = (H - CH) / 2;
    (void)u;
    cairo_set_source_rgba(cr, 0, 0, 0, 0.3);
    cairo_paint(cr);
    glass(cr, x, y, CW, CH, 20, 0.72);
    text(cr, "Share Wi-Fi", x + CW / 2, y + 18, 15, 700, 0.97, 0, 1);
    text(cr, "Point a phone's camera at the code to join", x + CW / 2, y + 42, 11.5, 500, 0.6, CW - 40, 1);
    rrect(cr, x + 40, y + 70, CW - 80, CW - 80, 16);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill(cr);
    if (qr) {
        int qw = gdk_pixbuf_get_width(qr);
        gdk_cairo_set_source_pixbuf(cr, qr, x + (CW - qw) / 2, y + 70 + (CW - 80 - qw) / 2);
        cairo_paint(cr);
    }
    text(cr, ssid, x + CW / 2, y + CW + 4, 15, 700, 0.97, CW - 40, 1);
    if (pass && *pass) {
        GString *dots = g_string_new(NULL);
        char *line;
        long k;
        for (k = 0; !reveal && k < MIN(g_utf8_strlen(pass, -1), 14); k++) g_string_append(dots, "\xe2\x80\xa2");
        line = g_strdup_printf("Password: %s", reveal ? pass : dots->str);
        text(cr, line, x + CW / 2, y + CW + 30, 12.5, 500, 0.8, CW - 40, 1);
        text(cr, reveal ? "Click to hide" : "Click to show", x + CW / 2, y + CW + 50, 10.5, 500, 0.45, 0, 1);
        g_free(line);
        g_string_free(dots, TRUE);
    } else text(cr, "Open network, no password", x + CW / 2, y + CW + 30, 12.5, 500, 0.7, 0, 1);
    text(cr, "Esc to close", x + CW / 2, y + CH - 26, 10.5, 500, 0.4, 0, 1);
    return FALSE;
}

static gboolean click(GtkWidget *w, GdkEventButton *e, gpointer u) {
    double W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), x = (W - CW) / 2, y = (H - CH) / 2;
    (void)u;
    if (e->x < x || e->x > x + CW || e->y < y || e->y > y + CH) { share_close(); return TRUE; }
    if (e->y > y + CW + 22 && e->y < y + CW + 66) { reveal = !reveal; gtk_widget_queue_draw(area); }
    return TRUE;
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->keyval == GDK_KEY_Escape || e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_space) share_close();
    return TRUE;
}

void share_wifi(void) {
    char *conn, *q, *cmd, *mgmt, *f;
    GString *data;
    int i;
    if (win) { share_close(); return; }
    {
        char *qe = g_find_program_in_path("qrencode");
        if (!qe) { notify_post("Share Wi-Fi", "dialog-information", "Needs one more package", "Install it with: sudo pacman -S qrencode", 0); return; }
        g_free(qe);
    }
    conn = run_out("nmcli -t -f NAME,TYPE connection show --active | awk -F: '$2==\"802-11-wireless\"{print $1; exit}'");
    if (!*conn) { notify_post("Share Wi-Fi", "network-wireless-offline", "Not connected to Wi-Fi", "Join a network first", 0); g_free(conn); return; }
    q = g_shell_quote(conn);
    cmd = g_strdup_printf("nmcli -g 802-11-wireless.ssid connection show id %s", q); ssid = run_out(cmd); g_free(cmd);
    cmd = g_strdup_printf("nmcli -s -g 802-11-wireless-security.psk connection show id %s", q); pass = run_out(cmd); g_free(cmd);
    cmd = g_strdup_printf("nmcli -g 802-11-wireless-security.key-mgmt connection show id %s", q); mgmt = run_out(cmd); g_free(cmd);
    if (!*ssid) { g_free(ssid); ssid = g_strdup(conn); }
    data = g_string_new("WIFI:");
    if (*mgmt && strcmp(mgmt, "none") && strcmp(mgmt, "owe")) g_string_append(data, "T:WPA;");
    else g_string_append(data, "T:nopass;");
    g_string_append(data, "S:"); esc(data, ssid); g_string_append(data, ";");
    if (*pass) { g_string_append(data, "P:"); esc(data, pass); g_string_append(data, ";"); }
    g_string_append(data, ";");
    /* qrencode reads the text from stdin, so the password is never on a command line other processes can see */
    f = g_build_filename(g_get_user_runtime_dir(), "glassd-wifi-qr.png", NULL);
    {
        const char *argv[] = { "qrencode", "-t", "PNG", "-s", "8", "-m", "0", "-l", "M", "-o", f, NULL };
        GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
        if (p) { g_subprocess_communicate_utf8(p, data->str, NULL, NULL, NULL, NULL); g_object_unref(p); }
    }
    memset(data->str, 0, data->len);
    g_string_free(data, TRUE);
    qr = gdk_pixbuf_new_from_file_at_scale(f, CW - 112, CW - 112, TRUE, NULL);
    g_unlink(f);
    g_free(f); g_free(q); g_free(conn); g_free(mgmt);
    if (!qr) { notify_post("Share Wi-Fi", "dialog-error", "Could not make the code", NULL, 0); share_close(); return; }
    win = layer_window("glassd-share", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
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
