/* Spotlight, laid out and behaving like MacShell's: a search pill with five round buttons (Apps, Files,
 * Actions, Clipboard, Emoji), results in a card under it, and a panel each for Apps, Clipboard and Emoji.
 * `glassd spotlight [apps|actions|clip|emoji]`. The window exists only while it is open. */
#include "common.h"
#include <glib/gstdio.h>
#include <sys/prctl.h>
#include <signal.h>

#define W        640.0
#define PILL_H   48.0
#define ROW_H    46.0
#define HEAD_H   64.0
#define CLIP_H   56.0
#define EM_CELL  50.0
#define EM_COLS  12
#define EM_ROWS  6
#define APP_COLS 6
#define APP_W    104.0
#define APP_H    94.0
#define SEC_H    28.0
#define OPEN_MS  200.0
#define SHUT_MS  120.0
#define SYM      "Symbols Nerd Font"
#define EMOJI    "Noto Color Emoji"

enum { M_HOME, M_ACTIONS, M_APPS, M_CLIP, M_EMOJI };
enum { R_APP, R_CALC, R_WINDOW, R_ACTION, R_WEB, R_FILE, R_NOTE, R_TIMER };
enum { H_NAV, H_ROW, H_APP, H_CLIP, H_EMOJI, H_TAB, H_CLEAR, H_DOTS, H_MENU, H_PANEL };
enum { A_LOCK, A_SLEEP, A_SETTINGS, A_LOGOUT, A_RESTART, A_SHUTDOWN, A_MISSION, A_DESKTOP, A_NC, A_SHOT, A_SHOTAREA, A_RECORD,
       A_PICKER, A_LOWPOWER, A_DND, A_TRASH, A_TEXT, A_SCREENTIME, A_SHAREWIFI, A_COLORS, A_WIDGETS, A_N };

typedef struct { int kind, id, confirm; char *title, *sub, *arg; const char *glyph; GAppInfo *app; } Row;
typedef struct { char *id, *text, *title, *sub, *pin; int kind; } Clip;   /* kind: 0 text, 1 link, 2 image, 3 colour; pin: its file */
typedef struct { const char *ch, *name, *words; int cat; } Emo;
typedef struct { GAppInfo *app; double x, y; } Cell;                      /* y is relative to the scrolled body */
typedef struct { char *name; double y; } Section;
typedef struct { int type, index; double x, y, w, h; } Hit;

static GtkWidget *win, *canvas, *entry;
static int mode, sel, em_cat, menu_open, armed = -1, clear_armed, closing, hover_nav = -1, using_pointer;
static double scroll, content_h, view_h, card_h, vis, nav_t, W_screen, H_screen;
static guint tick_id, paste_id, find_id, focus_id;
static gint64 tick_last;
static GPtrArray *rows;                 /* home / actions results */
static GPtrArray *apps;                 /* GAppInfo*, sorted by name */
static GArray *cells, *sections, *hits;
static GPtrArray *clips, *shown_clips;
static GArray *shown_emo;
static Emo *emo;
static int n_emo;
static GHashTable *icons, *thumbs;
static char *prev_class, *prev_addr, *file_query;
static GPtrArray *file_hits;
static int file_pending;
static GCancellable *find_cancel;
static double panel_x, panel_y, panel_w, panel_h, ptr_x = -1, ptr_y = -1;

static void refresh(void);
static void spot_close(void);

/* ───────────── small helpers ───────────── */
static void repaint(void) { if (canvas) gtk_widget_queue_draw(canvas); }
static const char *query(void) { return entry ? gtk_entry_get_text(GTK_ENTRY(entry)) : ""; }
static char *home_path(const char *rel) { return g_build_filename(g_get_home_dir(), rel, NULL); }

static char *folded(const char *s) { return g_utf8_casefold(s ? s : "", -1); }

static int has(const char *tool) { char *p = g_find_program_in_path(tool); int r = p != NULL; g_free(p); return r; }

static void spawn(char **argv) { g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL); }

static void row_free(gpointer p) {
    Row *r = p;
    g_free(r->title); g_free(r->sub); g_free(r->arg);
    g_clear_object(&r->app);
    g_free(r);
}

static Row *row_add(int kind, const char *title, const char *sub, const char *glyph) {
    Row *r = g_new0(Row, 1);
    r->kind = kind;
    r->title = g_strdup(title);
    r->sub = g_strdup(sub);
    r->glyph = glyph;
    g_ptr_array_add(rows, r);
    return r;
}

/* ───────────── applications ───────────── */
static GKeyFile *usage(void) {
    static GKeyFile *k;
    if (!k) {
        char *p = home_path(".cache/glassd/app-usage");
        k = g_key_file_new();
        g_key_file_load_from_file(k, p, G_KEY_FILE_NONE, NULL);
        g_free(p);
    }
    return k;
}

static int used(GAppInfo *a) {
    const char *id = g_app_info_get_id(a);
    return id ? g_key_file_get_integer(usage(), "apps", id, NULL) : 0;
}

static void count_use(GAppInfo *a) {
    const char *id = g_app_info_get_id(a);
    char *dir, *p;
    if (!id) return;
    g_key_file_set_integer(usage(), "apps", id, used(a) + 1);
    dir = home_path(".cache/glassd");
    p = g_build_filename(dir, "app-usage", NULL);
    g_mkdir_with_parents(dir, 0700);
    g_key_file_save_to_file(usage(), p, NULL);
    g_free(dir);
    g_free(p);
}

static void launch_app(GAppInfo *a) {
    GdkAppLaunchContext *ctx;
    count_use(a);
    /* GLib only knows a few terminals, so terminal programs are put into one here */
    if (G_IS_DESKTOP_APP_INFO(a) && g_desktop_app_info_get_boolean(G_DESKTOP_APP_INFO(a), "Terminal") && has("kitty")) {
        char **argv = NULL;
        if (g_app_info_get_commandline(a) && g_shell_parse_argv(g_app_info_get_commandline(a), NULL, &argv, NULL)) {
            GPtrArray *c = g_ptr_array_new();
            int i;
            g_ptr_array_add(c, "kitty");
            g_ptr_array_add(c, "-e");
            for (i = 0; argv[i]; i++) if (argv[i][0] != '%') g_ptr_array_add(c, argv[i]);
            g_ptr_array_add(c, NULL);
            spawn((char **)c->pdata);
            g_ptr_array_free(c, TRUE);
            g_strfreev(argv);
            return;
        }
    }
    ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
    g_app_info_launch(a, NULL, G_APP_LAUNCH_CONTEXT(ctx), NULL);
    g_object_unref(ctx);
}

static int by_name(gconstpointer a, gconstpointer b) {
    return g_utf8_collate(g_app_info_get_display_name(*(GAppInfo *const *)a), g_app_info_get_display_name(*(GAppInfo *const *)b));
}

static void apps_load(void) {
    GList *all = g_app_info_get_all(), *l;
    if (apps) g_ptr_array_unref(apps);
    apps = g_ptr_array_new_with_free_func(g_object_unref);
    for (l = all; l; l = l->next)
        if (g_app_info_should_show(l->data)) g_ptr_array_add(apps, g_object_ref(l->data));
    g_list_free_full(all, g_object_unref);
    g_ptr_array_sort(apps, by_name);
}

typedef struct { GAppInfo *app; int score; } Scored;
static int by_score(gconstpointer a, gconstpointer b) { return ((const Scored *)b)->score - ((const Scored *)a)->score; }

/* best matches first, ranked the way MacShell ranks them */
static GArray *app_search(const char *q) {
    GArray *out = g_array_new(FALSE, FALSE, sizeof(Scored));
    char *k = folded(q), *space = g_strconcat(" ", k, NULL);
    guint i;
    for (i = 0; i < apps->len; i++) {
        GAppInfo *a = apps->pdata[i];
        char *n = folded(g_app_info_get_display_name(a));
        char *d = folded(g_app_info_get_description(a));
        char *g = folded(G_IS_DESKTOP_APP_INFO(a) ? g_desktop_app_info_get_generic_name(G_DESKTOP_APP_INFO(a)) : "");
        int score = 0;
        if (!strcmp(n, k)) score = 100;
        else if (g_str_has_prefix(n, k)) score = 80;
        else if (strstr(n, space)) score = 60;
        else if (strstr(n, k)) score = 40;
        else if (strstr(g, k)) score = 25;
        else if (G_IS_DESKTOP_APP_INFO(a)) {
            const char *const *kw = g_desktop_app_info_get_keywords(G_DESKTOP_APP_INFO(a));
            for (; kw && *kw && !score; kw++) { char *f = folded(*kw); if (strstr(f, k)) score = 15; g_free(f); }
        }
        if (!score && strstr(d, k)) score = 10;
        if (score) { Scored s = { a, score + MIN(used(a), 20) }; g_array_append_val(out, s); }
        g_free(n); g_free(d); g_free(g);
    }
    g_array_sort(out, by_score);
    g_free(k);
    g_free(space);
    return out;
}

static const char *category(GAppInfo *a) {
    static const char *map[][2] = {
        { "Game", "Games" }, { "Office", "Productivity & Finance" }, { "Finance", "Productivity & Finance" },
        { "Network", "Internet & Social" }, { "WebBrowser", "Internet & Social" }, { "Development", "Developer Tools" },
        { "Graphics", "Graphics & Design" }, { "AudioVideo", "Music & Video" }, { "Audio", "Music & Video" },
        { "Video", "Music & Video" }, { "Education", "Education & Science" }, { "Science", "Education & Science" },
        { "Settings", "System" }, { "System", "System" }, { "Utility", "Utilities" } };
    const char *c = G_IS_DESKTOP_APP_INFO(a) ? g_desktop_app_info_get_categories(G_DESKTOP_APP_INFO(a)) : NULL;
    char **list = g_strsplit(c ? c : "", ";", -1);
    const char *r = "Utilities";
    guint i;
    int j;
    for (i = 0; i < G_N_ELEMENTS(map); i++) {
        for (j = 0; list[j]; j++) if (!strcmp(list[j], map[i][0])) break;
        if (list[j]) { r = map[i][1]; break; }
    }
    g_strfreev(list);
    return r;
}

static int by_use(gconstpointer a, gconstpointer b) { return used(*(GAppInfo *const *)b) - used(*(GAppInfo *const *)a); }

static void section_add(const char *name, GPtrArray *list, double *y) {
    Section s = { g_strdup(name), *y };
    guint i;
    if (!list->len) { g_free(s.name); return; }
    g_array_append_val(sections, s);
    *y += SEC_H;
    for (i = 0; i < list->len; i++) {
        Cell c = { list->pdata[i], 8 + (i % APP_COLS) * APP_W, *y + (i / APP_COLS) * APP_H };
        g_array_append_val(cells, c);
    }
    *y += ((list->len + APP_COLS - 1) / APP_COLS) * APP_H + 4;
}

