/* Keyboard shortcuts cheat sheet: `glassd keys` (Super + /). Reads the live binds from Hyprland, so it always
 * matches the config. Binds with a description show it; plain Hyprland binds are named from what they do;
 * the number row is folded into one line. Any key or click closes it. */
#include "common.h"

#define COL_W 372.0
#define ROW_H 27.0
#define HEAD_H 34.0

typedef struct { int section; char *keys, *what; } Entry;
enum { S_SHELL, S_WINDOWS, S_DESKTOPS, S_KEYS, S_OTHER, S_N };
static const char *section_name[S_N] = { "Shell", "Windows", "Desktops", "Hardware keys", "Your shortcuts" };

static GtkWidget *win, *area;
static GPtrArray *entries;
static double panel_w, panel_h;

static void entry_free(gpointer p) { Entry *e = p; g_free(e->keys); g_free(e->what); g_free(e); }

static char *combo(gint64 mods, const char *key) {
    GString *s = g_string_new(NULL);
    static const struct { int bit; const char *name; } m[] = { { 64, "Super" }, { 4, "Ctrl" }, { 8, "Alt" }, { 1, "Shift" } };
    static const struct { const char *from, *to; } k[] = {
        { "left", "\xe2\x86\x90" }, { "right", "\xe2\x86\x92" }, { "up", "\xe2\x86\x91" }, { "down", "\xe2\x86\x93" },
        { "Return", "Return" }, { "Space", "Space" }, { "period", "." }, { "slash", "/" }, { "TAB", "Tab" }, { "Tab", "Tab" },
        { "ESCAPE", "Esc" }, { "Escape", "Esc" }, { "PRINT", "Print" }, { "Print", "Print" }, { "mouse:272", "Left drag" }, { "mouse:273", "Right drag" },
        { "mouse_down", "Scroll" }, { "mouse_up", "Scroll" }, { "XF86AudioRaiseVolume", "Volume Up" }, { "XF86AudioLowerVolume", "Volume Down" },
        { "XF86AudioMute", "Mute" }, { "XF86AudioMicMute", "Mic Mute" }, { "XF86MonBrightnessUp", "Brightness Up" },
        { "XF86MonBrightnessDown", "Brightness Down" }, { "XF86AudioPlay", "Play" }, { "XF86AudioPause", "Pause" }, { "XF86AudioNext", "Next" },
        { "XF86AudioPrev", "Previous" }, { "XF86LaunchA", "Overview key" }, { "XF86LaunchB", "Overview key" }, { "XF86Search", "Search key" },
        { "XF86Sleep", "Sleep key" }, { "XF86Back", "Back key" }, { "XF86Forward", "Forward key" }, { "XF86Reload", "Refresh key" },
        { "XF86FullScreen", "Full Screen key" }, { "Caps_Lock", "Caps Lock" } };
    guint i;
    const char *kn = key;
    for (i = 0; i < G_N_ELEMENTS(m); i++) if (mods & m[i].bit) g_string_append_printf(s, "%s\x1f", m[i].name);
    for (i = 0; i < G_N_ELEMENTS(k); i++) if (!strcmp(key, k[i].from)) kn = k[i].to;
    g_string_append(s, kn);
    return g_string_free(s, FALSE);
}

static const char *derive(const char *disp, const char *key, gint64 mods, int *section) {
    int digit = strlen(key) == 1 && g_ascii_isdigit(key[0]);
    *section = S_WINDOWS;
    if (strstr(disp, "(close)")) return "Close window";
    if (strstr(disp, "(kill)")) return "Force quit window";
    if (strstr(disp, "(fullscreen)")) return "Full screen";
    if (strstr(disp, "(float)")) return "Float or tile the window";
    if (strstr(disp, "(pseudo)")) return "Pseudo-tile";
    if (strstr(disp, "(layout)")) return "Toggle split";
    if (strstr(disp, "(drag)")) return "Move window";
    if (strstr(disp, "(resize)")) return "Resize window";
    if (strstr(disp, "(send_shortcut)")) { *section = S_KEYS; return "Refresh"; }
    if (strstr(disp, "(focus)")) {
        if (digit) { *section = S_DESKTOPS; return "Go to desktop"; }
        if (g_str_has_prefix(key, "mouse_")) { *section = S_DESKTOPS; return "Next or previous desktop"; }
        if (g_str_has_prefix(key, "XF86")) { *section = S_DESKTOPS; return "Next or previous desktop"; }
        if (!strcmp(key, "S")) { *section = S_DESKTOPS; return "Scratchpad"; }
        return "Move focus";
    }
    if (strstr(disp, "(move)")) {
        *section = S_DESKTOPS;
        if (digit) return "Move window to desktop";
        if (!strcmp(key, "S")) return "Move window to the scratchpad";
        return "Move window";
    }
    (void)mods;
    *section = S_OTHER;
    return "Runs a command";
}

