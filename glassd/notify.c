/* org.freedesktop.Notifications: glass banners like macOS, history for Notification Center, Do Not Disturb.
 * Banners show the app's icon or the picture the sender attached (image-data / image-path: chat avatars,
 * album art), the app name and age, up to three action buttons, and a close button on hover. Hovering
 * holds a banner; a click runs its default action. A short sound plays unless the sender or Do Not Disturb
 * says not to. */
#include "common.h"

typedef struct {
    guint32 id;
    Note *note;
    GtkWidget *win, *area;
    char **actions;               /* key, label pairs, "default" left out */
    int has_default, hover, hot;  /* hot: the button under the pointer, 0 close, 1.. actions */
    guint timer;
    int timeout;
} Banner;

static GList *banners, *history;
static GDBusConnection *conn;
static guint32 next_id = 1;
static int dnd = -1;
static void (*listener)(void);
#define BW 356
#define BH 74
#define ACT_H 34

static int banner_h(Banner *b) { return BH + (b->actions && b->actions[0] ? ACT_H : 0); }
int notify_height(void) {
    GList *l;
    int h = 0;
    for (l = banners; l; l = l->next) h += banner_h(l->data) + 10;
    return h;
}

static int unseen;

/* the menu bar's bell reads this file: "<unseen> <dnd>" */
static void changed(void) {
    char *f = g_build_filename(g_get_user_runtime_dir(), "glassd-notes", NULL), *v = g_strdup_printf("%d %d\n", unseen, dnd > 0 || focus_reason());
    g_file_set_contents(f, v, -1, NULL);
    g_free(f); g_free(v);
    run("pkill -RTMIN+8 -x waybar");
    if (listener) listener();
    dock_refresh();
}

void notify_refresh(void) { changed(); }

void notify_seen(void) { if (unseen) { unseen = 0; changed(); } }

static int same_app(const char *note_app, const char *a) {
    char *x, *y;
    int r;
    if (!note_app || !a || !*a) return 0;
    x = g_ascii_strdown(note_app, -1); y = g_ascii_strdown(a, -1);
    r = !strcmp(x, y) || (strlen(y) > 3 && strstr(x, y)) || (strlen(x) > 3 && strstr(y, x));
    g_free(x); g_free(y);
    return r;
}

/* how many notifications from this app arrived since it last had focus */
int notify_badge(const char *id, const char *name, const char *wmclass) {
    GList *l;
    int n = 0;
    if (!cfg_bool("dock.badges", 1)) return 0;
    for (l = history; l; l = l->next) {
        Note *nt = l->data;
        if (!nt->read && (same_app(nt->app, id) || same_app(nt->app, name) || same_app(nt->app, wmclass))) n++;
    }
    return n;
}

void notify_app_seen(const char *cls) {
    GList *l;
    int any = 0;
    for (l = history; l; l = l->next) {
        Note *nt = l->data;
        if (!nt->read && same_app(nt->app, cls)) { nt->read = 1; any = 1; }
    }
    if (any) dock_refresh();
}

int notify_dnd_get(void) { if (dnd < 0) dnd = cfg_bool("notify.dnd", 0); return dnd; }
void notify_dnd_set(int on) { dnd = on; cfg_set_bool("notify.dnd", on); changed(); }
GList *notify_history(void) { return history; }
void notify_listen(void (*changed)(void)) { listener = changed; }

void note_free(Note *n) {
    g_free(n->app); g_free(n->summary); g_free(n->body); g_free(n->icon);
    g_clear_object(&n->image);
    g_free(n);
}

void notify_clear(void) {
    g_list_free_full(history, (GDestroyNotify)note_free);
    history = NULL;
    changed();
}

void notify_forget(Note *n) {
    history = g_list_remove(history, n);
    note_free(n);
    changed();
}

void notify_forget_app(const char *app) {
    GList *l = history;
    while (l) {
        GList *next = l->next;
        Note *n = l->data;
        if (!g_strcmp0(n->app, app)) { note_free(n); history = g_list_delete_link(history, l); }
        l = next;
    }
    changed();
}

static Note *note_dup(Note *n) {
    Note *c = g_memdup2(n, sizeof *n);
    c->app = g_strdup(n->app); c->summary = g_strdup(n->summary); c->body = g_strdup(n->body); c->icon = g_strdup(n->icon);
    if (n->image) g_object_ref(n->image);
    return c;
}