static void apps_layout(void) {
    static const char *order[] = { "Games", "Productivity & Finance", "Internet & Social", "Developer Tools",
                                   "Graphics & Design", "Music & Video", "Education & Science", "Utilities", "System" };
    const char *q = query();
    GPtrArray *list = g_ptr_array_new();
    double y = 0;
    guint i, j;
    for (i = 0; i < sections->len; i++) g_free(g_array_index(sections, Section, i).name);
    g_array_set_size(sections, 0);
    g_array_set_size(cells, 0);
    if (*q) {
        GArray *r = app_search(q);
        for (i = 0; i < r->len; i++) g_ptr_array_add(list, g_array_index(r, Scored, i).app);
        section_add("Top Hits", list, &y);
        g_array_free(r, TRUE);
    } else {
        for (i = 0; i < apps->len; i++) if (used(apps->pdata[i])) g_ptr_array_add(list, apps->pdata[i]);
        g_ptr_array_sort(list, by_use);
        if (list->len > APP_COLS) g_ptr_array_set_size(list, APP_COLS);
        section_add("Suggestions", list, &y);
        for (j = 0; j < G_N_ELEMENTS(order); j++) {
            g_ptr_array_set_size(list, 0);
            for (i = 0; i < apps->len; i++) if (!strcmp(category(apps->pdata[i]), order[j])) g_ptr_array_add(list, apps->pdata[i]);
            section_add(order[j], list, &y);
        }
    }
    content_h = y;
    g_ptr_array_free(list, TRUE);
}

/* ───────────── calculator and unit conversion ───────────── */
typedef struct { const char *p; int bad; } Calc;
static double sum(Calc *c);
static void skip(Calc *c) { while (g_ascii_isspace(*c->p)) c->p++; }
static double atom(Calc *c, int depth) {
    double v;
    char *end;
    skip(c);
    if (depth > 64) { c->bad = 1; return 0; }
    if (*c->p == '+') { c->p++; return atom(c, depth + 1); }
    if (*c->p == '-') { c->p++; return -atom(c, depth + 1); }
    if (*c->p == '(') {
        static int nest;
        if (nest > 32) { c->bad = 1; return 0; }
        c->p++; nest++; v = sum(c); nest--; skip(c);
        if (*c->p != ')') c->bad = 1; else c->p++;
        return v;
    }
    if (!g_ascii_isdigit(*c->p) && *c->p != '.') { c->bad = 1; return 0; }
    v = g_ascii_strtod(c->p, &end);
    if (end == c->p) c->bad = 1;
    c->p = end;
    return v;
}
static double term(Calc *c) {
    double v = atom(c, 0), r;
    for (;;) {
        char op;
        skip(c);
        op = *c->p;
        if (c->bad || (op != '*' && op != '/' && op != '%')) return v;
        c->p++;
        r = atom(c, 0);
        if (op != '*' && r == 0) { c->bad = 1; return 0; }
        v = op == '*' ? v * r : op == '/' ? v / r : fmod(v, r);
    }
}
static double sum(Calc *c) {
    double v = term(c);
    for (;;) {
        char op;
        skip(c);
        op = *c->p;
        if (c->bad || (op != '+' && op != '-')) return v;
        c->p++;
        if (op == '+') v += term(c); else v -= term(c);
    }
}

static int calculate(const char *q, double *out) {
    char *t, *x;
    Calc c;
    int ok;
    const char *s = q;
    while (*s == ' ') s++;
    if (*s != '=' && !strpbrk(s, "+*/%xX(") && !strstr(s, "×") && !strstr(s, "÷")) return 0;
    if (*s == '=') s++;
    t = g_strdup(s);
    { char **p = g_strsplit(t, "×", -1); x = g_strjoinv("*", p); g_strfreev(p); g_free(t); t = x; }
    { char **p = g_strsplit(t, "÷", -1); x = g_strjoinv("/", p); g_strfreev(p); g_free(t); t = x; }
    g_strdelimit(t, "xX", '*');
    c.p = t; c.bad = 0;
    ok = strpbrk(t, "0123456789") != NULL;
    if (ok) { *out = sum(&c); skip(&c); ok = !c.bad && !*c.p && isfinite(*out); }
    g_free(t);
    return ok;
}

static int convert(const char *q, char *title, int size, char *value, int vsize) {
    static const struct { const char *name; int kind; double k; } u[] = {
        { "mm", 0, .001 }, { "cm", 0, .01 }, { "m", 0, 1 }, { "km", 0, 1000 }, { "in", 0, .0254 }, { "ft", 0, .3048 }, { "mi", 0, 1609.344 },
        { "g", 1, .001 }, { "kg", 1, 1 }, { "lb", 1, .45359237 }, { "oz", 1, .0283495 }, { "ml", 2, .001 }, { "l", 2, 1 }, { "gal", 2, 3.78541 },
        { "ms", 3, .001 }, { "s", 3, 1 }, { "min", 3, 60 }, { "h", 3, 3600 }, { "c", 4, 1 }, { "f", 4, 1 } };
    GRegex *re = g_regex_new("^\\s*(-?\\d+(?:\\.\\d+)?)\\s*°?([a-z]+)\\s+(?:to|in)\\s+°?([a-z]+)\\s*$", G_REGEX_CASELESS, 0, NULL);
    GMatchInfo *m = NULL;
    int ok = 0, a = -1, b = -1;
    guint i;
    if (g_regex_match(re, q, 0, &m)) {
        char *v = g_match_info_fetch(m, 1), *x = g_match_info_fetch(m, 2), *y = g_match_info_fetch(m, 3);
        for (i = 0; i < G_N_ELEMENTS(u); i++) {
            if (!g_ascii_strcasecmp(u[i].name, x)) a = i;
            if (!g_ascii_strcasecmp(u[i].name, y)) b = i;
        }
        if (a >= 0 && b >= 0 && u[a].kind == u[b].kind) {
            double val = g_ascii_strtod(v, NULL), r;
            if (u[a].kind == 4) { r = u[a].name[0] == 'f' ? (val - 32) * 5 / 9 : val; if (u[b].name[0] == 'f') r = r * 9 / 5 + 32; }
            else r = val * u[a].k / u[b].k;
            g_snprintf(value, vsize, "%.7g", r);
            g_snprintf(title, size, "%.7g %s", r, u[b].name);
            ok = 1;
        }
        g_free(v); g_free(x); g_free(y);
    }
    g_match_info_free(m);
    g_regex_unref(re);
    return ok;
}

/* ───────────── files ───────────── */
static void file_row(const char *path, const char *when) {
    char *name = g_path_get_basename(path), *dir = g_path_get_dirname(path), *sub;
    const char *h = g_get_home_dir();
    Row *r;
    sub = g_str_has_prefix(dir, h) ? g_strconcat("~", dir + strlen(h), NULL) : g_strdup(dir);
    if (when) { char *t = g_strconcat(sub, "  ·  ", when, NULL); g_free(sub); sub = t; }
    r = row_add(R_FILE, name, sub, g_file_test(path, G_FILE_TEST_IS_DIR) ? "\xef\x81\xbb" : "\xef\x85\x9b");
    r->arg = g_strdup(path);
    g_free(name); g_free(dir); g_free(sub);
}

typedef struct { char *path; gint64 t; } Recent;
static int by_time(gconstpointer a, gconstpointer b) { gint64 x = ((const Recent *)a)->t, y = ((const Recent *)b)->t; return x < y ? 1 : x > y ? -1 : 0; }

static void recent_rows(void) {
    GBookmarkFile *b = g_bookmark_file_new();
    char *p = home_path(".local/share/recently-used.xbel"), **uris;
    GArray *list = g_array_new(FALSE, FALSE, sizeof(Recent));
    gsize n = 0, i;
    if (g_bookmark_file_load_from_file(b, p, NULL)) {
        uris = g_bookmark_file_get_uris(b, &n);
        for (i = 0; i < n; i++) {
            Recent r = { g_filename_from_uri(uris[i], NULL, NULL), 0 };
            GDateTime *d = g_bookmark_file_get_modified_date_time(b, uris[i], NULL);
            if (d) r.t = g_date_time_to_unix(d);
            if (r.path && g_file_test(r.path, G_FILE_TEST_EXISTS)) g_array_append_val(list, r);
            else g_free(r.path);
        }
        g_strfreev(uris);
    }
    g_array_sort(list, by_time);
    for (i = 0; i < list->len; i++) {
        if (i < 30) file_row(g_array_index(list, Recent, i).path, NULL);
        g_free(g_array_index(list, Recent, i).path);
    }
    if (!list->len) row_add(R_NOTE, "No recent files", "Type a name to search", "\xef\x81\xbb");
    g_array_free(list, TRUE);
    g_bookmark_file_free(b);
    g_free(p);
}

static void found(GObject *src, GAsyncResult *res, gpointer u) {
    char *out = NULL;
    char **lines;
    int i;
    (void)u;
    if (!g_subprocess_communicate_utf8_finish(G_SUBPROCESS(src), res, &out, NULL, NULL)) return;    /* cancelled */
    file_pending = 0;
    if (file_hits) g_ptr_array_unref(file_hits);
    file_hits = g_ptr_array_new_with_free_func(g_free);
    lines = g_strsplit(out ? out : "", "\n", -1);
    for (i = 0; lines[i]; i++) if (*lines[i] && g_utf8_validate(lines[i], -1, NULL)) g_ptr_array_add(file_hits, g_strdup(lines[i]));
    g_strfreev(lines);
    g_free(out);
    if (win) refresh();
}

static gboolean find_now(gpointer u) {
    GString *pat = g_string_new("*");
    const char *p;
    GSubprocess *s;
    (void)u;
    find_id = 0;
    for (p = file_query; p && *p; p++) { if (strchr("*?[]\\", *p)) g_string_append_c(pat, '\\'); g_string_append_c(pat, *p); }
    g_string_append_c(pat, '*');
    if (find_cancel) { g_cancellable_cancel(find_cancel); g_object_unref(find_cancel); }
    find_cancel = g_cancellable_new();
    /* the pattern and the folder are arguments, never part of the script */
    s = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, "sh", "-c",
        "timeout 5 find \"$1\" -mindepth 1 -maxdepth 6 \\( -name '.*' -o -name node_modules \\) -prune -o -iname \"$2\" -print | head -n 40",
        "sh", g_get_home_dir(), pat->str, NULL);
    if (s) { g_subprocess_communicate_utf8_async(s, NULL, find_cancel, found, NULL); g_object_unref(s); }
    g_string_free(pat, TRUE);
    return G_SOURCE_REMOVE;
}

static void file_search(const char *q) {
    if (file_query && !strcmp(file_query, q)) return;
    g_free(file_query);
    file_query = g_strdup(q);
    file_pending = 1;
    if (file_hits) g_ptr_array_set_size(file_hits, 0);
    if (find_id) g_source_remove(find_id);
    find_id = g_timeout_add(220, find_now, NULL);
}

/* what follows "file " or "find ", or NULL when the query is not a file search */
static const char *file_term(const char *q) {
    if (g_ascii_strncasecmp(q, "file ", 5) && g_ascii_strncasecmp(q, "find ", 5)) return NULL;
    for (q += 5; *q == ' '; q++) {}
    return q;
}