static void add(int section, const char *keys, const char *what) {
    Entry *e;
    guint i;
    for (i = 0; i < entries->len; i++) {                /* same action on several keys: one line */
        Entry *o = entries->pdata[i];
        if (o->section == section && !strcmp(o->what, what) && strcmp(what, "Runs a command")) {
            const char *ok = strrchr(o->keys, '\x1f'), *nk = strrchr(keys, '\x1f');
            size_t op = ok ? (size_t)(ok - o->keys) : 0, np = nk ? (size_t)(nk - keys) : 0;
            char *n;
            if (strstr(o->keys, keys)) return;
            if (op == np && op && !strncmp(o->keys, keys, op) && !strchr(o->keys, '\x1e') && strlen(o->keys) < 48)
                n = g_strdup_printf("%s\x1f%s", o->keys, nk + 1);          /* Super ← → ↑ ↓ */
            else if (!strchr(o->keys, '\x1e')) n = g_strdup_printf("%s\x1e%s", o->keys, keys);
            else return;                                                   /* two ways is enough to show */
            g_free(o->keys);
            o->keys = n;
            return;
        }
    }
    e = g_new0(Entry, 1);
    e->section = section;
    e->keys = g_strdup(keys);
    e->what = g_strdup(what);
    g_ptr_array_add(entries, e);
}

/* Lua binds hide their commands, so read them from hyprland.lua: "SUPER+W" -> "chromium" */
static GHashTable *commands;

static gint by_text(gconstpointer a, gconstpointer b) { return g_strcmp0(*(char *const *)a, *(char *const *)b); }

static char *norm(const char *combo) {          /* "SUPER + SHIFT + w" -> "SHIFT+SUPER+W", order-free */
    char **p = g_strsplit(combo, "+", -1), *out;
    GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
    int i;
    for (i = 0; p[i]; i++) { char *t = g_ascii_strup(g_strstrip(p[i]), -1); if (*t) g_ptr_array_add(a, t); else g_free(t); }
    g_ptr_array_sort(a, by_text);
    g_ptr_array_add(a, NULL);
    out = g_strjoinv("+", (char **)a->pdata);
    g_ptr_array_free(a, TRUE);
    g_strfreev(p);
    return out;
}