/* notify.muted: a comma separated list of app names whose banners stay hidden */
int notify_app_muted(const char *app) {
    char **v;
    int r = 0, i;
    if (!app) return 0;
    v = g_strsplit(cfg_str("notify.muted", ""), ",", -1);
    for (i = 0; v[i]; i++) if (*v[i] && !g_ascii_strcasecmp(v[i], app)) r = 1;
    g_strfreev(v);
    return r;
}

void notify_mute_app(const char *app, int mute) {
    char **v = g_strsplit(cfg_str("notify.muted", ""), ",", -1);
    GString *o = g_string_new(NULL);
    int i;
    for (i = 0; v[i]; i++) if (*v[i] && g_ascii_strcasecmp(v[i], app)) g_string_append_printf(o, "%s%s", o->len ? "," : "", v[i]);
    if (mute) g_string_append_printf(o, "%s%s", o->len ? "," : "", app);
    cfg_set_str("notify.muted", o->str);
    g_strfreev(v);
    g_string_free(o, TRUE);
}

/* bring the sender forward: its first window whose class looks like the app name */
void notify_focus_app(const char *app) {
    JsonNode *c = hypr_json("j/clients");
    guint i;
    for (i = 0; app && c && JSON_NODE_HOLDS_ARRAY(c) && i < json_array_get_length(json_node_get_array(c)); i++) {
        JsonObject *o = json_array_get_object_element(json_node_get_array(c), i);
        const char *cls = json_object_get_string_member_with_default(o, "class", "");
        char *a = g_ascii_strdown(app, -1), *k = g_ascii_strdown(cls, -1);
        int hit = *k && (strstr(k, a) || strstr(a, k));
        g_free(a); g_free(k);
        if (hit) {
            char *s = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", json_object_get_string_member_with_default(o, "address", ""));
            hypr_dispatch(s);
            g_free(s);
            break;
        }
    }
    if (c) json_node_unref(c);
}

char *note_age(gint64 t) {
    gint64 s = (g_get_real_time() - t) / 1000000;
    if (s < 60) return g_strdup("now");
    if (s < 3600) return g_strdup_printf("%dm ago", (int)(s / 60));
    if (s < 86400) return g_strdup_printf("%dh ago", (int)(s / 3600));
    return g_strdup_printf("%dd ago", (int)(s / 86400));
}

static void emit(const char *signal, GVariant *args) {
    if (conn) g_dbus_connection_emit_signal(conn, NULL, "/org/freedesktop/Notifications", "org.freedesktop.Notifications", signal, args, NULL);
}

static void restack(void) {
    GList *l;
    int y = 28;
    for (l = banners; l; l = l->next) {
        Banner *b = l->data;
        gtk_layer_set_margin(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_TOP, y);
        y += banner_h(b) + 10;
    }
}

static void close_banner(Banner *b, int reason) {
    banners = g_list_remove(banners, b);
    if (b->timer) g_source_remove(b->timer);
    emit("NotificationClosed", g_variant_new("(uu)", b->id, reason));
    gtk_widget_destroy(b->win);
    g_strfreev(b->actions);
    note_free(b->note);
    g_free(b);
    restack();
    if (!banners) trim_later();
}

/* Notification Center opened: the banners on screen are in its list already */
void notify_hide_banners(void) { while (banners) close_banner(banners->data, 1); }

static gboolean expire(gpointer d) {
    Banner *b = d;
    b->timer = 0;
    if (b->hover) return G_SOURCE_REMOVE;          /* leaving restarts it */
    close_banner(b, 1);
    return G_SOURCE_REMOVE;
}