/* ───────────── results ───────────── */
static const struct { const char *title, *glyph; int confirm; const char *keys; } actions[A_N] = {
    { "Lock Screen",     "\xef\x80\xa3", 0, "" }, { "Sleep",   "\xef\x86\x86", 0, "suspend" }, { "System Settings…", "\xef\x80\x93", 0, "preferences" },
    { "Log Out",         "\xef\x82\x8b", 1, "sign exit" }, { "Restart", "\xef\x80\xa1", 1, "reboot" }, { "Shut Down", "\xef\x80\x91", 1, "power off poweroff" },
    { "Mission Control", "\xef\x80\x8a", 0, "overview expose windows spaces desktops" },
    { "Show Desktop",    "\xef\x84\x88", 0, "hide windows" },
    { "Notification Center", "\xef\x83\xb3", 0, "notifications calendar" },
    { "Take Screenshot", "\xef\x80\xb0", 0, "capture screen print" },
    { "Screenshot Selection", "\xf3\xb0\x86\x9f", 0, "capture area region crop" },
    { "Record Screen",   "\xef\x80\xbd", 0, "video capture recording" },
    { "Color Picker",    "\xef\x87\xbb", 0, "eyedropper colour hex pick" },
    { "Toggle Low Power Mode", "\xef\x89\x83", 0, "battery saver energy" },
    { "Toggle Do Not Disturb", "\xef\x86\x86", 0, "focus dnd silence" },
    { "Empty Trash",     "\xef\x87\xb8", 1, "bin delete" },
    { "Copy Text from Screen", "\xef\x80\xb1", 0, "live text ocr read recognise recognize" },
    { "Screen Time",     "\xef\x89\x94", 0, "usage apps hours today week" },
    { "Share Wi-Fi",     "\xef\x87\xab", 0, "qr code password network wifi" },
    { "Recent Colors",   "\xef\x87\xbb", 0, "color colour picker history hex" },
    { "Edit Widgets",    "\xef\x80\x89", 0, "widget desktop add move resize gallery" } };

/* does any word of the action's title or keywords start with what was typed? */
static int action_matches(int i, const char *k) {
    char *hay = g_strconcat(actions[i].title, " ", actions[i].keys, NULL), *f = folded(hay), **w = g_strsplit(f, " ", -1);
    int j, hit = g_str_has_prefix(f, k);
    for (j = 0; w[j] && !hit; j++) hit = *w[j] && g_str_has_prefix(w[j], k);
    g_strfreev(w); g_free(f); g_free(hay);
    return hit;
}

static void action_row(int i) {
    Row *r = row_add(R_ACTION, actions[i].title, "Action", actions[i].glyph);
    r->id = i;
    r->confirm = actions[i].confirm;
}

static void window_rows(const char *k) {
    JsonNode *n = hypr_json("j/clients");
    guint i;
    int added = 0;
    if (n && JSON_NODE_HOLDS_ARRAY(n)) {
        JsonArray *a = json_node_get_array(n);
        for (i = 0; i < json_array_get_length(a) && added < 4 && rows->len < 6; i++) {
            JsonObject *o = json_array_get_object_element(a, i);
            const char *title = json_object_get_string_member_with_default(o, "title", "");
            const char *cls = json_object_get_string_member_with_default(o, "class", "");
            char *t = folded(title), *c = folded(cls);
            if (*cls && strcmp(cls, "glassd") && (strstr(t, k) || strstr(c, k))) {
                char *sub = g_strdup_printf("%s · Switch to window", cls);
                Row *r = row_add(R_WINDOW, *title ? title : cls, sub, "\xef\x8b\x90");
                r->arg = g_strdup(json_object_get_string_member_with_default(o, "address", ""));
                g_free(sub);
                added++;
            }
            g_free(t); g_free(c);
        }
    }
    if (n) json_node_unref(n);
}

static void home_rows(void) {
    const char *q = query(), *fq = file_term(q);
    char title[96], value[64];
    char *trimmed, *k;
    double v;
    guint i;
    if (fq) {
        if (!*fq) { recent_rows(); return; }
        file_search(fq);
        if (file_hits) for (i = 0; i < file_hits->len; i++) file_row(file_hits->pdata[i], NULL);
        if (!rows->len) row_add(R_NOTE, file_pending ? "Searching files…" : "No matching files", "Files", "\xef\x81\xbb");
        return;
    }
    trimmed = g_strstrip(g_strdup(q));
    if (!*trimmed) { g_free(trimmed); return; }
    k = folded(trimmed);
    {
        int secs;
        char *label = NULL;
        if (timer_parse(trimmed, &secs, &label)) {
            char *d = timer_describe(secs), *t = g_strdup_printf("Set a timer for %s%s%s", d, *label ? " \xc2\xb7 " : "", label);
            Row *r = row_add(R_TIMER, t, "Timer \xc2\xb7 Return to start", "\xef\x80\x97");
            r->id = secs;
            r->arg = g_strdup(label);
            g_free(t); g_free(d);
        } else if (g_str_has_prefix(k, "timer") || g_str_has_prefix(k, "remind")) {
            GList *l, *ts = timer_list();
            for (l = ts; l; l = l->next) row_add(R_NOTE, l->data, "Running timer", "\xef\x80\x97");
            if (!ts) row_add(R_NOTE, "Type a time, like “timer 5m tea”", "Timer", "\xef\x80\x97");
            g_list_free_full(ts, g_free);
        }
        g_free(label);
    }
    if (convert(trimmed, title, sizeof title, value, sizeof value)) {
        Row *r = row_add(R_CALC, title, "Unit conversion · Return to copy", "\xef\x83\x81");
        r->arg = g_strdup(value);
    } else if (calculate(trimmed, &v)) {
        Row *r;
        g_snprintf(title, sizeof title, "%.10g", v);
        r = row_add(R_CALC, title, "Calculator · Return to copy", "\xef\x87\xac");
        r->arg = g_strdup(title);
    }
    {
        GArray *s = app_search(trimmed);
        for (i = 0; i < s->len && i < 4; i++) {
            GAppInfo *a = g_array_index(s, Scored, i).app;
            const char *g = G_IS_DESKTOP_APP_INFO(a) ? g_desktop_app_info_get_generic_name(G_DESKTOP_APP_INFO(a)) : NULL;
            Row *r = row_add(R_APP, g_app_info_get_display_name(a), g ? g : "Application", NULL);
            r->app = g_object_ref(a);
        }
        g_array_free(s, TRUE);
    }
    window_rows(k);
    for (i = 0; i < A_N && rows->len < 6; i++) if (strlen(k) >= 2 && action_matches(i, k)) action_row(i);
    if (rows->len < 8) {
        static const struct { const char *pre, *name, *url; } sites[] = {
            { "yt ", "YouTube", "https://www.youtube.com/results?search_query=" }, { "gh ", "GitHub", "https://github.com/search?q=" },
            { "wiki ", "Wikipedia", "https://en.wikipedia.org/w/index.php?search=" }, { "maps ", "Maps", "https://www.openstreetmap.org/search?query=" },
            { "aur ", "the AUR", "https://aur.archlinux.org/packages?K=" }, { "aw ", "the Arch Wiki", "https://wiki.archlinux.org/index.php?search=" },
            { "g ", "Google", "https://www.google.com/search?q=" }, { "tr ", "Translate", "https://translate.google.com/?sl=auto&tl=en&text=" } };
        guint s;
        int done = 0;
        for (s = 0; s < G_N_ELEMENTS(sites) && !done; s++)
            if (g_str_has_prefix(trimmed, sites[s].pre) && trimmed[strlen(sites[s].pre)]) {
                const char *term = trimmed + strlen(sites[s].pre);
                char *t = g_strdup_printf("Search %s for “%s”", sites[s].name, term), *e = g_uri_escape_string(term, NULL, FALSE);
                Row *r = row_add(R_WEB, t, "Web Search", "\xef\x80\x82");
                r->arg = g_strconcat(sites[s].url, e, NULL);
                g_free(t); g_free(e);
                done = 1;
            }
        if (!done) {
            char *t = g_strdup_printf("Search the web for “%s”", trimmed);
            Row *r = row_add(R_WEB, t, "Web Search", "\xef\x80\x82");
            r->arg = g_strdup(trimmed);
            g_free(t);
        }
    }
    g_free(trimmed);
    g_free(k);
}

/* ───────────── clipboard history (cliphist) ───────────── */
static void die_with_parent(gpointer u) { (void)u; prctl(PR_SET_PDEATHSIG, SIGTERM); }

static void reaped(GPid pid, gint status, gpointer u) { (void)status; (void)u; g_spawn_close_pid(pid); }

static int watcher_running(void) {
    GDir *d = g_dir_open("/proc", 0, NULL);
    const char *e;
    int found_one = 0;
    while (d && !found_one && (e = g_dir_read_name(d))) {
        char *p, *data = NULL;
        gsize len = 0, i;
        if (!g_ascii_isdigit(*e)) continue;
        p = g_strdup_printf("/proc/%s/cmdline", e);
        if (g_file_get_contents(p, &data, &len, NULL) && len) {
            for (i = 0; i < len; i++) if (!data[i]) data[i] = ' ';
            found_one = g_str_has_prefix(data, "wl-paste ") && strstr(data, "--watch") && strstr(data, "cliphist");
        }
        g_free(data);
        g_free(p);
    }
    if (d) g_dir_close(d);
    return found_one;
}

/* Records what you copy. Entries a password manager marks as sensitive are skipped by cliphist itself. */
void spot_init(void) {
    static const char *store =
        "cliphist store; d=\"$HOME/.cache/glassd\"; mkdir -p -m 700 \"$d\"; t=\"$d/clip-times\"; "
        "id=$(cliphist list | head -n1 | cut -f1); "
        "[ -n \"$id\" ] && [ \"$id\" != \"$(tail -n1 \"$t\" 2>/dev/null | cut -f1)\" ] && printf '%s\\t%s\\n' \"$id\" \"$(date +%s)\" >> \"$t\"";
    const char *types[] = { "text", "image" };
    int i;
    if (!cfg_bool("clip.history", 1) || !has("wl-paste") || !has("cliphist") || watcher_running()) return;
    for (i = 0; i < 2; i++) {
        const char *argv[] = { "wl-paste", "--type", types[i], "--watch", "sh", "-c", store, "sh", NULL };
        GPid pid;
        /* DO_NOT_REAP_CHILD keeps it a direct child, which the death signal depends on */
        if (g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, die_with_parent, NULL, &pid, NULL))
            g_child_watch_add(pid, reaped, NULL);
    }
}

static void clip_free(gpointer p) {
    Clip *c = p;
    g_free(c->id); g_free(c->text); g_free(c->title); g_free(c->sub); g_free(c->pin);
    g_free(c);
}

static char *clip_when(gint64 t) {
    GDateTime *d, *now;
    char *clock, *r;
    int days;
    if (!t) return NULL;
    d = g_date_time_new_from_unix_local(t);
    now = g_date_time_new_now_local();
    if (!d || !now) { if (d) g_date_time_unref(d); if (now) g_date_time_unref(now); return NULL; }
    clock = g_date_time_format(d, cfg_bool("bar.clock24", 1) ? "%H:%M" : "%l:%M %P");
    days = g_date_time_get_day_of_year(now) - g_date_time_get_day_of_year(d) + 365 * (g_date_time_get_year(now) - g_date_time_get_year(d));
    if (days == 0) r = g_strdup_printf("Copied %s", clock);
    else if (days == 1) r = g_strdup_printf("Copied Yesterday, %s", clock);
    else { char *day = g_date_time_format(d, "%e %b"); r = g_strdup_printf("Copied %s, %s", day, clock); g_free(day); }
    g_free(clock);
    g_date_time_unref(d);
    g_date_time_unref(now);
    return r;
}

static void times_read(GHashTable *t, const char *rel) {
    char *p = home_path(rel), *data = NULL, **lines;
    int i;
    if (g_file_get_contents(p, &data, NULL, NULL)) {
        lines = g_strsplit(data, "\n", -1);
        for (i = 0; lines[i]; i++) {
            char *tab = strchr(lines[i], '\t');
            if (!tab) continue;
            g_hash_table_insert(t, g_strndup(lines[i], tab - lines[i]), g_strdup(tab + 1));
        }
        g_strfreev(lines);
    }
    g_free(data);
    g_free(p);
}