static void read_commands(void) {
    char *path = g_build_filename(g_get_user_config_dir(), "hypr/hyprland.lua", NULL), *src = NULL;
    GHashTable *vars = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    GRegex *var = g_regex_new("^local\\s+(\\w+)\\s*=\\s*\"([^\"]*)\"", G_REGEX_MULTILINE, 0, NULL);
    GRegex *bind = g_regex_new("^\\s*hl\\.bind\\((.+?),\\s*hl\\.dsp\\.exec_cmd\\((.+?)\\)\\s*[,)]", G_REGEX_MULTILINE, 0, NULL);
    GMatchInfo *m;
    if (!commands) commands = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    g_hash_table_remove_all(commands);
    if (g_file_get_contents(path, &src, NULL, NULL)) {
        for (g_regex_match(var, src, 0, &m); g_match_info_matches(m); g_match_info_next(m, NULL))
            g_hash_table_insert(vars, g_match_info_fetch(m, 1), g_match_info_fetch(m, 2));
        g_match_info_free(m);
        for (g_regex_match(bind, src, 0, &m); g_match_info_matches(m); g_match_info_next(m, NULL)) {
            char *k = g_match_info_fetch(m, 1), *c = g_match_info_fetch(m, 2), **parts = g_strsplit(k, "..", -1), *cmd = NULL;
            GString *combo = g_string_new(NULL);
            int i;
            for (i = 0; parts[i]; i++) {                /* mainMod .. " + W" */
                char *t = g_strstrip(parts[i]);
                if (*t == '"') { t++; if (*t && t[strlen(t) - 1] == '"') t[strlen(t) - 1] = 0; g_string_append(combo, t); }
                else if (g_hash_table_lookup(vars, t)) g_string_append(combo, g_hash_table_lookup(vars, t));
            }
            g_strstrip(c);
            if (*c == '"') { cmd = g_strdup(c + 1); if (*cmd && cmd[strlen(cmd) - 1] == '"') cmd[strlen(cmd) - 1] = 0; }
            else if (g_hash_table_lookup(vars, c)) cmd = g_strdup(g_hash_table_lookup(vars, c));
            else { char *q = strrchr(c, '"'); if (q) { *q = 0; q = strrchr(c, '"'); if (q) cmd = g_strdup(q + 1); } }
            if (cmd) g_hash_table_insert(commands, norm(combo->str), cmd);
            g_string_free(combo, TRUE);
            g_strfreev(parts);
            g_free(k); g_free(c);
        }
        g_match_info_free(m);
    }
    g_regex_unref(var); g_regex_unref(bind);
    g_hash_table_destroy(vars);
    g_free(src); g_free(path);
}

/* a few words for a shell command */
static char *say(const char *cmd) {
    static const struct { const char *has, *words; } known[] = {
        { "play-pause", "Play or pause" }, { "playerctl", NULL }, { "set-mute @DEFAULT_AUDIO_SOURCE@", "Mute the microphone" },
        { "set-mute", "Mute" }, { "5%+", "Up" }, { "5%-", "Down" }, { "hyprshutdown", "Log out" }, { "chvt", "Switch to a text console" },
        { "lock", "Lock screen" }, { "spotlight", "Spotlight" }, { "switcher", "Switch apps" } };
    guint i;
    char *base, *sp;
    if (strstr(cmd, "playerctl")) {
        if (strstr(cmd, "play-pause")) return g_strdup("Play or pause");
        if (strstr(cmd, "next")) return g_strdup("Next track");
        if (strstr(cmd, "previous")) return g_strdup("Previous track");
    }
    if (strstr(cmd, "wpctl set-volume")) return g_strdup(strstr(cmd, "%+") ? "Volume up" : "Volume down");
    if (strstr(cmd, "brightnessctl")) return g_strdup(strstr(cmd, "%+") ? "Brightness up" : "Brightness down");
    for (i = 0; i < G_N_ELEMENTS(known); i++) if (known[i].words && strstr(cmd, known[i].has)) return g_strdup(known[i].words);
    while (*cmd == ' ') cmd++;
    if (g_str_has_prefix(cmd, "sh ") || g_str_has_prefix(cmd, "sudo -n ")) cmd = strchr(cmd, ' ') + 1;
    base = g_strdup(cmd);
    if ((sp = strchr(base, ' '))) *sp = 0;
    sp = strrchr(base, '/');
    {
        char *name = g_strdup(sp ? sp + 1 : base), *out;
        for (sp = name; *sp; sp++) if (*sp == '-' || *sp == '_') *sp = ' ';
        if (g_str_has_suffix(name, ".sh")) name[strlen(name) - 3] = 0;
        out = g_strdup_printf("Open %s", name);
        if (strchr(base, '/') || g_str_has_suffix(base, ".sh")) { g_free(out); name[0] = g_ascii_toupper(name[0]); out = g_strdup(name); }
        g_free(name);
        g_free(base);
        return out;
    }
}

