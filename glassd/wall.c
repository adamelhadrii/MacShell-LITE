/* MshellPaper under MacShell-LITE: what MacShell's bar did for the wallpaper picker, done here with no extra process.
 *   - a video wallpaper pauses on screens whose desktop is hidden (windows, fullscreen, lock screen) and resumes when it shows
 *   - timed changes (rotation, time of day, light / dark pairs) start the picker's host only when one is due;
 *     the host costs about 100 MB while it runs, so it is not kept running for them
 *   - "glassd accent <colour>" lets the picker's "Tint shell" recolour the menu bar, Dock and widgets
 * Everything is driven by Hyprland events and one check a minute (two stat() calls when nothing is enabled). */
#include "common.h"
#include <malloc.h>
#include <sys/stat.h>

/* ---------------- memory: give freed heap back after a big window closes ---------------- */
static guint trim_source;
static gboolean trim_now(gpointer u) { (void)u; trim_source = 0; malloc_trim(0); return G_SOURCE_REMOVE; }
void trim_later(void) {
    if (trim_source) g_source_remove(trim_source);
    trim_source = g_timeout_add_seconds(2, trim_now, NULL);
}

static char *home_path(const char *rel) { return g_build_filename(g_get_home_dir(), rel, NULL); }

static char *video_playing(void) {
    char *p = home_path(".config/macshell/wallpaper-video"), *s = NULL;
    g_file_get_contents(p, &s, NULL, NULL);
    g_free(p);
    if (s && !*g_strstrip(s)) g_clear_pointer(&s, g_free);
    return s;
}

/* ---------------- video wallpaper: decode only what can be seen ---------------- */
static GHashTable *paused;          /* output name -> GINT 1 when paused */
static guint cover_source;
static int locked;

static int mpv_pause(const char *output, int on) {
    char *path = g_strdup_printf("%s/macshell-mpv-%s.sock", g_get_user_runtime_dir(), output);
    char *msg = g_strdup_printf("{\"command\":[\"set_property\",\"pause\",%s]}\n", on ? "true" : "false");
    GSocketClient *client;
    GSocketAddress *addr;
    GSocketConnection *conn = NULL;
    int ok = 0;
    if (g_file_test(path, G_FILE_TEST_EXISTS)) {
        client = g_socket_client_new();
        g_socket_client_set_timeout(client, 1);
        addr = g_unix_socket_address_new(path);
        conn = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, NULL);
        if (conn) {
            ok = g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(conn)), msg, strlen(msg), NULL, NULL, NULL);
            g_object_unref(conn);
        }
        g_object_unref(addr);
        g_object_unref(client);
    }
    g_free(msg);
    g_free(path);
    return ok;
}

static gboolean cover_check(gpointer u) {
    char *video = video_playing();
    JsonNode *mons, *clients;
    JsonArray *ma, *ca;
    guint i, j;
    (void)u;
    cover_source = 0;
    if (!video) { g_hash_table_remove_all(paused); return G_SOURCE_REMOVE; }
    g_free(video);
    mons = hypr_json("j/monitors");
    clients = hypr_json("j/clients");
    if (mons && clients && JSON_NODE_HOLDS_ARRAY(mons) && JSON_NODE_HOLDS_ARRAY(clients)) {
        ma = json_node_get_array(mons);
        ca = json_node_get_array(clients);
        for (i = 0; i < json_array_get_length(ma); i++) {
            JsonObject *m = json_array_get_object_element(ma, i), *aw = json_object_get_object_member(m, "activeWorkspace");
            const char *name = json_object_get_string_member_with_default(m, "name", "");
            double sc = json_object_get_double_member_with_default(m, "scale", 1), area = 0;
            double mw = json_object_get_int_member_with_default(m, "width", 1) / (sc > 0 ? sc : 1);
            double mh = json_object_get_int_member_with_default(m, "height", 1) / (sc > 0 ? sc : 1);
            gint64 id = json_object_get_int_member_with_default(m, "id", -1), ws = aw ? json_object_get_int_member_with_default(aw, "id", -999) : -999;
            int full = 0, covered, was = GPOINTER_TO_INT(g_hash_table_lookup(paused, name));
            for (j = 0; j < json_array_get_length(ca) && !full; j++) {
                JsonObject *c = json_array_get_object_element(ca, j), *cw = json_object_get_object_member(c, "workspace");
                JsonArray *size = json_object_get_array_member(c, "size");
                if (!json_object_get_boolean_member_with_default(c, "mapped", TRUE) || json_object_get_boolean_member_with_default(c, "hidden", FALSE)) continue;
                if (json_object_get_int_member_with_default(c, "monitor", -2) != id || !cw || json_object_get_int_member_with_default(cw, "id", -1) != ws) continue;
                if (json_object_get_int_member_with_default(c, "fullscreen", 0) > 0) { full = 1; break; }
                if (!json_object_get_boolean_member_with_default(c, "floating", FALSE) && size && json_array_get_length(size) == 2)
                    area += MIN(json_array_get_int_element(size, 0), mw) * MIN(json_array_get_int_element(size, 1), mh);
            }
            covered = locked || full || area >= mw * mh * 0.86;
            if (covered != was && mpv_pause(name, covered))
                g_hash_table_insert(paused, g_strdup(name), GINT_TO_POINTER(covered));
        }
    }
    if (mons) json_node_unref(mons);
    if (clients) json_node_unref(clients);
    return G_SOURCE_REMOVE;
}

