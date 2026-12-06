/* Screen Time: how long each app was in front, by day and by hour, kept on this computer only.
 * The focused window comes from Hyprland's activewindow event (dock.c). Time stops while you are away: Wayland's
 * ext-idle-notify says when there has been no input for two minutes (a playing video keeps the screen awake and
 * so still counts, as on macOS), and those two minutes are taken back off.
 * Each day is one small file, ~/.local/state/glassd/screentime/YYYY-MM-DD.tsv: "class<TAB>seconds" lines and an
 * "@hours" line of 24 totals. Kept for 60 days. Off with screentime.enabled = false. */
#include "common.h"
#include <gdk/gdkwayland.h>
#include <glib/gstdio.h>
#include "ext-idle-notify-v1-client.h"

#define IDLE_MS 120000

static GHashTable *day;          /* class -> seconds (double*), for today */
static double hours[24];
static char *day_name, *cur;
static int away, dirty;
static gint64 mark;
static double run_secs;          /* counted for cur since it came to the front or since the last return */
static struct ext_idle_notifier_v1 *notifier;
static struct ext_idle_notification_v1 *note;

static char *dir(void) { return g_build_filename(g_get_user_state_dir(), "glassd", "screentime", NULL); }
static char *file_for(const char *date) { char *d = dir(), *n = g_strconcat(date, ".tsv", NULL), *p = g_build_filename(d, n, NULL); g_free(d); g_free(n); return p; }
static char *date_ago(int ago) {
    GDateTime *now = g_date_time_new_now_local(), *t = g_date_time_add_days(now, -ago);
    char *s = g_date_time_format(t, "%Y-%m-%d");
    g_date_time_unref(t); g_date_time_unref(now);
    return s;
}

static GHashTable *read_day(const char *date, double *hrs) {
    GHashTable *t = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    char *p = file_for(date), *s = NULL, **l;
    int i;
    if (hrs) memset(hrs, 0, 24 * sizeof *hrs);
    if (g_file_get_contents(p, &s, NULL, NULL)) {
        l = g_strsplit(s, "\n", -1);
        for (i = 0; l[i]; i++) {
            char *tab = strrchr(l[i], '\t');
            if (!tab) continue;
            *tab = 0;
            if (!strcmp(l[i], "@hours")) {
                char **h = g_strsplit(tab + 1, ",", 24);
                int k;
                for (k = 0; h[k] && k < 24 && hrs; k++) hrs[k] = g_ascii_strtod(h[k], NULL);
                g_strfreev(h);
            } else if (*l[i]) {
                double *v = g_new(double, 1);
                *v = g_ascii_strtod(tab + 1, NULL);
                g_hash_table_replace(t, g_strdup(l[i]), v);
            }
        }
        g_strfreev(l);
    }
    g_free(s); g_free(p);
    return t;
}

static void save(void) {
    GString *s;
    GHashTableIter it;
    gpointer k, v;
    char *p, *d;
    int i;
    if (!dirty || !day_name) return;
    s = g_string_new(NULL);
    g_hash_table_iter_init(&it, day);
    while (g_hash_table_iter_next(&it, &k, &v)) g_string_append_printf(s, "%s\t%.0f\n", (char *)k, *(double *)v);
    g_string_append(s, "@hours\t");
    for (i = 0; i < 24; i++) g_string_append_printf(s, "%s%.0f", i ? "," : "", hours[i]);
    g_string_append_c(s, '\n');
    d = dir(); g_mkdir_with_parents(d, 0700); g_free(d);
    p = file_for(day_name);
    g_file_set_contents(p, s->str, -1, NULL);
    g_free(p);
    g_string_free(s, TRUE);
    dirty = 0;
}

static void add(const char *cls, double secs) {
    double *v = g_hash_table_lookup(day, cls);
    GDateTime *now = g_date_time_new_now_local();
    int h = g_date_time_get_hour(now);
    g_date_time_unref(now);
    if (!v) { v = g_new0(double, 1); g_hash_table_replace(day, g_strdup(cls), v); }
    *v = MAX(0, *v + secs);
    hours[h] = MAX(0, hours[h] + secs);
    dirty = 1;
}

/* the time since the last mark goes to the app in front, unless away; a new day starts a new table */
static void account(void) {
    gint64 now = g_get_monotonic_time();
    double secs = (now - mark) / 1e6;
    char *today = date_ago(0);
    mark = now;
    if (g_strcmp0(today, day_name)) {
        save();
        g_free(day_name);
        day_name = today;
        if (day) g_hash_table_destroy(day);
        day = read_day(day_name, hours);
    } else g_free(today);
    if (away || !cur || !*cur || secs <= 0 || secs > 3600) return;    /* > 1 h: the machine slept */
    add(cur, secs);
    run_secs += secs;
}

void screentime_focus(const char *cls) {
    if (!day) return;
    account();
    if (g_strcmp0(cls, cur)) { g_free(cur); cur = g_strdup(cls); run_secs = 0; }
}