static void collect(void) {
    JsonNode *n = hypr_json("j/binds");
    guint i;
    g_ptr_array_set_size(entries, 0);
    read_commands();
    for (i = 0; n && JSON_NODE_HOLDS_ARRAY(n) && i < json_array_get_length(json_node_get_array(n)); i++) {
        JsonObject *b = json_array_get_object_element(json_node_get_array(n), i);
        const char *key = json_object_get_string_member_with_default(b, "key", "");
        const char *desc = json_object_get_string_member_with_default(b, "description", "");
        const char *disp = json_object_get_string_member_with_default(b, "dispatcher", "");
        gint64 mods = json_object_get_int_member_with_default(b, "modmask", 0);
        int section;
        char *keys;
        if (!*key || (json_object_get_boolean_member_with_default(b, "release", FALSE) && !*desc)) continue;
        if (strlen(key) == 1 && g_ascii_isdigit(key[0]) && !*desc) {
            keys = combo(mods, "1 \xe2\x80\xa6 0");
        } else if (g_str_has_prefix(key, "mouse_")) keys = combo(mods, "Scroll");
        else keys = combo(mods, key);
        if (*desc) {
            section = g_str_has_prefix(key, "XF86") || !strcmp(key, "Caps_Lock") || (!mods && !strcmp(key, "PRINT")) ? S_KEYS : S_SHELL;
            add(section, keys, desc);
        } else {
            const char *what = derive(disp, key, mods, &section);
            char *said = NULL;
            if (section == S_OTHER) {                 /* name the command from hyprland.lua when we can */
                GString *c = g_string_new(NULL);
                char *nk;
                const char *cmd;
                if (mods & 64) g_string_append(c, "SUPER+");
                if (mods & 4) g_string_append(c, "CTRL+");
                if (mods & 8) g_string_append(c, "ALT+");
                if (mods & 1) g_string_append(c, "SHIFT+");
                g_string_append(c, key);
                nk = norm(c->str);
                if ((cmd = g_hash_table_lookup(commands, nk))) { said = say(cmd); what = said; }
                else if (!g_strcmp0(disp, "exec") && *(cmd = json_object_get_string_member_with_default(b, "arg", "")))
                    { said = say(cmd); what = said; }   /* hyprland.conf binds carry their command */
                g_free(nk);
                g_string_free(c, TRUE);
            }
            if (g_str_has_prefix(key, "XF86") && section == S_OTHER) section = S_KEYS;
            add(section, keys, what);
            g_free(said);
        }
        g_free(keys);
    }
    if (n) json_node_unref(n);
}

/* one key cap per key name; alternatives separated by "or" */
static double caps(cairo_t *cr, const char *keys, double x, double y, int draw_it) {
    char **alts = g_strsplit(keys, "\x1e", -1);
    int a, i;
    double x0 = x;
    for (a = 0; alts[a]; a++) {
        char **k = g_strsplit(alts[a], "\x1f", -1);
        if (a) { if (draw_it) text(cr, "or", x + 2, y + 3, 10.5, 500, 0.45, 0, 0); x += 20; }
        for (i = 0; k[i]; i++) {
            PangoLayout *l = pango_cairo_create_layout(cr);
            PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
            int tw, th;
            pango_font_description_set_absolute_size(f, 11 * PANGO_SCALE);
            pango_font_description_set_weight(f, 600);
            pango_layout_set_font_description(l, f);
            pango_layout_set_text(l, k[i], -1);
            pango_layout_get_pixel_size(l, &tw, &th);
            if (draw_it) {
                rrect(cr, x, y, tw + 12, 19, 5);
                cairo_set_source_rgba(cr, 1, 1, 1, 0.14);
                cairo_fill_preserve(cr);
                cairo_set_source_rgba(cr, 1, 1, 1, 0.18);
                cairo_set_line_width(cr, 1);
                cairo_stroke(cr);
                text(cr, k[i], x + 6, y + 2.5, 11, 600, 0.95, 0, 0);
            }
            x += tw + 16;
            pango_font_description_free(f);
            g_object_unref(l);
        }
        g_strfreev(k);
    }
    g_strfreev(alts);
    return x - x0;
}