void note_picture(cairo_t *cr, Note *n, double x, double y, double size) {
    GdkPixbuf *p = n->image;
    GdkPixbuf *icon = NULL;
    if (!p && n->icon) {
        if (n->icon[0] == '/') icon = gdk_pixbuf_new_from_file_at_size(n->icon, size * 2, size * 2, NULL);
        else icon = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), n->icon, size * 2, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        p = icon;
    }
    if (!p && n->app) {
        char *low = g_ascii_strdown(n->app, -1);
        icon = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), low, size * 2, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        g_free(low);
        p = icon;
    }
    if (!p) icon = p = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), "dialog-information", size * 2, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    if (p) {
        double k = size / MAX(gdk_pixbuf_get_width(p), gdk_pixbuf_get_height(p));
        cairo_save(cr);
        if (n->image) { rrect(cr, x, y, size, size, size * 0.22); cairo_clip(cr); }
        cairo_translate(cr, x + (size - gdk_pixbuf_get_width(p) * k) / 2, y + (size - gdk_pixbuf_get_height(p) * k) / 2);
        cairo_scale(cr, k, k);
        gdk_cairo_set_source_pixbuf(cr, p, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    if (icon) g_object_unref(icon);
}

/* the app icon in a corner of an attached picture, as macOS does for chat avatars */
static void badge(cairo_t *cr, Note *n, double x, double y) {
    Note tmp = *n;
    if (!n->image) return;
    tmp.image = NULL;
    note_picture(cr, &tmp, x, y, 18);
}

static int n_actions(Banner *b) { return b->actions ? g_strv_length(b->actions) / 2 : 0; }

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer d) {
    Banner *b = d;
    Note *n = b->note;
    double tx = 62, H = banner_h(b);
    char *age = note_age(n->time);
    int i, k = n_actions(b);
    (void)w;
    glass(cr, 0, 0, BW, H, 20, 0.52);
    note_picture(cr, n, 14, 17, 38);
    badge(cr, n, 38, 41);
    text(cr, n->app && *n->app ? n->app : "Notification", tx, 9, 10.5, 600, 0.55, BW - tx - 70, 0);
    text(cr, age, BW - 14, 9, 10.5, 500, 0.5, 0, 2);
    text(cr, n->summary, tx, 24, 13, 650, 0.98, BW - tx - 16, 0);
    if (*n->body) {
        PangoLayout *l = pango_cairo_create_layout(cr);
        PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
        pango_font_description_set_absolute_size(f, 12.5 * PANGO_SCALE);
        pango_layout_set_font_description(l, f);
        pango_layout_set_text(l, n->body, -1);
        pango_layout_set_width(l, (BW - tx - 16) * PANGO_SCALE);
        pango_layout_set_height(l, -2);                    /* two lines at most */
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.82);
        cairo_move_to(cr, tx, 41);
        pango_cairo_show_layout(cr, l);
        pango_font_description_free(f);
        g_object_unref(l);
    }
    for (i = 0; i < k; i++) {                               /* action buttons share the bottom row */
        double bw = (BW - 24 - (k - 1) * 8) / k, bx = 12 + i * (bw + 8), by = BH - 2;
        rrect(cr, bx, by, bw, 26, 9);
        cairo_set_source_rgba(cr, 1, 1, 1, b->hot == i + 1 ? 0.26 : 0.13);
        cairo_fill(cr);
        text(cr, b->actions[i * 2 + 1], bx + bw / 2, by + 5, 12, 600, 0.95, bw - 12, 1);
    }
    if (b->hover) {                                         /* close button on the top-left corner */
        cairo_new_path(cr);
        cairo_arc(cr, 11, 11, 9, 0, 2 * G_PI);
        cairo_set_source_rgba(cr, 0.16, 0.17, 0.20, b->hot == 0 ? 1 : 0.85);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.35);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
        cairo_set_line_width(cr, 1.6);
        cairo_move_to(cr, 8, 8); cairo_line_to(cr, 14, 14);
        cairo_move_to(cr, 14, 8); cairo_line_to(cr, 8, 14);
        cairo_stroke(cr);
    }
    g_free(age);
    return FALSE;
}

static int hit(Banner *b, double x, double y) {
    int i, k = n_actions(b);
    if (hypot(x - 11, y - 11) < 11) return 0;
    for (i = 0; i < k; i++) {
        double bw = (BW - 24 - (k - 1) * 8) / k, bx = 12 + i * (bw + 8);
        if (x >= bx && x <= bx + bw && y >= BH - 2 && y <= BH + 24) return i + 1;
    }
    return -1;
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer d) {
    Banner *b = d;
    int h = hit(b, e->x, e->y);
    (void)w;
    if (h != b->hot) { b->hot = h; gtk_widget_queue_draw(b->area); }
    return FALSE;
}

static gboolean cross(GtkWidget *w, GdkEventCrossing *e, gpointer d) {
    Banner *b = d;
    (void)w;
    b->hover = e->type == GDK_ENTER_NOTIFY;
    if (!b->hover) b->hot = -1;
    if (!b->hover && !b->timer && b->timeout > 0) b->timer = g_timeout_add(2000, expire, b);
    gtk_widget_queue_draw(b->area);
    return FALSE;
}