static int all_digits(const char *s) { if (!*s) return 0; for (; *s; s++) if (!g_ascii_isdigit(*s)) return 0; return 1; }

static gint pin_newest_first(gconstpointer a, gconstpointer b) { return -g_strcmp0(*(char *const *)a, *(char *const *)b); }

static int pinned_text(const char *t) {
    guint i;
    for (i = 0; clips && i < clips->len; i++) {
        Clip *c = clips->pdata[i];
        if (!c->pin) break;
        if (c->kind != 2 && !strcmp(c->title, t)) return 1;
    }
    return 0;
}

static void clip_load(void) {
    char *out, *valid, **lines;
    GHashTable *times;
    GRegex *image, *url, *colour;
    int i;
    if (clips) g_ptr_array_unref(clips);
    clips = g_ptr_array_new_with_free_func(clip_free);
    if (!has("cliphist")) return;
    out = run_out("cliphist list | head -n 300");
    valid = g_utf8_make_valid(out, -1);
    times = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    times_read(times, ".cache/macbar/clip-times");            /* MacShell's, for older entries */
    times_read(times, ".cache/glassd/clip-times");
    image = g_regex_new("^\\[\\[ binary data ([\\d.]+ \\w+) (\\w+) (\\d+)x(\\d+) \\]\\]$", 0, 0, NULL);
    url = g_regex_new("^((https?|ftp)://\\S+|www\\.\\S+\\.\\S+)$", G_REGEX_CASELESS, 0, NULL);
    colour = g_regex_new("^#([0-9a-f]{3}|[0-9a-f]{6}|[0-9a-f]{8})$", G_REGEX_CASELESS, 0, NULL);
    {   /* pinned clips first, newest pin on top; they are files, so cliphist trimming or Clear History leaves them */
        char *dir = home_path(".local/share/glassd/pins");
        GDir *d = g_dir_open(dir, 0, NULL);
        GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
        const char *e;
        guint k;
        while (d && (e = g_dir_read_name(d))) if (g_str_has_suffix(e, ".txt") || g_str_has_suffix(e, ".img")) g_ptr_array_add(names, g_strdup(e));
        if (d) g_dir_close(d);
        g_ptr_array_sort(names, pin_newest_first);
        for (k = 0; k < names->len; k++) {
            const char *nm = names->pdata[k];
            Clip *c = g_new0(Clip, 1);
            char *label = NULL;
            c->pin = g_build_filename(dir, nm, NULL);
            c->id = g_strdup_printf("pin:%s", nm);               /* never reaches a shell */
            if (g_str_has_suffix(nm, ".img")) {
                int w = 0, h = 0;
                gdk_pixbuf_get_file_info(c->pin, &w, &h);
                c->kind = 2;
                c->text = g_strdup("");
                c->title = g_strdup_printf("Image %d\xc3\x97%d", w, h);
                label = g_strdup("Image");
            } else {
                char *raw = NULL;
                gsize len = 0;
                g_file_get_contents(c->pin, &raw, &len, NULL);
                c->text = raw ? g_utf8_make_valid(raw, len) : g_strdup("");
                g_free(raw);
                c->title = g_strdup(c->text);
                g_strstrip(c->title);
                if (strlen(c->title) > 400) { char *cut = g_utf8_substring(c->title, 0, 200); g_free(c->title); c->title = cut; }
                if (g_regex_match(url, c->title, 0, NULL)) label = g_strdup("URL");
                else if (g_regex_match(colour, c->title, 0, NULL)) { c->kind = 3; label = g_strdup("Colour"); }
                else label = g_strdup("Text");
                if (!strcmp(label, "URL")) c->kind = 1;
            }
            c->sub = g_strdup_printf("Pinned \xe2\x80\xa2 %s", label);
            g_free(label);
            g_ptr_array_add(clips, c);
        }
        g_ptr_array_unref(names);
        g_free(dir);
    }
    lines = g_strsplit(valid, "\n", -1);
    for (i = 0; lines[i]; i++) {
        char *tab = strchr(lines[i], '\t'), *label, *when;
        const char *stamp;
        GMatchInfo *m = NULL;
        Clip *c;
        if (!tab) continue;
        *tab = 0;
        if (!all_digits(lines[i])) continue;                  /* ids go into shell commands later */
        c = g_new0(Clip, 1);
        c->id = g_strdup(lines[i]);
        c->text = g_strdup(tab + 1);
        if (g_regex_match(image, c->text, 0, &m)) {
            char *size = g_match_info_fetch(m, 1), *type = g_match_info_fetch(m, 2), *w = g_match_info_fetch(m, 3), *h = g_match_info_fetch(m, 4);
            char *upper = g_ascii_strup(type, -1);
            c->kind = 2;
            c->title = g_strdup_printf("Image %s×%s", w, h);
            label = g_strdup_printf("Image • %s • %s", upper, size);
            g_free(size); g_free(type); g_free(w); g_free(h); g_free(upper);
        } else {
            c->title = g_strdup(g_strstrip(tab + 1));
            if (g_regex_match(url, c->title, 0, NULL)) {
                const char *p = strstr(c->title, "://");
                char *host = g_strdup(p ? p + 3 : c->title);
                host[strcspn(host, "/?#")] = 0;
                c->kind = 1;
                label = g_strdup_printf("URL • %s", host);
                g_free(host);
            } else if (g_regex_match(colour, c->title, 0, NULL)) { c->kind = 3; label = g_strdup("Colour"); }
            else label = g_strdup("Text");
        }
        g_match_info_free(m);
        if (c->kind != 2 && pinned_text(c->title)) { g_free(label); clip_free(c); continue; }   /* shown once, as the pin */
        stamp = g_hash_table_lookup(times, c->id);
        when = clip_when(stamp ? g_ascii_strtoll(stamp, NULL, 10) : 0);
        c->sub = when ? g_strdup_printf("%s • %s", label, when) : g_strdup(label);
        g_free(label);
        g_free(when);
        g_ptr_array_add(clips, c);
    }
    g_strfreev(lines);
    g_regex_unref(image); g_regex_unref(url); g_regex_unref(colour);
    g_hash_table_destroy(times);
    g_free(out);
    g_free(valid);
}

static void clip_filter(void) {
    char *k = folded(query());
    guint i;
    g_ptr_array_set_size(shown_clips, 0);
    for (i = 0; clips && i < clips->len && shown_clips->len < 150; i++) {
        Clip *c = clips->pdata[i];
        char *t = folded(c->text), *s = folded(c->sub);
        if (!*k || strstr(t, k) || strstr(s, k)) g_ptr_array_add(shown_clips, c);
        g_free(t); g_free(s);
    }
    g_free(k);
}

static char *thumb_path(const char *id) {
    char *dir = home_path(".cache/glassd/clip"), *p = g_strdup_printf("%s/%s.img", dir, id);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    return p;
}

static GdkPixbuf *thumb(Clip *c) {
    GdkPixbuf *p;
    if (g_hash_table_lookup_extended(thumbs, c->id, NULL, (gpointer *)&p)) return p;
    if (c->pin) p = gdk_pixbuf_new_from_file_at_scale(c->pin, 144, 144, TRUE, NULL);
    else {
        char *path = thumb_path(c->id);
        if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
            char *q = g_shell_quote(path), *cmd = g_strdup_printf("umask 077; cliphist decode %s > %s", c->id, q);
            g_free(run_out(cmd));
            g_free(cmd);
            g_free(q);
        }
        p = gdk_pixbuf_new_from_file_at_scale(path, 144, 144, TRUE, NULL);
        g_free(path);
    }
    g_hash_table_insert(thumbs, g_strdup(c->id), p);
    return p;
}

static void unref_if(gpointer p) { if (p) g_object_unref(p); }

static void clip_delete(int i) {
    Clip *c;
    char *cmd, *path;
    if (i < 0 || i >= (int)shown_clips->len) return;
    c = shown_clips->pdata[i];
    if (c->pin) {                                   /* unpin */
        g_unlink(c->pin);
        g_hash_table_remove(thumbs, c->id);
        g_ptr_array_remove(clips, c);
        clip_filter();
        if (sel >= (int)shown_clips->len) sel = MAX(0, (int)shown_clips->len - 1);
        return;
    }
    cmd = g_strdup_printf("printf '%%s\\t\\n' %s | cliphist delete", c->id);
    g_free(run_out(cmd));
    g_free(cmd);
    path = thumb_path(c->id);
    g_unlink(path);
    g_free(path);
    g_hash_table_remove(thumbs, c->id);
    g_ptr_array_remove(clips, c);
    clip_filter();
    if (sel >= (int)shown_clips->len) sel = MAX(0, (int)shown_clips->len - 1);
}

/* pin the selected clip (a copy goes to a file) or unpin it */
static void clip_pin(int i) {
    Clip *c;
    int was_pin;
    if (i < 0 || i >= (int)shown_clips->len) return;
    c = shown_clips->pdata[i];
    was_pin = c->pin != NULL;
    if (c->pin) g_unlink(c->pin);
    else {
        char *dir = home_path(".local/share/glassd/pins"), *path, *q, *cmd;
        g_mkdir_with_parents(dir, 0700);
        path = g_strdup_printf("%s/%" G_GINT64_FORMAT ".%s", dir, g_get_real_time(), c->kind == 2 ? "img" : "txt");
        q = g_shell_quote(path);
        cmd = g_strdup_printf("umask 077; cliphist decode %s > %s", c->id, q);
        g_free(run_out(cmd));
        g_free(cmd); g_free(q); g_free(path); g_free(dir);
    }
    clip_load();
    clip_filter();
    sel = was_pin ? MIN(sel, MAX(0, (int)shown_clips->len - 1)) : 0;   /* c is gone now */
}

static void clip_wipe(void) {
    g_free(run_out("cliphist wipe; rm -rf \"$HOME/.cache/glassd/clip\" \"$HOME/.cache/glassd/clip-times\""));
    g_hash_table_remove_all(thumbs);
    g_ptr_array_set_size(shown_clips, 0);
    clip_load();                                    /* pinned clips stay */
    clip_filter();
    sel = 0;
}

/* ───────────── emoji ───────────── */
static void emoji_load(void) {
    static JsonNode *n;                     /* the strings below point into it */
    JsonArray *a;
    guint i;
    if (emo) return;
    n = load_json(".config/macshell/glassd/emoji.json");
    if (!n || !JSON_NODE_HOLDS_ARRAY(n)) return;
    a = json_node_get_array(n);
    emo = g_new0(Emo, json_array_get_length(a));
    for (i = 0; i < json_array_get_length(a); i++) {
        JsonArray *e = json_array_get_array_element(a, i);
        char *both;
        emo[n_emo].ch = json_array_get_string_element(e, 0);
        emo[n_emo].name = json_array_get_string_element(e, 1);
        both = g_strconcat(emo[n_emo].name, " ", json_array_get_string_element(e, 2), NULL);
        emo[n_emo].words = g_utf8_casefold(both, -1);
        g_free(both);
        emo[n_emo].cat = json_array_get_int_element(e, 3);
        n_emo++;
    }
}

static char **emoji_recent(void) { return g_strsplit(cfg_str("emoji.recent", ""), " ", -1); }

