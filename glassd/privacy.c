/* Privacy dots, as in macOS: orange in the menu bar while an app records from a microphone, green while one uses
 * the camera. Click for which apps. Nothing polls:
 *   microphone  `pactl subscribe` says when a recording stream comes or goes (streams from a speaker's
 *               monitor, as visualisers use, and paused ones do not count)
 *   camera      inotify says when a /dev/video* device is opened or closed; then /proc says by whom
 * The menu bar reads $XDG_RUNTIME_DIR/glassd-privacy (Waybar signal RTMIN+11). Hidden with privacy.dots = false. */
#include "common.h"
#include <sys/inotify.h>
#include <unistd.h>
#include <glib-unix.h>

static GPtrArray *mic_apps, *cam_apps;   /* names, for the menu */
static guint later;
static GSubprocess *sub;
static int ino = -1;

static void add_unique(GPtrArray *a, const char *s) {
    guint i;
    for (i = 0; i < a->len; i++) if (!strcmp(a->pdata[i], s)) return;
    g_ptr_array_add(a, g_strdup(s));
}

/* a process's name the way people know it: the desktop file's name when it has one */
static char *pretty(const char *bin) {
    char *id = g_ascii_strdown(bin, -1), *f = g_strdup_printf("%s.desktop", id), *out = NULL;
    GDesktopAppInfo *a = g_desktop_app_info_new(f);
    if (a) { out = g_strdup(g_app_info_get_name(G_APP_INFO(a))); g_object_unref(a); }
    if (!out) { out = g_strdup(bin); if (*out) *out = g_ascii_toupper(*out); }
    g_free(id); g_free(f);
    return out;
}

static void scan_mic(void) {
    char *srcs = run_out("pactl list short sources 2>/dev/null"), *js = run_out("pactl -f json list source-outputs 2>/dev/null");
    GHashTable *monitor = g_hash_table_new(g_direct_hash, g_direct_equal);
    char **l = g_strsplit(srcs, "\n", -1);
    JsonParser *p = json_parser_new();
    int i;
    g_ptr_array_set_size(mic_apps, 0);
    for (i = 0; l[i]; i++) {
        char **f = g_strsplit(l[i], "\t", 3);
        if (f[0] && f[1] && g_str_has_suffix(f[1], ".monitor")) g_hash_table_add(monitor, GINT_TO_POINTER(atoi(f[0]) + 1));
        g_strfreev(f);
    }
    if (*js && json_parser_load_from_data(p, js, -1, NULL) && JSON_NODE_HOLDS_ARRAY(json_parser_get_root(p))) {
        JsonArray *a = json_node_get_array(json_parser_get_root(p));
        guint k;
        for (k = 0; k < json_array_get_length(a); k++) {
            JsonObject *o = json_array_get_object_element(a, k), *pr;
            const char *bin, *name, *media;
            if (json_object_get_boolean_member_with_default(o, "corked", FALSE)) continue;
            if (g_hash_table_contains(monitor, GINT_TO_POINTER((int)json_object_get_int_member_with_default(o, "source", -1) + 1))) continue;
            pr = json_object_has_member(o, "properties") ? json_object_get_object_member(o, "properties") : NULL;
            if (!pr) continue;
            bin = json_object_get_string_member_with_default(pr, "application.process.binary", "");
            name = json_object_get_string_member_with_default(pr, "application.name", "");
            media = json_object_get_string_member_with_default(pr, "media.name", "");
            if (!strcmp(media, "Peak detect") || !strcmp(bin, "pavucontrol") || !strcmp(bin, "glassd")) continue;
            if (*bin) { char *n = pretty(bin); add_unique(mic_apps, n); g_free(n); }
            else add_unique(mic_apps, *name ? name : "An app");
        }
    }
    g_object_unref(p);
    g_hash_table_destroy(monitor);
    g_strfreev(l);
    g_free(srcs); g_free(js);
}

static void scan_cam(void) {
    GDir *proc = g_dir_open("/proc", 0, NULL);
    const char *pid;
    g_ptr_array_set_size(cam_apps, 0);
    while (proc && (pid = g_dir_read_name(proc))) {
        char *fdd, *comm = NULL, *cp;
        GDir *fds;
        const char *fd;
        int uses = 0;
        if (!g_ascii_isdigit(*pid)) continue;
        fdd = g_strdup_printf("/proc/%s/fd", pid);
        fds = g_dir_open(fdd, 0, NULL);
        while (fds && !uses && (fd = g_dir_read_name(fds))) {
            char *lp = g_build_filename(fdd, fd, NULL), *t = g_file_read_link(lp, NULL);
            uses = t && g_str_has_prefix(t, "/dev/video");
            g_free(t); g_free(lp);
        }
        if (fds) g_dir_close(fds);
        cp = g_strdup_printf("/proc/%s/comm", pid);
        if (uses && g_file_get_contents(cp, &comm, NULL, NULL)) {
            char *n;
            g_strstrip(comm);
            n = !strcmp(comm, "pipewire") || !strcmp(comm, "wireplumber") ? g_strdup("An app (through PipeWire)") : pretty(comm);
            add_unique(cam_apps, n);
            g_free(n);
        }
        g_free(comm); g_free(cp); g_free(fdd);
    }
    if (proc) g_dir_close(proc);
}