static gboolean click(GtkWidget *w, GdkEventButton *e, gpointer d) {
    Banner *b = d;
    int h = hit(b, e->x, e->y);
    (void)w;
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    if (h >= 1) emit("ActionInvoked", g_variant_new("(us)", b->id, b->actions[(h - 1) * 2]));
    else if (h < 0 && e->button == 1 && b->has_default) emit("ActionInvoked", g_variant_new("(us)", b->id, "default"));
    else if (h < 0 && e->button == 1) notify_focus_app(b->note->app);   /* no action of its own: bring the app forward */
    close_banner(b, 2);
    return TRUE;
}

static GdkPixbuf *from_image_data(GVariant *v) {
    gint w, h, stride, bps, ch;
    gboolean alpha;
    GVariant *data;
    GdkPixbuf *p = NULL;
    gsize len;
    const guchar *px;
    if (!g_variant_is_of_type(v, G_VARIANT_TYPE("(iiibiiay)"))) return NULL;
    g_variant_get(v, "(iiibii@ay)", &w, &h, &stride, &alpha, &bps, &ch, &data);
    px = g_variant_get_fixed_array(data, &len, 1);
    if (bps == 8 && w > 0 && h > 0 && (gsize)stride * (h - 1) + w * ch <= len) {
        GBytes *bytes = g_bytes_new(px, len);
        GdkPixbuf *full = gdk_pixbuf_new_from_bytes(bytes, GDK_COLORSPACE_RGB, alpha, 8, w, h, stride);
        double k = 96.0 / MAX(w, h);
        p = k < 1 ? gdk_pixbuf_scale_simple(full, MAX(1, w * k), MAX(1, h * k), GDK_INTERP_BILINEAR) : g_object_ref(full);
        g_object_unref(full);
        g_bytes_unref(bytes);
    }
    g_variant_unref(data);
    return p;
}