static void emoji_filter(void) {
    char *k = folded(query());
    int i, r;
    g_array_set_size(shown_emo, 0);
    g_strstrip(k);
    if (*k) {
        /* exact name, name starts with it, exact keyword, a word of the name, anything else */
        int rank;
        char *word = g_strconcat(" ", k, " ", NULL), *start = g_strconcat(" ", k, NULL);
        for (rank = 0; rank < 5; rank++)
            for (i = 0; i < n_emo && shown_emo->len < 240; i++) {
                char *padded;
                int got;
                if (!strstr(emo[i].words, k)) continue;
                padded = g_strconcat(" ", emo[i].words, " ", NULL);
                got = !strcmp(emo[i].name, k) ? 0 : g_str_has_prefix(emo[i].name, k) ? 1
                    : strstr(padded + strlen(emo[i].name) + 1, word) ? 2 : strstr(emo[i].name, start) ? 3 : 4;
                g_free(padded);
                if (got == rank) g_array_append_val(shown_emo, i);
            }
        g_free(word);
        g_free(start);
    } else if (em_cat == 0) {
        char **recent = emoji_recent();
        for (r = 0; recent[r]; r++)
            for (i = 0; i < n_emo; i++)
                if (!strcmp(recent[r], emo[i].ch)) { g_array_append_val(shown_emo, i); break; }
        g_strfreev(recent);
    } else {
        for (i = 0; i < n_emo; i++) if (emo[i].cat == em_cat - 1) g_array_append_val(shown_emo, i);
    }
    g_free(k);
}

static void emoji_remember(const char *ch) {
    char **old = emoji_recent();
    GString *s = g_string_new(ch);
    int i, n = 1;
    for (i = 0; old[i] && n < 24; i++)
        if (*old[i] && strcmp(old[i], ch)) { g_string_append_printf(s, " %s", old[i]); n++; }
    cfg_set_str("emoji.recent", s->str);
    g_string_free(s, TRUE);
    g_strfreev(old);
}

/* ───────────── paste into the app you came from ───────────── */
static int is_terminal(const char *cls) {
    static const char *t[] = { "kitty", "foot", "alacritty", "wezterm", "ghostty", "konsole", "xterm", "terminal", "ptyxis", "console", "tilix" };
    char *low = g_ascii_strdown(cls ? cls : "", -1);
    guint i;
    int r = 0;
    for (i = 0; i < G_N_ELEMENTS(t) && !r; i++) r = strstr(low, t[i]) != NULL;
    g_free(low);
    return r;
}

static gboolean paste_now(gpointer u) {
    paste_id = 0;
    run(GPOINTER_TO_INT(u) ? "wtype -M ctrl -M shift -k v -m shift -m ctrl" : "wtype -M ctrl -k v -m ctrl");
    return G_SOURCE_REMOVE;
}

static void paste_soon(void) {
    if (!cfg_bool("clip.autopaste", 1) || !prev_class || !*prev_class || !has("wtype")) return;
    if (paste_id) g_source_remove(paste_id);
    paste_id = g_timeout_add(260, paste_now, GINT_TO_POINTER(is_terminal(prev_class)));
}

static gboolean focus_later(gpointer u) {
    char *s = g_strdup_printf("hl.dsp.focus({ window = \"address:%s\" })", (char *)u);
    focus_id = 0;
    hypr_dispatch(s);
    hypr_dispatch("hl.dsp.window.bring_to_top()");
    g_free(s);
    return G_SOURCE_REMOVE;
}

/* ───────────── activating things ───────────── */
static void run_action(int id) {
    switch (id) {
    case A_LOCK:     run("sleep 0.2; ~/.config/macshell/hypr/shell.sh lock"); break;
    case A_SLEEP:    run("systemctl suspend"); break;
    case A_SETTINGS: settings_open(NULL); break;
    case A_LOGOUT:   hypr_dispatch("hl.dsp.exit()"); break;
    case A_RESTART:  run("systemctl reboot"); break;
    case A_SHUTDOWN: run("systemctl poweroff"); break;
    case A_MISSION:  overview_toggle(NULL); break;
    case A_DESKTOP:  desktop_toggle(); break;
    case A_NC:       nc_toggle(); break;
    case A_SHOT:     shot_command("full", NULL); break;
    case A_SHOTAREA: shot_command("area", NULL); break;
    case A_RECORD:   shot_command("menu", NULL); break;
    case A_PICKER:   color_pick(); break;
    case A_TEXT:     text_grab(); break;
    case A_SCREENTIME: settings_open("screentime"); break;
    case A_SHAREWIFI: share_wifi(); break;
    case A_COLORS:   color_recent(); break;
    case A_WIDGETS:  widgets_edit(); break;
    case A_LOWPOWER: power_low_set(!power_low_get()); break;
    case A_DND:      notify_dnd_set(!notify_dnd_get()); break;
    case A_TRASH:    run("gio trash --empty && notify-send -a Trash -i user-trash 'Trash emptied'"); break;
    }
}

static int count(void) {
    switch (mode) {
    case M_APPS:  return cells->len;
    case M_CLIP:  return shown_clips->len;
    case M_EMOJI: return shown_emo->len;
    default:      return rows->len;
    }
}

static void activate(int i, int copy_only) {
    if (i < 0 || i >= count()) return;
    if (mode == M_APPS) {
        GAppInfo *a = g_object_ref(g_array_index(cells, Cell, i).app);
        spot_close();
        launch_app(a);
        g_object_unref(a);
    } else if (mode == M_CLIP) {
        Clip *c = shown_clips->pdata[i];
        char *q = c->pin ? g_shell_quote(c->pin) : NULL;
        char *cmd = c->pin ? g_strdup_printf("wl-copy < %s", q) : g_strdup_printf("cliphist decode %s | wl-copy", c->id);
        g_free(q);
        run(cmd);
        g_free(cmd);
        spot_close();
        if (!copy_only) paste_soon();
    } else if (mode == M_EMOJI) {
        const Emo *e = &emo[g_array_index(shown_emo, int, i)];
        char *argv[] = { "wl-copy", "--", (char *)e->ch, NULL };
        spawn(argv);
        emoji_remember(e->ch);
        spot_close();
        if (!copy_only) paste_soon();
    } else {
        Row *r = rows->pdata[i];
        if (r->kind == R_NOTE) return;
        if (r->confirm && armed != i) { armed = i; repaint(); return; }
        if (r->kind == R_APP) { GAppInfo *a = g_object_ref(r->app); spot_close(); launch_app(a); g_object_unref(a); }
        else if (r->kind == R_ACTION) { int id = r->id; spot_close(); run_action(id); }
        else if (r->kind == R_TIMER) { int secs = r->id; char *l = g_strdup(r->arg); spot_close(); timer_start(secs, l); g_free(l); }
        else if (r->kind == R_CALC) { char *argv[] = { "wl-copy", "--", r->arg, NULL }; spawn(argv); spot_close(); }
        else if (r->kind == R_WINDOW) {
            if (focus_id) g_source_remove(focus_id);
            focus_id = g_timeout_add_full(G_PRIORITY_DEFAULT, 80, focus_later, g_strdup(r->arg), g_free);
            spot_close();
        } else if (r->kind == R_FILE) { char *argv[] = { "xdg-open", r->arg, NULL }; spawn(argv); spot_close(); }
        else {
            char *e = g_uri_escape_string(r->arg, NULL, FALSE),
                 *url = g_str_has_prefix(r->arg, "https://") ? g_strdup(r->arg) : g_strconcat("https://search.brave.com/search?q=", e, NULL);
            char *argv[] = { "xdg-open", url, NULL };
            spawn(argv);
            g_free(url); g_free(e);
            spot_close();
        }
    }
}

/* ───────────── drawing ───────────── */
static void hit(int type, int index, double x, double y, double w, double h) {
    Hit t = { type, index, x, y, w, h };
    g_array_append_val(hits, t);
}

static void glyph_font(cairo_t *cr, const char *family, const char *s, double cx, double cy, double size) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string(family);
    PangoRectangle ink;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, s, -1);
    pango_layout_get_pixel_extents(l, NULL, &ink);
    cairo_move_to(cr, cx - ink.width / 2.0 - ink.x, cy - ink.height / 2.0 - ink.y);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
}

static void symbol(cairo_t *cr, const char *s, double cx, double cy, double size, double alpha) {
    cairo_set_source_rgba(cr, 1, 1, 1, alpha);
    glyph_font(cr, SYM, s, cx, cy, size);
}

static void fill_round(cairo_t *cr, double x, double y, double w, double h, double r, double red, double g, double b, double a) {
    rrect(cr, x, y, w, h, r);
    cairo_set_source_rgba(cr, red, g, b, a);
    cairo_fill(cr);
}

static void fill_accent(cairo_t *cr, double x, double y, double w, double h, double r, int danger) {
    double red, g, b;
    accent(&red, &g, &b);
    if (danger) { red = 1.0; g = 0.27; b = 0.23; }
    fill_round(cr, x, y, w, h, r, red, g, b, 0.96);
}

