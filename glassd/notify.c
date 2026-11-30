/* org.freedesktop.Notifications: glass banners, history for the control centre, Do Not Disturb. */
#include "common.h"

typedef struct { guint32 id; GtkWidget *win; char *summary, *body; GdkPixbuf *icon; int has_default; guint timer; } Banner;

static GList *banners, *history;
static GDBusConnection *conn;
static guint32 next_id = 1;
static int dnd;
#define BW 340
#define BH 72

int notify_dnd_get(void) { return dnd; }
void notify_dnd_set(int on) { dnd = on; }
GList *notify_history(void) { return history; }
void notify_clear(void) { g_list_free_full(history, g_free); history = NULL; }

static void emit(const char *signal, GVariant *args) {
    if (conn) g_dbus_connection_emit_signal(conn, NULL, "/org/freedesktop/Notifications", "org.freedesktop.Notifications", signal, args, NULL);
}

static void restack(void) {
    GList *l;
    int y = 28;
    for (l = banners; l; l = l->next, y += BH + 10)
        gtk_layer_set_margin(GTK_WINDOW(((Banner *)l->data)->win), GTK_LAYER_SHELL_EDGE_TOP, y);
}

static void close_banner(Banner *b, int reason) {
    banners = g_list_remove(banners, b);
    if (b->timer) g_source_remove(b->timer);
    emit("NotificationClosed", g_variant_new("(uu)", b->id, reason));
    gtk_widget_destroy(b->win);
    g_clear_object(&b->icon);
    g_free(b->summary);
    g_free(b->body);
    g_free(b);
    restack();
}

static gboolean expire(gpointer d) {
    Banner *b = d;
    b->timer = 0;
    close_banner(b, 1);
    return G_SOURCE_REMOVE;
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer d) {
    Banner *b = d;
    double tx = 16;
    (void)w;
    glass(cr, 0, 0, BW, BH, 20, 0.52);
    if (b->icon) {
        gdk_cairo_set_source_pixbuf(cr, b->icon, 16, (BH - gdk_pixbuf_get_height(b->icon)) / 2);
        cairo_paint(cr);
        tx = 66;
    }
    text(cr, b->summary, tx, *b->body ? 17 : 27, 13, 600, 0.98, BW - tx - 16, 0);
    text(cr, b->body, tx, 38, 12.5, 400, 0.82, BW - tx - 16, 0);
    return FALSE;
}

static gboolean click(GtkWidget *w, GdkEventButton *e, gpointer d) {
    Banner *b = d;
    (void)w;
    if (e->button == 1 && b->has_default) emit("ActionInvoked", g_variant_new("(us)", b->id, "default"));
    close_banner(b, 2);
    return TRUE;
}

static GdkPixbuf *load_icon(const char *name) {
    if (!name || !*name) return NULL;
    if (g_str_has_prefix(name, "file://")) name += 7;
    if (name[0] == '/') return gdk_pixbuf_new_from_file_at_size(name, 40, 40, NULL);
    return gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), name, 40, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
}

static char *plain(const char *s) {       /* drop markup tags and line breaks */
    GString *o = g_string_new(NULL);
    int tag = 0;
    for (; s && *s; s++) {
        if (*s == '<') tag = 1;
        else if (*s == '>') tag = 0;
        else if (!tag) g_string_append_c(o, *s == '\n' ? ' ' : *s);
    }
    return g_string_free(o, FALSE);
}