static gboolean draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    int W = gtk_widget_get_allocated_width(w), H = gtk_widget_get_allocated_height(w), s, col = 0;
    double px = (W - panel_w) / 2, py = (H - panel_h) / 2, x, y;
    guint i;
    (void)u;
    cairo_set_source_rgba(cr, 0, 0, 0, 0.3);
    cairo_paint(cr);
    glass(cr, px, py, panel_w, panel_h, 22, 0.66);
    text(cr, "Keyboard Shortcuts", px + 26, py + 18, 18, 700, 0.97, 0, 0);
    text(cr, "Press any key to close", px + panel_w - 26, py + 23, 11.5, 500, 0.5, 0, 2);
    x = px + 26; y = py + 60;
    for (s = 0; s < S_N; s++) {
        int any = 0;
        for (i = 0; i < entries->len; i++) if (((Entry *)entries->pdata[i])->section == s) any = 1;
        if (!any) continue;
        if (y + HEAD_H + ROW_H > py + panel_h - 16) { col++; x = px + 26 + col * (COL_W + 20); y = py + 60; }
        text(cr, section_name[s], x, y + 8, 12, 700, 0.6, 0, 0);
        y += HEAD_H;
        for (i = 0; i < entries->len; i++) {
            Entry *e = entries->pdata[i];
            if (e->section != s) continue;
            if (y + ROW_H > py + panel_h - 16) { col++; x = px + 26 + col * (COL_W + 20); y = py + 60; }
            text(cr, e->what, x, y + 3, 12.5, 500, 0.92, 170, 0);
            caps(cr, e->keys, x + 178, y, 1);
            y += ROW_H;
        }
        y += 8;
    }
    return FALSE;
}

static void keys_close(void) {
    if (!win) return;
    gtk_widget_destroy(win);
    win = area = NULL;
    g_ptr_array_set_size(entries, 0);
    trim_later();
}

static gboolean any_key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    (void)w; (void)u;
    if (e->is_modifier && e->keyval != GDK_KEY_Super_L && e->keyval != GDK_KEY_Super_R) return TRUE;
    keys_close();
    return TRUE;
}

static gboolean click(GtkWidget *w, GdkEvent *e, gpointer u) { (void)w; (void)e; (void)u; keys_close(); return TRUE; }

/* how many columns the sheet needs at this height, laid out exactly as draw() does */
static int columns_for(double h) {
    int s, col = 0;
    double y = 60;
    guint i;
    for (s = 0; s < S_N; s++) {
        int any = 0;
        for (i = 0; i < entries->len; i++) if (((Entry *)entries->pdata[i])->section == s) any = 1;
        if (!any) continue;
        if (y + HEAD_H + ROW_H > h - 16) { col++; y = 60; }
        y += HEAD_H;
        for (i = 0; i < entries->len; i++) {
            if (((Entry *)entries->pdata[i])->section != s) continue;
            if (y + ROW_H > h - 16) { col++; y = 60; }
            y += ROW_H;
        }
        y += 8;
    }
    return col + 1;
}

void keys_toggle(void) {
    int i, cols;
    GdkRectangle g;
    if (win) { keys_close(); return; }
    if (!entries) entries = g_ptr_array_new_with_free_func(entry_free);
    panel_close();
    collect();
    gdk_monitor_get_geometry(gdk_display_get_monitor(gdk_display_get_default(), 0), &g);
    {   /* the fewest columns that fit the screen, then the shortest panel for that many */
        double avail = MIN(g.height - 80, 820);
        cols = MIN(3, MAX(1, columns_for(avail)));
        if (g.width < cols * (COL_W + 20) + 60) cols = MAX(1, (int)((g.width - 60) / (COL_W + 20)));
        for (panel_h = 200; panel_h < avail && columns_for(panel_h) > cols; panel_h += ROW_H / 3) {}
        panel_w = cols * COL_W + (cols - 1) * 20 + 52;
    }
    win = layer_window("glassd-keys", NULL, GTK_LAYER_SHELL_LAYER_OVERLAY);
    for (i = 0; i < 4; i++) gtk_layer_set_anchor(GTK_WINDOW(win), i, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), -1);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    area = gtk_drawing_area_new();
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(draw), NULL);
    g_signal_connect(area, "button-press-event", G_CALLBACK(click), NULL);
    g_signal_connect(win, "key-press-event", G_CALLBACK(any_key), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    gtk_widget_show_all(win);
}