static void picture(cairo_t *cr, GdkPixbuf *p, double x, double y, double size) {
    double pw = gdk_pixbuf_get_width(p), ph = gdk_pixbuf_get_height(p), k = size / MAX(pw, ph);
    cairo_save(cr);
    cairo_translate(cr, x + (size - pw * k) / 2, y + (size - ph * k) / 2);
    cairo_scale(cr, k, k);
    gdk_cairo_set_source_pixbuf(cr, p, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void app_icon(cairo_t *cr, GAppInfo *a, double x, double y, double size) {
    GIcon *g = g_app_info_get_icon(a);
    char *key = g ? g_icon_to_string(g) : NULL;
    const char *k = key ? key : "application-x-executable";
    GdkPixbuf *p = g_hash_table_lookup(icons, k);
    if (!p) {
        GtkIconTheme *t = gtk_icon_theme_get_default();
        GtkIconInfo *ii = g ? gtk_icon_theme_lookup_by_gicon(t, g, 104, GTK_ICON_LOOKUP_FORCE_SIZE) : NULL;
        if (ii) { p = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
        if (!p) p = gtk_icon_theme_load_icon(t, "application-x-executable", 104, GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
        if (p) g_hash_table_insert(icons, g_strdup(k), p);
    }
    if (p) picture(cr, p, x, y, size);
    g_free(key);
}

static const struct { const char *glyph, *label; int mode; } nav[5] = {
    { "\xef\x80\x89", "Apps", M_APPS }, { "\xef\x81\xbb", "Files", -1 }, { "\xef\x83\xa7", "Actions", M_ACTIONS },
    { "\xef\x83\xaa", "Clipboard", M_CLIP }, { "\xef\x84\x98", "Emoji", M_EMOJI } };

static void scrollbar(cairo_t *cr, double x, double y, double h) {
    double len, at;
    if (content_h <= view_h + 1) return;
    len = MAX(28, h * view_h / content_h);
    at = (h - len) * scroll / (content_h - view_h);
    fill_round(cr, x, y + at, 4, len, 2, 1, 1, 1, 0.34);
}

static double rows_height(void) {
    if (!rows->len) return 0;
    return MIN((int)rows->len, file_term(query()) ? 5 : 8) * ROW_H;
}

static double card_target(void) { return rows->len ? 8 + PILL_H + 4 + rows_height() + 8 : 0; }

static void draw_home(cairo_t *cr) {
    double x = panel_x, y = panel_y, pill_w;
    int joined = rows->len > 0, i;
    pill_w = joined ? W : W - 5 * 60;
    if (card_h > 0.5) {
        double h = MAX(card_h, PILL_H + 16);
        glass(cr, x - 8, y - 8, W + 16, h, 32, 0.66);
        hit(H_PANEL, 0, x - 8, y - 8, W + 16, h);
    }
    if (!joined) { glass(cr, x, y, pill_w, PILL_H, 24, 0.62); hit(H_PANEL, 0, x, y, pill_w, PILL_H); }
    symbol(cr, "\xef\x80\x82", x + 27, y + 24, 17, 0.62);
    if (!*query())
        text(cr, hover_nav >= 0 ? nav[hover_nav].label : mode == M_ACTIONS ? "Actions" : "Spotlight Search", x + 49, y + 13, 17, 400, 0.58, pill_w - 100, 0);
    else {
        fill_round(cr, x + pill_w - 36, y + 13, 22, 22, 11, 1, 1, 1, 0.15);
        symbol(cr, "\xef\x80\x8d", x + pill_w - 25, y + 24, 11, 0.8);
        hit(H_CLEAR, 0, x + pill_w - 40, y + 9, 30, 30);
    }
    if (!joined)
        for (i = 0; i < 5; i++) {
            double t = CLAMP((nav_t * (OPEN_MS + 96) - i * 24) / OPEN_MS, 0, 1), e = 1 - pow(1 - t, 3);
            double bx = x + pill_w + 12 + i * 60, d = PILL_H * (0.88 + 0.12 * e), cx = bx + 24, cy = y + 24 + (1 - e) * 4;
            int on = (mode == nav[i].mode) || (nav[i].mode < 0 && file_term(query()));
            cairo_push_group(cr);
            glass(cr, cx - d / 2, cy - d / 2, d, d, d / 2, 0.62);
            if (on) fill_accent(cr, cx - d / 2 + 2, cy - d / 2 + 2, d - 4, d - 4, d / 2, 0);
            else if (hover_nav == i) fill_round(cr, cx - d / 2 + 2, cy - d / 2 + 2, d - 4, d - 4, d / 2, 1, 1, 1, 0.16);
            symbol(cr, nav[i].glyph, cx, cy, 17, 0.94);
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, e);
            hit(H_NAV, i, bx, y, PILL_H, PILL_H);
        }
    if (rows->len) {
        double top = y + PILL_H + 4, h = rows_height();
        int n = rows->len;
        view_h = h;
        content_h = n * ROW_H;
        cairo_save(cr);
        cairo_rectangle(cr, x, top, W, MAX(0, MIN(h, card_h - PILL_H - 16)));
        cairo_clip(cr);
        for (i = 0; i < n; i++) {
            Row *r = rows->pdata[i];
            double ry = top + i * ROW_H - scroll;
            int on = i == sel, two = r->kind == R_FILE;
            if (ry + ROW_H < top || ry > top + h) continue;
            if (on) fill_accent(cr, x, ry, W, ROW_H, 16, r->confirm && armed == i);
            if (r->app) app_icon(cr, r->app, x + 12, ry + 8, 30);
            else symbol(cr, r->glyph, x + 27, ry + 23, 17, 0.94);
            if (two) {
                text(cr, r->title, x + 54, ry + 5, 14, 400, 0.97, W - 72, 0);
                text(cr, r->sub, x + 54, ry + 25, 11, 400, on ? 0.82 : 0.55, on ? W - 200 : W - 72, 0);
                if (on) text(cr, "Ctrl+Y Quick Look", x + W - 16, ry + 25, 11, 500, 0.7, 0, 2);
            } else {
                text(cr, r->confirm && armed == i ? "Press Return again to confirm" : r->title, x + 54, ry + 14, 14, 400, 0.97, W - 260, 0);
                text(cr, r->sub, x + W - 16, ry + 16, 12, 400, on ? 0.82 : 0.55, 0, 2);
            }
            hit(H_ROW, i, x, MAX(ry, top), W, MIN(ry + ROW_H, top + h) - MAX(ry, top));
        }
        cairo_restore(cr);
        scrollbar(cr, x + W - 6, top + 4, h - 8);
    }
}

static void header(cairo_t *cr, const char *glyph, const char *title) {
    fill_accent(cr, panel_x + 20, panel_y + 15, 34, 34, 10, 0);
    symbol(cr, glyph, panel_x + 37, panel_y + 32, 16, 1);
    text(cr, title, panel_x + 66, panel_y + 17, 22, 500, 0.97, 0, 0);
}

static void draw_apps(cairo_t *cr) {
    double x = panel_x, y = panel_y, top = y + HEAD_H, h = panel_h - HEAD_H - 14;
    guint i;
    symbol(cr, nav[0].glyph, x + 36, y + 32, 21, 0.62);
    if (!*query()) text(cr, "Applications", x + 67, y + 17, 22, 400, 0.45, 0, 0);
    cairo_save(cr);
    cairo_rectangle(cr, x, top, W, h);
    cairo_clip(cr);
    for (i = 0; i < sections->len; i++) {
        Section *s = &g_array_index(sections, Section, i);
        double sy = top + s->y - scroll;
        if (sy + SEC_H > top && sy < top + h) text(cr, s->name, x + 24, sy + 5, 12, 600, 0.58, 0, 0);
    }
    for (i = 0; i < cells->len; i++) {
        Cell *c = &g_array_index(cells, Cell, i);
        double cx = x + c->x, cy = top + c->y - scroll;
        if (cy + APP_H < top || cy > top + h) continue;
        if ((int)i == sel) fill_round(cr, cx + 3, cy + 1, APP_W - 6, APP_H - 4, 18, 1, 1, 1, 0.17);
        app_icon(cr, c->app, cx + APP_W / 2 - 26, cy + 9, 52);
        text(cr, g_app_info_get_display_name(c->app), cx + APP_W / 2, cy + 68, 11.5, 400, 0.95, APP_W - 12, 1);
        hit(H_APP, i, cx, MAX(cy, top), APP_W, MIN(cy + APP_H, top + h) - MAX(cy, top));
    }
    if (!cells->len) text(cr, "No Results", x + W / 2, top + h / 2 - 9, 15, 500, 0.9, 0, 1);
    cairo_restore(cr);
    scrollbar(cr, x + W - 8, top + 4, h - 8);
}

static void draw_clip(cairo_t *cr) {
    double x = panel_x, y = panel_y, top = y + HEAD_H;
    int i, n = shown_clips->len;
    header(cr, nav[3].glyph, "Clipboard");
    symbol(cr, "\xef\x85\x81", x + W - 37, y + 32, 18, menu_open ? 1 : 0.75);
    hit(H_DOTS, 0, x + W - 54, y + 15, 34, 34);
    if (!n) {
        const char *t = !has("cliphist") || !has("wl-paste") ? "Clipboard history isn't set up"
                      : !cfg_bool("clip.history", 1) ? "Clipboard history is off"
                      : *query() ? "No Results" : "Nothing copied yet";
        const char *s = !has("cliphist") || !has("wl-paste") ? "Install cliphist and wl-clipboard"
                      : !*query() && cfg_bool("clip.history", 1) ? "Copy some text or an image and it will show up here" : "";
        text(cr, t, x + W / 2, top + 30, 15, 500, 0.95, 0, 1);
        text(cr, s, x + W / 2, top + 56, 12, 400, 0.58, 0, 1);
    }
    view_h = panel_h - HEAD_H - 14;
    content_h = n * CLIP_H;
    cairo_save(cr);
    cairo_rectangle(cr, x + 8, top, W - 16, view_h);
    cairo_clip(cr);
    for (i = 0; i < n; i++) {
        Clip *c = shown_clips->pdata[i];
        double ry = top + i * CLIP_H - scroll, ix = x + 22, iy = ry + 10;
        int on = i == sel;
        GdkPixbuf *p;
        if (ry + CLIP_H < top || ry > top + view_h) continue;
        if (on) fill_accent(cr, x + 8, ry + 2, W - 16, CLIP_H - 4, 16, 0);
        if (c->kind == 3) {
            GdkRGBA col;
            char *six = g_strndup(c->title, strlen(c->title) == 9 ? 7 : strlen(c->title));
            if (gdk_rgba_parse(&col, six)) fill_round(cr, ix, iy, 36, 36, 10, col.red, col.green, col.blue, 1);
            g_free(six);
        } else {
            fill_round(cr, ix, iy, 36, 36, 10, 1, 1, 1, on ? 0.22 : 0.10);
            if (c->kind == 2 && (p = thumb(c))) {
                cairo_save(cr);
                rrect(cr, ix, iy, 36, 36, 10);
                cairo_clip(cr);
                picture(cr, p, ix, iy, 36);
                cairo_restore(cr);
            } else symbol(cr, c->kind == 1 ? "\xef\x83\x81" : c->kind == 2 ? "\xef\x80\xbe" : "\xef\x85\x9c", ix + 18, iy + 18, 16, on ? 1 : 0.65);
        }
        text(cr, c->title, x + 70, ry + 9, 14, 400, 0.97, W - 130, 0);
        text(cr, c->sub, x + 70, ry + 31, 12, 400, on ? 0.82 : 0.55, W - 130, 0);
        if (on) text(cr, "↵", x + W - 36, ry + 17, 18, 500, 0.95, 0, 1);
        if (c->pin) symbol(cr, "\xef\x82\x8d", x + W - (on ? 66 : 36), ry + 28, 12, on ? 0.95 : 0.6);
        hit(H_CLIP, i, x + 8, MAX(ry, top), W - 16, MIN(ry + CLIP_H, top + view_h) - MAX(ry, top));
    }
    cairo_restore(cr);
    scrollbar(cr, x + W - 6, top + 4, view_h - 8);
    if (menu_open) {
        double mx = x + W - 270, my = y + 56;
        Clip *cs = sel < n ? shown_clips->pdata[sel] : NULL;
        const char *label[4] = { "Paste Automatically", cs && cs->pin ? "Unpin Selected   \xe2\x8c\x83P" : "Pin Selected   \xe2\x8c\x83P", "Delete Selected", "Clear History" };
        glass(cr, mx, my, 250, 172, 20, 0.95);
        hit(H_PANEL, 0, mx, my, 250, 172);
        for (i = 0; i < 4; i++) {
            double ry = my + 6 + i * 40;
            int over = ptr_x >= mx + 6 && ptr_x < mx + 244 && ptr_y >= ry && ptr_y < ry + 40;
            if (over || (i == 3 && clear_armed)) fill_accent(cr, mx + 6, ry, 238, 40, 14, i == 3 && clear_armed);
            if (i == 0 && cfg_bool("clip.autopaste", 1)) symbol(cr, "\xef\x80\x8c", mx + 24, ry + 20, 13, 1);
            text(cr, i == 3 && clear_armed ? "Click again to confirm" : label[i], mx + 44, ry + 11, 14, 400, 0.96, 0, 0);
            hit(H_MENU, i, mx + 6, ry, 238, 40);
        }
    }
}

static void draw_emoji(cairo_t *cr) {
    static const char *tabs[10] = { "🕘", "😀", "🧑", "🐻", "🍔", "✈️", "⚽", "💡", "🔣", "🏳️" };
    double x = panel_x, y = panel_y, top = y + HEAD_H + 42;
    int i, n = shown_emo->len;
    header(cr, nav[4].glyph, "Emoji");
    for (i = 0; i < 10; i++) {
        double tx = x + 20 + i * 60;
        if (em_cat == i && !*query()) fill_accent(cr, tx + 6, y + HEAD_H + 2, 48, 32, 12, 0);
        else if (ptr_x >= tx && ptr_x < tx + 60 && ptr_y >= y + HEAD_H && ptr_y < y + HEAD_H + 36) fill_round(cr, tx + 6, y + HEAD_H + 2, 48, 32, 12, 1, 1, 1, 0.14);
        cairo_set_source_rgba(cr, 1, 1, 1, *query() ? 0.35 : 1);
        glyph_font(cr, EMOJI, tabs[i], tx + 30, y + HEAD_H + 18, 19);
        hit(H_TAB, i, tx, y + HEAD_H, 60, 36);
    }
    view_h = EM_ROWS * EM_CELL;
    content_h = ((n + EM_COLS - 1) / EM_COLS) * EM_CELL;
    cairo_save(cr);
    cairo_rectangle(cr, x + 20, top, EM_COLS * EM_CELL, view_h);
    cairo_clip(cr);
    for (i = 0; i < n; i++) {
        double cx = x + 20 + (i % EM_COLS) * EM_CELL, cy = top + (i / EM_COLS) * EM_CELL - scroll;
        if (cy + EM_CELL < top || cy > top + view_h) continue;
        if (i == sel) fill_accent(cr, cx + 2, cy + 2, EM_CELL - 4, EM_CELL - 4, 14, 0);
        cairo_set_source_rgb(cr, 1, 1, 1);
        glyph_font(cr, EMOJI, emo[g_array_index(shown_emo, int, i)].ch, cx + EM_CELL / 2, cy + EM_CELL / 2, 30);
        hit(H_EMOJI, i, cx, MAX(cy, top), EM_CELL, MIN(cy + EM_CELL, top + view_h) - MAX(cy, top));
    }
    cairo_restore(cr);
    scrollbar(cr, x + W - 10, top + 4, view_h - 8);
    if (!n) text(cr, *query() ? "No Results" : "No recently used emoji", x + W / 2, top + view_h / 2 - 9, 14, 400, 0.58, 0, 1);
    fill_round(cr, x + 20, y + panel_h - 46, W - 40, 1, 0, 1, 1, 1, 0.14);
    if (n) {
        const Emo *e = &emo[g_array_index(shown_emo, int, CLAMP(sel, 0, n - 1))];
        char *s = g_strdup_printf("%s  %s", e->ch, e->name);
        text(cr, s, x + 24, y + panel_h - 31, 13, 400, 0.65, W - 200, 0);
        g_free(s);
    }
    text(cr, cfg_bool("clip.autopaste", 1) ? "Return to insert" : "Return to copy", x + W - 24, y + panel_h - 30, 12, 400, 0.42, 0, 2);
}

static void place(void) {
    panel_x = round((W_screen - W) / 2);
    panel_w = W;
    if (mode == M_APPS) panel_h = MIN(MIN(HEAD_H + MAX(content_h, 120) + 14, 520), H_screen - 40);
    else if (mode == M_CLIP) panel_h = HEAD_H + (shown_clips->len ? MIN((int)shown_clips->len, 7) * CLIP_H + 14 : 118);
    else if (mode == M_EMOJI) panel_h = HEAD_H + 42 + EM_ROWS * EM_CELL + 46;
    else panel_h = PILL_H;
    if (mode >= M_APPS) panel_y = MAX(8, round(H_screen * 0.4 - panel_h / 2));
    else panel_y = round(H_screen * 0.4 - 24);
}

/* the text field follows whichever header is showing */
static void place_entry(void) {
    double x, y, w;
    const char *size;
    GtkStyleContext *st = gtk_widget_get_style_context(entry);
    place();
    if (mode == M_APPS) { x = panel_x + 64; y = panel_y + 14; w = W - 100; size = "big"; }
    else if (mode == M_CLIP) { x = panel_x + 190; y = panel_y + 14; w = W - 250; size = "big"; }
    else if (mode == M_EMOJI) { x = panel_x + 148; y = panel_y + 14; w = W - 170; size = "big"; }
    else { x = panel_x + 46; y = panel_y + 6; w = (rows->len ? W : W - 5 * 60) - 90; size = "pill"; }
    gtk_style_context_remove_class(st, "big");
    gtk_style_context_remove_class(st, "pill");
    gtk_style_context_add_class(st, size);
    gtk_widget_set_size_request(entry, (int)w, 36);
    gtk_fixed_move(GTK_FIXED(gtk_widget_get_parent(entry)), entry, (int)x, (int)y);
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    double e = 1 - pow(1 - vis, 3), scale = 0.97 + 0.03 * e;
    (void)u;
    W_screen = gtk_widget_get_allocated_width(w);
    H_screen = gtk_widget_get_allocated_height(w);
    place();
    g_array_set_size(hits, 0);
    cairo_push_group(cr);
    if (vis < 1) {
        cairo_translate(cr, W_screen / 2, panel_y + panel_h / 2);
        cairo_scale(cr, scale, scale);
        cairo_translate(cr, -W_screen / 2, -(panel_y + panel_h / 2));
    }
    if (mode >= M_APPS) {
        glass(cr, panel_x, panel_y, W, panel_h, 32, 0.68);
        hit(H_PANEL, 0, panel_x, panel_y, W, panel_h);
        if (mode == M_APPS) draw_apps(cr);
        else if (mode == M_CLIP) draw_clip(cr);
        else draw_emoji(cr);
    } else draw_home(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, e);
    return FALSE;                       /* the text field draws on top */
}

/* ───────────── animation ───────────── */
static void destroy_window(void);

static gboolean tick(GtkWidget *w, GdkFrameClock *clock, gpointer u) {
    gint64 now = gdk_frame_clock_get_frame_time(clock);
    double dt = tick_last ? (now - tick_last) / 1000.0 : 0, target = mode < M_APPS ? card_target() : 0;
    int busy = 0;
    (void)u;
    tick_last = now;
    dt = CLAMP(dt, 0, 50);
    if (closing) {
        vis = MAX(0, vis - dt / SHUT_MS);
        if (vis <= 0) { tick_id = 0; destroy_window(); return G_SOURCE_REMOVE; }
        busy = 1;
    } else if (vis < 1) { vis = MIN(1, vis + dt / OPEN_MS); busy = 1; }
    if (nav_t < 1) { nav_t = MIN(1, nav_t + dt / (OPEN_MS + 96)); busy = 1; }
    if (fabs(target - card_h) > 0.5) {
        if (card_h < PILL_H + 16 && target > 0) card_h = PILL_H + 16;
        card_h += (target - card_h) * (1 - exp(-dt / 45.0));
        busy = 1;
    } else card_h = target;
    gtk_widget_set_opacity(entry, 1 - pow(1 - vis, 3));
    gtk_widget_queue_draw(w);
    if (!busy) { tick_id = 0; return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

static void animate(void) {
    if (tick_id || !canvas) return;
    tick_last = 0;
    tick_id = gtk_widget_add_tick_callback(canvas, tick, NULL, NULL);
}

/* ───────────── state changes ───────────── */
static void ensure_visible(void) {
    double top, h;
    if (mode == M_CLIP) { top = sel * CLIP_H; h = CLIP_H; }
    else if (mode == M_EMOJI) { top = (sel / EM_COLS) * EM_CELL; h = EM_CELL; }
    else if (mode == M_APPS) {
        if (sel >= (int)cells->len) return;
        top = g_array_index(cells, Cell, sel).y; h = APP_H;
        if (top <= SEC_H) { scroll = 0; return; }
        view_h = panel_h - HEAD_H - 14;
    } else { top = sel * ROW_H; h = ROW_H; view_h = rows_height(); }
    if (top < scroll) scroll = top;
    else if (top + h > scroll + view_h) scroll = MAX(0, top + h - view_h);
}

/* rebuild what is listed for the current mode and query */
static void refresh(void) {
    guint i;
    g_ptr_array_set_size(rows, 0);
    armed = -1;
    if (mode == M_APPS) apps_layout();
    else if (mode == M_CLIP) clip_filter();
    else if (mode == M_EMOJI) emoji_filter();
    else if (mode == M_ACTIONS && !file_term(query())) {
        char *k = folded(query());
        for (i = 0; i < A_N; i++) {
            char *t = folded(actions[i].title);
            if (strstr(t, k)) action_row(i);
            g_free(t);
        }
        g_free(k);
    } else home_rows();
    if (sel >= count()) sel = 0;
    place_entry();
    animate();
    repaint();
}

static void set_mode(int m) {
    mode = m;
    sel = 0;
    scroll = 0;
    content_h = 0;
    card_h = 0;
    menu_open = clear_armed = 0;
    hover_nav = -1;
    if (m == M_CLIP) clip_load();
    if (m == M_EMOJI) {
        char **recent;
        emoji_load();
        recent = emoji_recent();
        em_cat = recent[0] && *recent[0] ? 0 : 1;
        g_strfreev(recent);
    }
    if (*query()) gtk_entry_set_text(GTK_ENTRY(entry), "");        /* refreshes */
    else refresh();
    gtk_entry_grab_focus_without_selecting(GTK_ENTRY(entry));
}

static void changed(GtkEditable *e, gpointer u) {
    (void)e; (void)u;
    sel = 0;
    scroll = 0;
    refresh();
}

static void nav_click(int i) {
    if (nav[i].mode >= 0) { set_mode(mode == nav[i].mode ? M_HOME : nav[i].mode); return; }
    /* Files is the "file " prefix in the search field */
    if (mode != M_HOME) set_mode(M_HOME);
    gtk_entry_set_text(GTK_ENTRY(entry), file_term(query()) ? "" : "file ");
    gtk_entry_grab_focus_without_selecting(GTK_ENTRY(entry));
    gtk_editable_set_position(GTK_EDITABLE(entry), -1);
}

static void move(int d, int clamp) {
    int n = count();
    if (!n) return;
    sel = MIN(sel, n - 1) + d;
    if (clamp) sel = CLAMP(sel, 0, n - 1);
    else sel = (sel + n) % n;
    armed = -1;
    ensure_visible();
    repaint();
}

/* up and down in the app grid: the nearest icon in the next row */
static void move_row(int dir) {
    Cell *now;
    int i, best = -1;
    double want = 0, bd = 1e12;
    if (!cells->len) return;
    now = &g_array_index(cells, Cell, CLAMP(sel, 0, (int)cells->len - 1));
    for (i = sel + dir; i >= 0 && i < (int)cells->len; i += dir) {
        Cell *c = &g_array_index(cells, Cell, i);
        if (fabs(c->y - now->y) < 1) continue;
        if (best < 0) want = c->y;
        else if (fabs(c->y - want) > 1) break;
        if (fabs(c->x - now->x) < bd) { bd = fabs(c->x - now->x); best = i; }
    }
    if (best >= 0) { sel = best; ensure_visible(); repaint(); }
}

static gboolean key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    guint k = e->keyval;
    (void)w; (void)u;
    if (closing) return TRUE;
    using_pointer = 0;
    if (k == GDK_KEY_Escape) {
        if (menu_open) { menu_open = clear_armed = 0; repaint(); }
        else if (*query()) gtk_entry_set_text(GTK_ENTRY(entry), "");
        else if (mode != M_HOME) set_mode(M_HOME);
        else spot_close();
        return TRUE;
    }
    if (mode == M_EMOJI) {
        if (k == GDK_KEY_Left || k == GDK_KEY_Right) { move(k == GDK_KEY_Left ? -1 : 1, 1); return TRUE; }
        if (k == GDK_KEY_Up || k == GDK_KEY_Down) { move(k == GDK_KEY_Up ? -EM_COLS : EM_COLS, 1); return TRUE; }
        if (k == GDK_KEY_Tab || k == GDK_KEY_ISO_Left_Tab) {
            if (!*query()) { em_cat = (em_cat + (k == GDK_KEY_Tab ? 1 : 9)) % 10; sel = 0; scroll = 0; refresh(); }
            return TRUE;
        }
    }
    if (mode == M_APPS) {
        if (k == GDK_KEY_Left || k == GDK_KEY_Right) { move(k == GDK_KEY_Left ? -1 : 1, 1); return TRUE; }
        if (k == GDK_KEY_Up || k == GDK_KEY_Down) { move_row(k == GDK_KEY_Up ? -1 : 1); return TRUE; }
    }
    if (k == GDK_KEY_Down || k == GDK_KEY_Tab) { move(1, 0); return TRUE; }
    if (k == GDK_KEY_Up || k == GDK_KEY_ISO_Left_Tab) { move(-1, 0); return TRUE; }
    if ((e->state & GDK_CONTROL_MASK) && (k == GDK_KEY_y || k == GDK_KEY_Y) && mode != M_CLIP && sel >= 0 && sel < (int)rows->len
        && ((Row *)rows->pdata[sel])->kind == R_FILE) { quicklook_open(((Row *)rows->pdata[sel])->arg); return TRUE; }   /* Quick Look, as Cmd+Y */
    if (mode == M_CLIP && k == GDK_KEY_Delete) { clip_delete(sel); refresh(); ensure_visible(); return TRUE; }
    if (mode == M_CLIP && (e->state & GDK_CONTROL_MASK) && (k == GDK_KEY_p || k == GDK_KEY_P)) { clip_pin(sel); refresh(); ensure_visible(); return TRUE; }
    if (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter) {
        activate(sel, (e->state & GDK_SHIFT_MASK) != 0);      /* Shift+Return copies without pasting */
        return TRUE;
    }
    return FALSE;                                             /* ordinary typing goes to the field */
}

static Hit *hit_at(double x, double y) {
    int i;
    for (i = (int)hits->len - 1; i >= 0; i--) {
        Hit *h = &g_array_index(hits, Hit, i);
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) return h;
    }
    return NULL;
}

static gboolean motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    Hit *h;
    (void)w; (void)u;
    if (closing) return TRUE;
    /* a pointer that merely happens to rest where results appear must not steal the selection */
    if (ptr_x < 0) { ptr_x = e->x; ptr_y = e->y; return TRUE; }
    if (fabs(e->x - ptr_x) < 0.5 && fabs(e->y - ptr_y) < 0.5) return TRUE;
    ptr_x = e->x; ptr_y = e->y;
    using_pointer = 1;
    h = hit_at(e->x, e->y);
    hover_nav = h && h->type == H_NAV ? h->index : -1;
    if (h && !menu_open && (h->type == H_ROW || h->type == H_APP || h->type == H_CLIP || h->type == H_EMOJI) && sel != h->index) {
        sel = h->index;
        armed = -1;
    }
    repaint();
    return TRUE;
}

static gboolean press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    Hit *h;
    (void)w; (void)u;
    if (closing || e->type != GDK_BUTTON_PRESS || e->button != 1) return TRUE;
    ptr_x = e->x; ptr_y = e->y;
    h = hit_at(e->x, e->y);
    if (menu_open && (!h || h->type != H_MENU)) {
        if (!h || h->type != H_PANEL) { menu_open = clear_armed = 0; repaint(); }
        return TRUE;
    }
    if (!h) { spot_close(); return TRUE; }                    /* a click outside */
    switch (h->type) {
    case H_NAV:   nav_click(h->index); break;
    case H_CLEAR: gtk_entry_set_text(GTK_ENTRY(entry), ""); break;
    case H_ROW: case H_APP: case H_CLIP: case H_EMOJI: sel = h->index; activate(sel, 0); break;
    case H_TAB:   gtk_entry_set_text(GTK_ENTRY(entry), ""); em_cat = h->index; sel = 0; scroll = 0; refresh(); break;
    case H_DOTS:  menu_open = !menu_open; clear_armed = 0; repaint(); break;
    case H_MENU:
        if (h->index == 0) cfg_set_bool("clip.autopaste", !cfg_bool("clip.autopaste", 1));
        else if (h->index == 1) { clip_pin(sel); menu_open = 0; refresh(); }
        else if (h->index == 2) { clip_delete(sel); menu_open = 0; refresh(); }
        else if (clear_armed) { clip_wipe(); menu_open = clear_armed = 0; refresh(); }
        else clear_armed = 1;
        repaint();
        break;
    }
    return TRUE;
}

static gboolean wheel(GtkWidget *w, GdkEventScroll *e, gpointer u) {
    double dx = 0, dy = 0;
    (void)w; (void)u;
    if (e->direction == GDK_SCROLL_UP) dy = -1;
    else if (e->direction == GDK_SCROLL_DOWN) dy = 1;
    else if (e->direction == GDK_SCROLL_SMOOTH) gdk_event_get_scroll_deltas((GdkEvent *)e, &dx, &dy);
    scroll = CLAMP(scroll + dy * 40, 0, MAX(0, content_h - view_h));
    repaint();
    return TRUE;
}

/* ───────────── open and close ───────────── */
static void destroy_window(void) {
    if (!win) return;
    if (tick_id) gtk_widget_remove_tick_callback(canvas, tick_id);
    tick_id = 0;
    if (find_id) g_source_remove(find_id);
    find_id = 0;
    if (find_cancel) g_cancellable_cancel(find_cancel);
    g_clear_object(&find_cancel);
    gtk_widget_destroy(win);
    win = canvas = entry = NULL;
    closing = 0;
    trim_later();
    g_clear_pointer(&file_query, g_free);
    g_clear_pointer(&file_hits, g_ptr_array_unref);
    g_ptr_array_set_size(rows, 0);
    g_ptr_array_set_size(shown_clips, 0);
    g_clear_pointer(&clips, g_ptr_array_unref);
    g_hash_table_remove_all(icons);
    g_hash_table_remove_all(thumbs);
}

/* hands the keyboard back at once, then fades out */
static void spot_close(void) {
    cairo_region_t *none;
    if (!win || closing) return;
    closing = 1;
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    none = cairo_region_create();
    gtk_widget_input_shape_combine_region(win, none);
    cairo_region_destroy(none);
    animate();
}

static void remember_window(void) {
    JsonNode *n = hypr_json("j/activewindow");
    g_clear_pointer(&prev_class, g_free);
    g_clear_pointer(&prev_addr, g_free);
    if (n && JSON_NODE_HOLDS_OBJECT(n)) {
        JsonObject *o = json_node_get_object(n);
        prev_class = g_strdup(json_object_get_string_member_with_default(o, "class", ""));
        prev_addr = g_strdup(json_object_get_string_member_with_default(o, "address", ""));
    }
    if (n) json_node_unref(n);
}

static void styles(void) {
    static GtkCssProvider *css;
    if (css) return;
    css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "#spot entry { font-family: 'Open Runde', sans-serif; color: white; caret-color: white; background: transparent; border: none; box-shadow: none; outline: none; padding: 0 3px; min-height: 0; text-shadow: none; }"
        "#spot entry.pill { font-size: 17px; }"
        "#spot entry.big { font-size: 22px; }"
        "#spot entry selection { background-color: rgba(10,132,255,0.9); color: white; }", -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), 900);
}