static void publish(void) {
    char *f = g_build_filename(g_get_user_runtime_dir(), "glassd-privacy", NULL), *tip, *out;
    GString *t = g_string_new(NULL);
    static char *last;
    int on = cfg_bool("privacy.dots", 1);
    if (on && cam_apps->len) g_string_append(t, "<span color='#30d158'>\xe2\x97\x8f</span>");
    if (on && mic_apps->len) g_string_append(t, "<span color='#ff9f0a'>\xe2\x97\x8f</span>");
    tip = g_strdup_printf("%s%s%s", cam_apps->len ? "Camera in use" : "", cam_apps->len && mic_apps->len ? ", " : "",
                          mic_apps->len ? (cam_apps->len ? "microphone in use" : "Microphone in use") : "");
    out = t->len ? g_strdup_printf("{\"text\":\"%s\",\"tooltip\":\"%s\",\"class\":\"%s\"}", t->str, tip,
                                   cam_apps->len ? "camera" : "mic")
                 : g_strdup("{\"text\":\"\"}");
    if (g_strcmp0(out, last)) {
        g_file_set_contents(f, out, -1, NULL);
        run("pkill -RTMIN+11 -x waybar");
        g_free(last);
        last = out;
    } else g_free(out);
    g_string_free(t, TRUE);
    g_free(tip); g_free(f);
}

static gboolean rescan(gpointer u) {
    (void)u;
    later = 0;
    scan_mic();
    scan_cam();
    publish();
    return G_SOURCE_REMOVE;
}

static void soon(void) { if (!later) later = g_timeout_add(250, rescan, NULL); }

/* ── microphone: pactl subscribe, restarted if PipeWire restarts ── */
static void start_sub(void);
static gboolean restart_sub(gpointer u) { (void)u; start_sub(); return G_SOURCE_REMOVE; }

static void got_line(GObject *o, GAsyncResult *res, gpointer u) {
    GDataInputStream *in = G_DATA_INPUT_STREAM(o);
    char *line = g_data_input_stream_read_line_finish(in, res, NULL, NULL);
    (void)u;
    if (!line) {                                     /* pactl ended */
        g_object_unref(in);
        g_clear_object(&sub);
        g_timeout_add_seconds(5, restart_sub, NULL);
        soon();
        return;
    }
    if (strstr(line, "source-output") || strstr(line, "on server")) soon();
    g_free(line);
    g_data_input_stream_read_line_async(in, G_PRIORITY_LOW, NULL, got_line, NULL);
}

static void start_sub(void) {
    const char *argv[] = { "pactl", "subscribe", NULL };
    GDataInputStream *in;
    sub = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (!sub) return;
    in = g_data_input_stream_new(g_subprocess_get_stdout_pipe(sub));
    g_data_input_stream_read_line_async(in, G_PRIORITY_LOW, NULL, got_line, NULL);
}

/* ── camera: inotify on each /dev/video*, and on /dev for ones plugged in later ── */
static void watch_cams(void) {
    GDir *d = g_dir_open("/dev", 0, NULL);
    const char *e;
    while (d && (e = g_dir_read_name(d)))
        if (g_str_has_prefix(e, "video")) {
            char *p = g_build_filename("/dev", e, NULL);
            inotify_add_watch(ino, p, IN_OPEN | IN_CLOSE);
            g_free(p);
        }
    if (d) g_dir_close(d);
}

static gboolean ino_ready(gint fd, GIOCondition c, gpointer u) {
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    ssize_t n = read(fd, buf, sizeof buf), i;
    int plugged = 0;
    (void)c; (void)u;
    for (i = 0; i < n;) {
        struct inotify_event *ev = (struct inotify_event *)(buf + i);
        if ((ev->mask & IN_CREATE) && ev->len && g_str_has_prefix(ev->name, "video")) plugged = 1;
        i += sizeof *ev + ev->len;
    }
    if (plugged) watch_cams();
    soon();
    return G_SOURCE_CONTINUE;
}

void privacy_init(void) {
    mic_apps = g_ptr_array_new_with_free_func(g_free);
    cam_apps = g_ptr_array_new_with_free_func(g_free);
    start_sub();
    ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (ino >= 0) {
        inotify_add_watch(ino, "/dev", IN_CREATE);
        watch_cams();
        g_unix_fd_add(ino, G_IO_IN, ino_ready, NULL);
    }
    rescan(NULL);
}

/* Settings turned the dots on or off */
void privacy_changed(void) { if (mic_apps) publish(); }

static void chosen(int id, gpointer u) {
    (void)u;
    if (id == 1) settings_open("sound");
}

/* `glassd privacy`: the menu under the dots */
void privacy_menu(void) {
    MenuItem m[32];
    int n = 0;
    guint i;
    if (!mic_apps) return;
    rescan(NULL);
    if (cam_apps->len) {
        m[n++] = (MenuItem){ "Camera", 0, MENU_HEAD, NULL };
        for (i = 0; i < cam_apps->len && n < 12; i++) m[n++] = (MenuItem){ cam_apps->pdata[i], 0, MENU_OFF, NULL };
    }
    if (mic_apps->len) {
        if (n) m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
        m[n++] = (MenuItem){ "Microphone", 0, MENU_HEAD, NULL };
        for (i = 0; i < mic_apps->len && n < 26; i++) m[n++] = (MenuItem){ mic_apps->pdata[i], 0, MENU_OFF, NULL };
    }
    if (!n) m[n++] = (MenuItem){ "No app is using the camera or microphone", 0, MENU_OFF, NULL };
    m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
    m[n++] = (MenuItem){ "Sound Settings\xe2\x80\xa6", 1, 0, NULL };
    menu_popup_at_pointer(m, n, chosen, NULL, NULL);
}