static guint32 show(const char *app, guint32 replaces, const char *icon, const char *summary, const char *body,
                    const char **actions, int timeout, int urgency) {
    Banner *b;
    GList *l;
    GtkWidget *area;
    guint32 id = replaces ? replaces : next_id++;
    history = g_list_prepend(history, g_strdup_printf("%s\n%s", summary, body));
    while (g_list_length(history) > 20) {
        GList *last = g_list_last(history);
        g_free(last->data);
        history = g_list_delete_link(history, last);
    }
    for (l = banners; l; l = l->next)
        if (((Banner *)l->data)->id == id) { close_banner(l->data, 4); break; }
    if (dnd && urgency < 2) return id;
    if (g_list_length(banners) >= 4) close_banner(g_list_last(banners)->data, 4);

    b = g_new0(Banner, 1);
    b->id = id;
    b->summary = plain(summary);
    b->body = plain(body);
    b->icon = load_icon(icon);
    if (!b->icon) b->icon = load_icon(app);
    b->has_default = actions && g_strv_contains(actions, "default");
    b->win = layer_window("glassd-popup", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_anchor(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_RIGHT, 10);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(b->win), -1);
    area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, BW, BH);
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), b);
    g_signal_connect(area, "button-press-event", G_CALLBACK(click), b);
    gtk_container_add(GTK_CONTAINER(b->win), area);
    banners = g_list_prepend(banners, b);
    restack();
    gtk_widget_show_all(b->win);
    if (urgency < 2 && timeout != 0) b->timer = g_timeout_add(timeout > 0 ? timeout : (int)(cfg_num("notify.seconds", 6) * 1000), expire, b);
    return id;
}

static const char xml[] =
    "<node><interface name='org.freedesktop.Notifications'>"
    "<method name='Notify'><arg type='s' direction='in'/><arg type='u' direction='in'/><arg type='s' direction='in'/>"
    "<arg type='s' direction='in'/><arg type='s' direction='in'/><arg type='as' direction='in'/>"
    "<arg type='a{sv}' direction='in'/><arg type='i' direction='in'/><arg type='u' direction='out'/></method>"
    "<method name='CloseNotification'><arg type='u' direction='in'/></method>"
    "<method name='GetCapabilities'><arg type='as' direction='out'/></method>"
    "<method name='GetServerInformation'><arg type='s' direction='out'/><arg type='s' direction='out'/>"
    "<arg type='s' direction='out'/><arg type='s' direction='out'/></method>"
    "<signal name='NotificationClosed'><arg type='u'/><arg type='u'/></signal>"
    "<signal name='ActionInvoked'><arg type='u'/><arg type='s'/></signal>"
    "</interface></node>";

static void call(GDBusConnection *c, const char *sender, const char *path, const char *iface, const char *method,
                 GVariant *args, GDBusMethodInvocation *inv, gpointer u) {
    (void)c; (void)sender; (void)path; (void)iface; (void)u;
    if (!strcmp(method, "Notify")) {
        const char *app, *icon, *summary, *body, **actions;
        guint32 rep, id;
        GVariant *hints;
        gint32 timeout;
        guchar urg = 1;
        g_variant_get(args, "(&su&s&s&s^a&s@a{sv}i)", &app, &rep, &icon, &summary, &body, &actions, &hints, &timeout);
        g_variant_lookup(hints, "urgency", "y", &urg);
        id = show(app, rep, icon, summary, body, actions, timeout, urg);
        g_dbus_method_invocation_return_value(inv, g_variant_new("(u)", id));
        g_free(actions);
        g_variant_unref(hints);
    } else if (!strcmp(method, "CloseNotification")) {
        guint32 id;
        GList *l;
        g_variant_get(args, "(u)", &id);
        for (l = banners; l; l = l->next)
            if (((Banner *)l->data)->id == id) { close_banner(l->data, 3); break; }
        g_dbus_method_invocation_return_value(inv, NULL);
    } else if (!strcmp(method, "GetCapabilities")) {
        const char *caps[] = { "body", "actions", NULL };
        g_dbus_method_invocation_return_value(inv, g_variant_new("(^as)", caps));
    } else {
        g_dbus_method_invocation_return_value(inv, g_variant_new("(ssss)", "glassd", "glassd", "1.0", "1.2"));
    }
}

static void acquired(GDBusConnection *c, const char *name, gpointer u) {
    static const GDBusInterfaceVTable vt = { call, NULL, NULL, { 0 } };
    GDBusNodeInfo *n = g_dbus_node_info_new_for_xml(xml, NULL);
    (void)name; (void)u;
    conn = c;
    g_dbus_connection_register_object(c, "/org/freedesktop/Notifications", n->interfaces[0], &vt, NULL, NULL, NULL);
}

void notify_init(void) {
    g_bus_own_name(G_BUS_TYPE_SESSION, "org.freedesktop.Notifications", G_BUS_NAME_OWNER_FLAGS_NONE,
                   acquired, NULL, NULL, NULL, NULL);
}