static void setup(void) {
    if (rows) return;
    rows = g_ptr_array_new_with_free_func(row_free);
    shown_clips = g_ptr_array_new();
    shown_emo = g_array_new(FALSE, FALSE, sizeof(int));
    cells = g_array_new(FALSE, FALSE, sizeof(Cell));
    sections = g_array_new(FALSE, FALSE, sizeof(Section));
    hits = g_array_new(FALSE, FALSE, sizeof(Hit));
    icons = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    thumbs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, unref_if);
}

/* the compositor decides the screen, so move the field again once the real size is known */
static gboolean resized(gpointer u) { (void)u; if (win && !closing) { place_entry(); repaint(); } return G_SOURCE_REMOVE; }
static void allocated(GtkWidget *w, GtkAllocation *a, gpointer u) {
    (void)w; (void)u;
    if (fabs(a->width - W_screen) < 1 && fabs(a->height - H_screen) < 1) return;
    W_screen = a->width;
    H_screen = a->height;
    g_idle_add(resized, NULL);
}

void spot_toggle(const char *what) {
    GtkWidget *fixed;
    GdkDisplay *dpy = gdk_display_get_default();
    int m = M_HOME, i;
    if (what) {
        if (!strcmp(what, "apps")) m = M_APPS;
        else if (!strcmp(what, "actions")) m = M_ACTIONS;
        else if (!strcmp(what, "clip") || !strcmp(what, "clipboard")) m = M_CLIP;
        else if (!strcmp(what, "emoji")) m = M_EMOJI;
    }
    setup();
    if (win && closing) destroy_window();
    if (win) {                                    /* the same key closes it, another key switches panel */
        if (m == mode || m == M_HOME) spot_close();
        else set_mode(m);
        return;
    }
    panel_close();
    styles();
    remember_window();
    apps_load();
    if (paste_id) { g_source_remove(paste_id); paste_id = 0; }
    mode = M_HOME;
    vis = nav_t = card_h = 0;
    ptr_x = ptr_y = -1;
    hover_nav = -1;
    win = layer_window("glassd-spot", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_widget_set_name(win, "spot");
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    /* a first guess at the size, so the field starts in the right place; draw() has the real one */
    {
        GdkMonitor *mon = gdk_display_get_primary_monitor(dpy) ? gdk_display_get_primary_monitor(dpy) : gdk_display_get_monitor(dpy, 0);
        GdkRectangle r = { 0, 0, 1280, 720 };
        if (mon) gdk_monitor_get_geometry(mon, &r);
        W_screen = r.width;
        H_screen = r.height;
    }
    canvas = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(canvas), FALSE);
    gtk_widget_add_events(canvas, GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    g_signal_connect(canvas, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(canvas, "button-press-event", G_CALLBACK(press), NULL);
    g_signal_connect(canvas, "motion-notify-event", G_CALLBACK(motion), NULL);
    g_signal_connect(canvas, "scroll-event", G_CALLBACK(wheel), NULL);
    fixed = gtk_fixed_new();
    entry = gtk_entry_new();
    gtk_entry_set_has_frame(GTK_ENTRY(entry), FALSE);
    gtk_entry_set_width_chars(GTK_ENTRY(entry), 1);
    gtk_widget_set_opacity(entry, 0);
    g_signal_connect(entry, "changed", G_CALLBACK(changed), NULL);
    gtk_fixed_put(GTK_FIXED(fixed), entry, 0, 0);
    gtk_container_add(GTK_CONTAINER(canvas), fixed);
    gtk_container_add(GTK_CONTAINER(win), canvas);
    g_signal_connect(win, "key-press-event", G_CALLBACK(key), NULL);
    gtk_widget_show_all(win);
    g_signal_connect(canvas, "size-allocate", G_CALLBACK(allocated), NULL);
    set_mode(m);
}