static void idled(void *d, struct ext_idle_notification_v1 *n) {
    (void)d; (void)n;
    account();
    if (cur && *cur) add(cur, -MIN(run_secs, IDLE_MS / 1000.0));    /* those two minutes were already away */
    away = 1;
}
static void resumed(void *d, struct ext_idle_notification_v1 *n) {
    (void)d; (void)n;
    account();
    away = 0;
    run_secs = 0;
}
static const struct ext_idle_notification_v1_listener note_l = { idled, resumed };

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d; (void)ver;
    if (!strcmp(iface, ext_idle_notifier_v1_interface.name)) notifier = wl_registry_bind(r, name, &ext_idle_notifier_v1_interface, 1);
}
static void global_gone(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener reg_l = { global, global_gone };

static gboolean tick(gpointer u) { (void)u; account(); save(); return G_SOURCE_CONTINUE; }

static void prune(void) {
    char *d = dir(), *oldest = date_ago(60);
    GDir *g = g_dir_open(d, 0, NULL);
    const char *e;
    while (g && (e = g_dir_read_name(g)))
        if (g_str_has_suffix(e, ".tsv") && strcmp(e, oldest) < 0) { char *p = g_build_filename(d, e, NULL); g_unlink(p); g_free(p); }
    if (g) g_dir_close(g);
    g_free(d); g_free(oldest);
}

void screentime_init(void) {
    GdkDisplay *gd = gdk_display_get_default();
    JsonNode *n;
    if (!cfg_bool("screentime.enabled", 1)) return;
    day_name = date_ago(0);
    day = read_day(day_name, hours);
    mark = g_get_monotonic_time();
    n = hypr_json("j/activewindow");
    if (n && JSON_NODE_HOLDS_OBJECT(n)) cur = g_strdup(json_object_get_string_member_with_default(json_node_get_object(n), "class", ""));
    if (n) json_node_unref(n);
    if (GDK_IS_WAYLAND_DISPLAY(gd)) {
        struct wl_display *wd = gdk_wayland_display_get_wl_display(gd);
        struct wl_registry *r = wl_display_get_registry(wd);
        struct wl_seat *seat = gdk_wayland_seat_get_wl_seat(gdk_display_get_default_seat(gd));
        wl_registry_add_listener(r, &reg_l, NULL);
        wl_display_roundtrip(wd);
        if (notifier && seat) {
            note = ext_idle_notifier_v1_get_idle_notification(notifier, IDLE_MS, seat);
            ext_idle_notification_v1_add_listener(note, &note_l, NULL);
        }
    }
    prune();
    g_timeout_add_seconds(60, tick, NULL);
}

/* ───────────── for Settings ───────────── */

static gint by_secs(gconstpointer a, gconstpointer b) {
    double x = (*(StUse *const *)a)->secs, y = (*(StUse *const *)b)->secs;
    return x < y ? 1 : x > y ? -1 : 0;
}
static void use_free(gpointer p) { StUse *u = p; g_free(u->cls); g_free(u); }

/* the apps used that day, most first; hrs (24) gets the hourly totals; returns the day's total */
double screentime_day(int ago, GPtrArray **apps, double *hrs) {
    GHashTable *t;
    GHashTableIter it;
    gpointer k, v;
    double total = 0, local[24];
    if (day) { account(); save(); }
    {
        char *d = date_ago(ago);
        t = read_day(d, hrs ? hrs : local);
        g_free(d);
    }
    if (apps) *apps = g_ptr_array_new_with_free_func(use_free);
    g_hash_table_iter_init(&it, t);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        total += *(double *)v;
        if (apps && *(double *)v >= 30) {
            StUse *u = g_new(StUse, 1);
            u->cls = g_strdup(k); u->secs = *(double *)v;
            g_ptr_array_add(*apps, u);
        }
    }
    if (apps) g_ptr_array_sort(*apps, by_secs);
    g_hash_table_destroy(t);
    return total;
}

void screentime_clear(void) {
    char *d = dir();
    GDir *g = g_dir_open(d, 0, NULL);
    const char *e;
    while (g && (e = g_dir_read_name(g))) if (g_str_has_suffix(e, ".tsv")) { char *p = g_build_filename(d, e, NULL); g_unlink(p); g_free(p); }
    if (g) g_dir_close(g);
    g_free(d);
    if (day) { g_hash_table_remove_all(day); memset(hours, 0, sizeof hours); run_secs = 0; mark = g_get_monotonic_time(); }
}

char *screentime_format(double secs) {
    int m = (int)(secs / 60 + 0.5), h = m / 60;
    if (h) return m % 60 ? g_strdup_printf("%dh %dm", h, m % 60) : g_strdup_printf("%dh", h);
    return g_strdup_printf("%dm", m ? m : (secs > 0 ? 1 : 0));
}

/* a window class's app: its desktop file by name or by StartupWMClass */
GDesktopAppInfo *screentime_app(const char *cls) {
    static GHashTable *cache;
    GDesktopAppInfo *a;
    char *f, *low;
    if (!cache) cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    if (g_hash_table_contains(cache, cls)) { a = g_hash_table_lookup(cache, cls); return a ? g_object_ref(a) : NULL; }
    f = g_strdup_printf("%s.desktop", cls); a = g_desktop_app_info_new(f); g_free(f);
    if (!a) { low = g_ascii_strdown(cls, -1); f = g_strdup_printf("%s.desktop", low); a = g_desktop_app_info_new(f); g_free(f); g_free(low); }
    if (!a) {
        GList *all = g_app_info_get_all(), *l;
        for (l = all; l && !a; l = l->next) {
            const char *wm = g_desktop_app_info_get_startup_wm_class(l->data);
            if (wm && !g_ascii_strcasecmp(wm, cls)) a = g_object_ref(l->data);
        }
        g_list_free_full(all, g_object_unref);
    }
    g_hash_table_insert(cache, g_strdup(cls), a);          /* the cache keeps one reference */
    return a ? g_object_ref(a) : NULL;
}