static void cover_soon(guint ms) {
    if (cover_source) g_source_remove(cover_source);
    cover_source = g_timeout_add(ms, cover_check, NULL);
}

/* called by dock.c for every window / workspace event Hyprland sends */
void wall_event(void) {
    static int has_video = -1;
    static gint64 checked;
    gint64 now = g_get_monotonic_time();
    if (now - checked > 5 * G_USEC_PER_SEC) {              /* the state file is watched as well; this is a cheap backstop */
        char *v = video_playing();
        has_video = v != NULL;
        g_free(v);
        checked = now;
    }
    if (has_video) cover_soon(300);
}

static guint video_retry;
static gboolean video_again(gpointer u) { (void)u; video_retry = 0; g_hash_table_remove_all(paused); cover_check(NULL); return G_SOURCE_REMOVE; }
static void video_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent ev, gpointer u) {
    (void)m; (void)f; (void)o; (void)u;
    if (ev != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT && ev != G_FILE_MONITOR_EVENT_DELETED && ev != G_FILE_MONITOR_EVENT_CREATED) return;
    /* a new video: its players start unpaused and open their sockets a moment later */
    g_hash_table_remove_all(paused);
    cover_soon(1500);
    if (video_retry) g_source_remove(video_retry);
    video_retry = g_timeout_add_seconds(5, video_again, NULL);
}

/* ---------------- timed changes ---------------- */
static gint64 started, kicked;
static char last_phase[16];

static time_t mtime_of(const char *rel) {
    struct stat st;
    char *p = home_path(rel);
    time_t t = stat(p, &st) ? 0 : st.st_mtime;
    g_free(p);
    return t;
}

static void kick(const char *what) {
    char *mp = home_path(".local/bin/mshellpaper"), *cmd;
    if (g_file_test(mp, G_FILE_TEST_IS_EXECUTABLE)) {
        cmd = g_strdup_printf("MSHELLPAPER_SCHEDULER=glassd '%s' %s", mp, what);
        run(cmd);
        g_free(cmd);
        if (!strcmp(what, "shuffle")) kicked = g_get_real_time() / G_USEC_PER_SEC;   /* rotation counts from here */
    }
    g_free(mp);
}

/* sunrise and sunset in minutes after midnight: from the weather widget when it has them, else 6:30 and 18:30 */
static void sun_times(int *rise, int *set) {
    JsonNode *n = load_json(".cache/glassd/sun.json");
    *rise = 390;
    *set = 1110;
    if (n && JSON_NODE_HOLDS_OBJECT(n)) {
        int a = json_object_get_int_member_with_default(json_node_get_object(n), "rise", 0);
        int b = json_object_get_int_member_with_default(json_node_get_object(n), "set", 0);
        if (a > 0 && b > a) { *rise = a; *set = b; }
    }
    if (n) json_node_unref(n);
}

static int host_running(void);