static char *plain(const char *s) {       /* drop markup tags and decode the common entities */
    GString *o = g_string_new(NULL);
    int tag = 0;
    for (; s && *s; s++) {
        if (*s == '<') tag = 1;
        else if (*s == '>') tag = 0;
        else if (!tag) {
            if (*s == '&') {
                static const struct { const char *e, *c; } ent[] = { { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&apos;", "'" }, { "&#39;", "'" } };
                guint k;
                int done = 0;
                for (k = 0; k < G_N_ELEMENTS(ent) && !done; k++)
                    if (g_str_has_prefix(s, ent[k].e)) { g_string_append(o, ent[k].c); s += strlen(ent[k].e) - 1; done = 1; }
                if (done) continue;
            }
            g_string_append_c(o, *s == '\n' ? ' ' : *s);
        }
    }
    return g_string_free(o, FALSE);
}

static guint32 show(const char *app, guint32 replaces, const char *icon, const char *summary, const char *body,
                    const char **actions, GVariant *hints, int timeout) {
    Banner *b;
    GList *l;
    GtkWidget *area;
    Note *n;
    guint32 id = replaces ? replaces : next_id++;
    guchar urgency = 1;
    gboolean transient = FALSE, quiet = FALSE;
    const char *path = NULL, *sound = NULL;
    GVariant *img;
    int i, k;
    g_variant_lookup(hints, "urgency", "y", &urgency);
    g_variant_lookup(hints, "transient", "b", &transient);
    g_variant_lookup(hints, "suppress-sound", "b", &quiet);
    if (!g_variant_lookup(hints, "image-path", "&s", &path)) g_variant_lookup(hints, "image_path", "&s", &path);
    g_variant_lookup(hints, "sound-name", "&s", &sound);

    n = g_new0(Note, 1);
    n->id = id;
    n->app = g_strdup(app && *app ? app : NULL);
    n->summary = plain(summary);
    n->body = plain(body);
    n->time = g_get_real_time();
    n->icon = g_strdup(icon && *icon ? (g_str_has_prefix(icon, "file://") ? icon + 7 : icon) : NULL);
    if ((img = g_variant_lookup_value(hints, "image-data", NULL)) || (img = g_variant_lookup_value(hints, "image_data", NULL)) ||
        (img = g_variant_lookup_value(hints, "icon_data", NULL))) {
        n->image = from_image_data(img);
        g_variant_unref(img);
    }
    if (!n->image && path && *path) {
        const char *f = g_str_has_prefix(path, "file://") ? path + 7 : path;
        if (f[0] == '/') n->image = gdk_pixbuf_new_from_file_at_size(f, 96, 96, NULL);
    }

    {   /* from the app you are looking at: no badge for it */
        JsonNode *aw = hypr_json("j/activewindow");
        if (aw && JSON_NODE_HOLDS_OBJECT(aw)) n->read = same_app(n->app, json_object_get_string_member_with_default(json_node_get_object(aw), "class", ""));
        if (aw) json_node_unref(aw);
    }
    for (l = banners; l; l = l->next)
        if (((Banner *)l->data)->id == id) { close_banner(l->data, 4); break; }
    for (l = history; l; l = l->next)                 /* a replaced notification replaces its history entry too */
        if (((Note *)l->data)->id == id) { note_free(l->data); history = g_list_delete_link(history, l); break; }
    if (!transient) {
        history = g_list_prepend(history, n);
        while (g_list_length(history) > 50) {
            GList *last = g_list_last(history);
            note_free(last->data);
            history = g_list_delete_link(history, last);
        }
        unseen++;
        changed();
    }
    if (((notify_dnd_get() || focus_reason()) && urgency < 2) || notify_app_muted(n->app)) { if (transient) note_free(n); return id; }
    if (!quiet && cfg_bool("notify.sound", 1)) {
        char *cmd = g_strdup_printf("canberra-gtk-play -i %s 2>/dev/null",
                                    sound && g_regex_match_simple("^[a-z0-9-]+$", sound, 0, 0) ? sound : "message-new-instant");
        run(cmd);
        g_free(cmd);
    }
    if (g_list_length(banners) >= 4) close_banner(g_list_last(banners)->data, 4);

    b = g_new0(Banner, 1);
    b->id = id;
    b->note = note_dup(n);
    if (transient) note_free(n);
    b->hot = -1;
    b->has_default = actions && g_strv_contains(actions, "default");
    for (k = 0, i = 0; actions && actions[i] && actions[i + 1]; i += 2) if (strcmp(actions[i], "default")) k++;
    if (k) {
        int j = 0;
        b->actions = g_new0(char *, MIN(k, 3) * 2 + 1);
        for (i = 0; actions[i] && actions[i + 1] && j < 6; i += 2)
            if (strcmp(actions[i], "default")) { b->actions[j++] = g_strdup(actions[i]); b->actions[j++] = plain(actions[i + 1]); }
    }
    b->win = layer_window("glassd-popup", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_anchor(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_margin(GTK_WINDOW(b->win), GTK_LAYER_SHELL_EDGE_RIGHT, 10);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(b->win), -1);
    b->area = area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, BW, banner_h(b));
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK | GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), b);
    g_signal_connect(area, "button-press-event", G_CALLBACK(click), b);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(motion), b);
    g_signal_connect(area, "enter-notify-event", G_CALLBACK(cross), b);
    g_signal_connect(area, "leave-notify-event", G_CALLBACK(cross), b);
    gtk_container_add(GTK_CONTAINER(b->win), area);
    banners = g_list_prepend(banners, b);
    restack();
    gtk_widget_show_all(b->win);
    b->timeout = urgency < 2 && timeout != 0 ? (timeout > 0 ? timeout : (int)(cfg_num("notify.seconds", 6) * 1000)) : 0;
    if (b->timeout) b->timer = g_timeout_add(b->timeout, expire, b);
    return id;
}

/* a notification of glassd's own (battery, timers) */
void notify_post(const char *app, const char *icon, const char *summary, const char *body, int urgent) {
    GVariantBuilder b;
    GVariant *h;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    if (urgent) g_variant_builder_add(&b, "{sv}", "urgency", g_variant_new_byte(2));
    h = g_variant_ref_sink(g_variant_builder_end(&b));
    show(app, 0, icon, summary, body, NULL, h, -1);
    g_variant_unref(h);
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
        g_variant_get(args, "(&su&s&s&s^a&s@a{sv}i)", &app, &rep, &icon, &summary, &body, &actions, &hints, &timeout);
        id = show(app, rep, icon, summary, body, actions, hints, timeout);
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
        const char *caps[] = { "body", "actions", "body-markup", "icon-static", "persistence", "sound", NULL };
        g_dbus_method_invocation_return_value(inv, g_variant_new("(^as)", caps));
    } else {
        g_dbus_method_invocation_return_value(inv, g_variant_new("(ssss)", "glassd", "glassd", "1.1", "1.2"));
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
    notify_dnd_get();
    changed();
    g_bus_own_name(G_BUS_TYPE_SESSION, "org.freedesktop.Notifications", G_BUS_NAME_OWNER_FLAGS_NONE,
                   acquired, NULL, NULL, NULL, NULL);
}