static gboolean schedule(gpointer u) {
    static time_t studio_t = -1, bar_t = -1;
    static int rotate, rpaused, time_aware, dynamic;
    time_t st = mtime_of(".config/macshell/wallstudio.json"), bt = mtime_of(".config/macbar/settings.json");
    gint64 now = g_get_real_time() / G_USEC_PER_SEC;
    (void)u;
    if (st != studio_t) {
        JsonNode *n = load_json(".config/macshell/wallstudio.json");
        JsonObject *o = n && JSON_NODE_HOLDS_OBJECT(n) ? json_node_get_object(n) : NULL;
        rotate = o ? json_object_get_int_member_with_default(o, "rotateMin", 0) : 0;
        rpaused = o ? json_object_get_boolean_member_with_default(o, "paused", FALSE) : 0;
        time_aware = o ? json_object_get_boolean_member_with_default(o, "timeAware", FALSE) : 0;
        if (n) json_node_unref(n);
        studio_t = st;
    }
    if (bt != bar_t) {
        JsonNode *n = load_json(".config/macbar/settings.json");
        JsonObject *o = n && JSON_NODE_HOLDS_OBJECT(n) ? json_node_get_object(n) : NULL;
        dynamic = o && !g_strcmp0(json_object_get_string_member_with_default(o, "wallpaperAppearance", ""), "dynamic")
                  && *json_object_get_string_member_with_default(o, "wpPairLight", "")
                  && *json_object_get_string_member_with_default(o, "wpPairDark", "");
        if (n) json_node_unref(n);
        bar_t = bt;
    }
    if (!(rotate > 0 && !rpaused) && !time_aware && !dynamic) { *last_phase = 0; return G_SOURCE_CONTINUE; }
    if (host_running()) return G_SOURCE_CONTINUE;         /* the picker is open: it handles everything itself */
    /* rotation: counted from the last change (the picker saves its settings when the wallpaper changes) */
    if (rotate > 0 && !rpaused && now - MAX(MAX(started, kicked), (gint64)bt) >= rotate * 60 - 1) { kick("shuffle"); return G_SOURCE_CONTINUE; }
    if (time_aware || dynamic) {
        GDateTime *t = g_date_time_new_now_local();
        int n = g_date_time_get_hour(t) * 60 + g_date_time_get_minute(t), rise, set;
        char phase[16];
        g_date_time_unref(t);
        sun_times(&rise, &set);
        /* the picker's own periods: dawn / day / dusk / night, and light from sunrise to sunset */
        g_snprintf(phase, sizeof phase, "%s-%s",
                   n >= rise - 45 && n < rise + 90 ? "dawn" : n >= rise + 90 && n < set - 90 ? "day" : n >= set - 90 && n < set + 45 ? "dusk" : "night",
                   n >= rise && n < set ? "light" : "dark");
        if (strcmp(phase, last_phase)) {
            if (*last_phase || now - started < 120) kick("tick");    /* also once after start: right picture for the hour */
            g_strlcpy(last_phase, phase, sizeof last_phase);
        }
    }
    return G_SOURCE_CONTINUE;
}

/* is the picker's host (qs -c MshellPaper) running? */
static int host_running(void) {
    GDir *d = g_dir_open("/proc", 0, NULL);
    const char *e;
    int found = 0;
    if (!d) return 0;
    while (!found && (e = g_dir_read_name(d))) {
        char *p, *s = NULL;
        gsize len = 0, k;
        if (!g_ascii_isdigit(*e)) continue;
        p = g_strdup_printf("/proc/%s/cmdline", e);
        if (g_file_get_contents(p, &s, &len, NULL) && len > 3) {
            for (k = 0; k + 1 < len; k++) if (!s[k]) s[k] = ' ';
            found = (g_str_has_prefix(s, "qs ") || g_str_has_prefix(s, "quickshell ") || strstr(s, "/qs ")) && strstr(s, "-c MshellPaper");
        }
        g_free(s);
        g_free(p);
    }
    g_dir_close(d);
    return found;
}

static gboolean schedule_once(gpointer u) { schedule(u); return G_SOURCE_REMOVE; }

/* ---------------- commands ---------------- */
void wall_command(const char *a, const char *b) {
    if (!a) return;
    if (!strcmp(a, "lock") || !strcmp(a, "unlock")) {
        locked = !strcmp(a, "lock");
        if (locked) cover_check(NULL);
        else cover_soon(400);
    } else if (!strcmp(a, "accent") && b) {
        GdkRGBA c;
        if (!gdk_rgba_parse(&c, b) || !g_strcmp0(cfg_str("accent", ""), b)) return;
        cfg_set_str("accent", b);
        apply_css();
        apply_bar();
        widgets_reload();
        settings_restyle();
    }
}

void wall_init(void) {
    char *p = home_path(".config/macshell/wallpaper-video");
    GFile *f = g_file_new_for_path(p);
    GFileMonitor *mon = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
    paused = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    if (mon) g_signal_connect(mon, "changed", G_CALLBACK(video_changed), NULL);   /* kept for the life of glassd */
    g_object_unref(f);
    g_free(p);
    started = g_get_real_time() / G_USEC_PER_SEC;
    cover_soon(1500);
    g_timeout_add_seconds(5, schedule_once, NULL);
    g_timeout_add_seconds(60, schedule, NULL);
}
