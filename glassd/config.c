/* One flat JSON file of settings, plus the code that applies them to Waybar and Hyprland. */
#include "common.h"
#include <glib/gstdio.h>

static JsonObject *root;

static char *path_of(const char *rel) { return g_build_filename(g_get_home_dir(), ".config/macshell", rel, NULL); }

static JsonObject *obj(void) {
    if (!root) {
        JsonNode *n = load_json(".config/macshell/glassd.json");
        root = n && JSON_NODE_HOLDS_OBJECT(n) ? json_object_ref(json_node_get_object(n)) : json_object_new();
        if (n) json_node_unref(n);
    }
    return root;
}

static void save(void) {
    JsonNode *n = json_node_new(JSON_NODE_OBJECT);
    char *p = path_of("glassd.json"), *s;
    json_node_set_object(n, obj());
    s = json_to_string(n, TRUE);
    g_file_set_contents(p, s, -1, NULL);
    g_free(s);
    g_free(p);
    json_node_unref(n);
}

double cfg_num(const char *k, double def) { return json_object_has_member(obj(), k) ? json_object_get_double_member(obj(), k) : def; }
int cfg_bool(const char *k, int def) { return json_object_has_member(obj(), k) ? json_object_get_boolean_member(obj(), k) : def; }
const char *cfg_str(const char *k, const char *def) { return json_object_has_member(obj(), k) ? json_object_get_string_member(obj(), k) : def; }
void cfg_set_num(const char *k, double v) { json_object_set_double_member(obj(), k, v); save(); }
void cfg_set_bool(const char *k, int v) { json_object_set_boolean_member(obj(), k, v); save(); }
void cfg_set_str(const char *k, const char *v) { json_object_set_string_member(obj(), k, v); save(); }

void accent(double *r, double *g, double *b) {
    GdkRGBA c;
    if (!gdk_rgba_parse(&c, cfg_str("accent", "#0a84ff"))) gdk_rgba_parse(&c, "#0a84ff");
    *r = c.red; *g = c.green; *b = c.blue;
}

void apply_css(void) {
    static GtkCssProvider *p;
    const char *a = cfg_str("accent", "#0a84ff");
    GdkRGBA c;
    char *css;
    if (!gdk_rgba_parse(&c, a)) a = "#0a84ff";
    if (!p) {
        p = gtk_css_provider_new();
        gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(p), 800);
    }
    css = g_strdup_printf(
        ".glass, .glass * { font-family: 'Open Runde', sans-serif; color: rgba(255,255,255,0.95); text-shadow: none; -gtk-icon-shadow: none; }\n"
        ".glass { font-size: 13px; }\n"
        ".glass list, .glass viewport, .glass scrolledwindow, .glass stack, .glass box { background: transparent; }\n"
        ".glass row { padding: 5px 9px; border-radius: 9px; background: transparent; outline: none; }\n"
        ".glass row:hover { background: rgba(255,255,255,0.12); }\n"
        ".glass .dim { color: rgba(255,255,255,0.55); font-size: 11px; }\n"
        ".glass .head { font-weight: 700; font-size: 13px; }\n"
        ".glass .title { font-weight: 700; font-size: 19px; }\n"
        ".glass .card { background: rgba(255,255,255,0.07); border: 1px solid rgba(255,255,255,0.10); border-radius: 12px; padding: 3px; }\n"
        ".glass .card row:hover { background: transparent; }\n"
        ".glass button { background: rgba(255,255,255,0.12); border: 1px solid rgba(255,255,255,0.12); border-radius: 8px; padding: 3px 12px; box-shadow: none; }\n"
        ".glass button:hover { background: rgba(255,255,255,0.22); }\n"
        ".glass button.flat { background: transparent; border: none; }\n"
        ".glass button.flat:hover { background: rgba(255,255,255,0.12); }\n"
        ".glass switch { min-width: 36px; min-height: 20px; border-radius: 11px; background: rgba(255,255,255,0.20); border: none; font-size: 1px; }\n"
        ".glass switch:checked { background: %s; }\n"
        ".glass switch slider { min-width: 18px; min-height: 18px; margin: 1px; border-radius: 10px; background: white; border: none; box-shadow: 0 1px 3px rgba(0,0,0,0.35); }\n"
        ".glass switch, .glass switch * { color: transparent; -gtk-icon-shadow: none; }\n"
        ".glass switch image { -gtk-icon-transform: scale(0); }\n"
        ".glass scale trough { min-height: 5px; border-radius: 3px; background: rgba(255,255,255,0.20); border: none; }\n"
        ".glass scale highlight { border-radius: 3px; background: %s; border: none; }\n"
        ".glass scale slider { min-width: 17px; min-height: 17px; margin: -7px; border-radius: 9px; background: white; border: none; box-shadow: 0 1px 4px rgba(0,0,0,0.35); }\n"
        ".glass entry { background: rgba(0,0,0,0.25); border: 1px solid rgba(255,255,255,0.16); border-radius: 8px; padding: 3px 8px; box-shadow: none; caret-color: white; }\n"
        ".glass separator { background: rgba(255,255,255,0.14); min-height: 1px; min-width: 1px; }\n"
        ".glass .sidebar { background: rgba(255,255,255,0.05); }\n"
        ".glass .sidebar row:selected { background: %s; }\n"
        ".glass flowboxchild { padding: 3px; border-radius: 10px; }\n"
        ".glass flowboxchild:hover { background: %s; }\n"
        "menu.glassmenu, .glassmenu { background: rgba(28,32,44,0.86); border: 1px solid rgba(255,255,255,0.16); border-radius: 10px; padding: 5px; }\n"
        "menu.glassmenu menuitem { padding: 4px 12px; border-radius: 6px; color: rgba(255,255,255,0.95); font-family: 'Open Runde', sans-serif; font-size: 13px; }\n"
        "menu.glassmenu menuitem:hover { background: %s; }\n"
        "menu.glassmenu menuitem radio { color: white; }\n", a, a, a, a, a);
    gtk_css_provider_load_from_data(p, css, -1, NULL);
    g_free(css);
}

/* Waybar: formats live in config.jsonc, colours in user.css */
void apply_bar(void) {
    char *cp = path_of("waybar/config.jsonc"), *up = path_of("waybar/user.css"), *data = NULL, *body, *out, *fmt, *css;
    GdkRGBA c;
    JsonNode *n;
    double t = cfg_num("bar.tint", 0.22);
    css = g_strdup_printf("/* written by glassd Settings */\n@define-color bar_bg rgba(18, 34, 70, %.2f);\n@define-color accent %s;\n",
                          t, gdk_rgba_parse(&c, cfg_str("accent", "#0a84ff")) ? cfg_str("accent", "#0a84ff") : "#0a84ff");
    g_file_set_contents(up, css, -1, NULL);
    g_free(css);
    if (g_file_get_contents(cp, &data, NULL, NULL) && (body = strchr(data, '{')) && (n = json_from_string(body, NULL))) {
        JsonObject *o = json_node_get_object(n);
        JsonObject *clock = json_object_get_object_member(o, "clock"), *bat = json_object_get_object_member(o, "battery");
        fmt = g_strdup_printf("{:%s%s%s}", cfg_bool("bar.date", 1) ? "%a %e %b  " : "",
                              cfg_bool("bar.clock24", 1) ? "%H:%M" : "%I:%M", cfg_bool("bar.seconds", 0) ? ":%S" : "");
        if (clock) {
            json_object_set_string_member(clock, "format", fmt);
            json_object_set_int_member(clock, "interval", cfg_bool("bar.seconds", 0) ? 1 : 60);
        }
        if (bat) json_object_set_string_member(bat, "format", cfg_bool("bar.percent", 1) ? "{capacity}%" : " ");
        g_free(fmt);
        out = json_to_string(n, TRUE);
        css = g_strconcat("// Menu bar. Rewritten by glassd Settings when you change menu bar options.\n", out, "\n", NULL);
        g_file_set_contents(cp, css, -1, NULL);
        g_free(css);
        g_free(out);
        json_node_unref(n);
    }
    run("pkill -SIGUSR2 -x waybar");
    g_free(data);
    g_free(cp);
    g_free(up);
}

static void apply_hypr_classic(void);

void apply_hypr(void) {
    char *p;
    if (!hypr_is_lua()) { apply_hypr_classic(); return; }
    p = path_of("hypr/user.lua");
    char sens[G_ASCII_DTOSTR_BUF_SIZE], scroll[G_ASCII_DTOSTR_BUF_SIZE];
    GString *s = g_string_new("-- written by glassd Settings; loaded after glass.lua\n");
    g_ascii_formatd(sens, sizeof sens, "%.2f", cfg_num("input.sensitivity", 0));
    g_ascii_formatd(scroll, sizeof scroll, "%.2f", cfg_num("input.scroll", 1.0));
    if (cfg_bool("glass.liquid", 1)) {                 /* acrylic lens, scaled by Liquid Glass strength */
        double k = CLAMP(cfg_num("glass.strength", 0.6), 0, 1);
        char cl[G_ASCII_DTOSTR_BUF_SIZE], ab[G_ASCII_DTOSTR_BUF_SIZE], vb[G_ASCII_DTOSTR_BUF_SIZE];
        g_ascii_formatd(cl, sizeof cl, "%.3f", 0.04 + 0.22 * k);
        g_ascii_formatd(ab, sizeof ab, "%.3f", 0.01 + 0.07 * k);
        g_ascii_formatd(vb, sizeof vb, "%.3f", 0.30 + 0.45 * k);
        g_string_append_printf(s,
            "hl.config({ decoration = { blur = { size = %d, variant = 8, vibrancy = %s,\n"
            "    acrylic = { refraction = %d, bulb = %d, clarity = %s, aberration = %s } } } })\n",
            (int)cfg_num("glass.blur", 6), vb, (int)(8 + 40 * k), (int)(10 + 30 * k), cl, ab);
    } else
        g_string_append_printf(s, "hl.config({ decoration = { blur = { size = %d, variant = 0 } } })\n", (int)cfg_num("glass.blur", 6));
    g_string_append_printf(s,
        "hl.config({ input = { repeat_rate = %d, repeat_delay = %d, sensitivity = %s,\n"
        "    touchpad = { natural_scroll = %s, tap_to_click = %s, disable_while_typing = %s, scroll_factor = %s } } })\n",
        (int)cfg_num("input.rate", 25), (int)cfg_num("input.delay", 600), sens,
        cfg_bool("input.natural", 0) ? "true" : "false", cfg_bool("input.tap", 1) ? "true" : "false",
        cfg_bool("input.dwt", 1) ? "true" : "false", scroll);
    if (*cfg_str("input.layouts", "")) {               /* only once input sources were set in Settings */
        const char *l = cfg_str("input.layouts", "us");
        g_string_append_printf(s, "hl.config({ input = { kb_layout = \"%s\", kb_options = \"%s\" } })\n",
                               l, strchr(l, ',') ? "grp:alt_shift_toggle" : "");
    }
    g_file_set_contents(p, s->str, -1, NULL);
    g_string_free(s, TRUE);
    g_free(p);
    run("hyprctl reload");
}

/* hyprland.conf setups: the same settings in Hyprland's classic syntax (no acrylic blur there) */
static void apply_hypr_classic(void) {
    char *p = path_of("hypr/user.conf");
    char sens[G_ASCII_DTOSTR_BUF_SIZE], scroll[G_ASCII_DTOSTR_BUF_SIZE];
    GString *s = g_string_new("# written by glassd Settings; sourced after glass.conf\n");
    g_ascii_formatd(sens, sizeof sens, "%.2f", cfg_num("input.sensitivity", 0));
    g_ascii_formatd(scroll, sizeof scroll, "%.2f", cfg_num("input.scroll", 1.0));
    g_string_append_printf(s, "decoration:blur:size = %d\n", (int)cfg_num("glass.blur", 6));
    g_string_append_printf(s,
        "input:repeat_rate = %d\ninput:repeat_delay = %d\ninput:sensitivity = %s\n"
        "input:touchpad:natural_scroll = %s\ninput:touchpad:tap-to-click = %s\n"
        "input:touchpad:disable_while_typing = %s\ninput:touchpad:scroll_factor = %s\n",
        (int)cfg_num("input.rate", 25), (int)cfg_num("input.delay", 600), sens,
        cfg_bool("input.natural", 0) ? "true" : "false", cfg_bool("input.tap", 1) ? "true" : "false",
        cfg_bool("input.dwt", 1) ? "true" : "false", scroll);
    if (*cfg_str("input.layouts", "")) {
        const char *l = cfg_str("input.layouts", "us");
        g_string_append_printf(s, "input:kb_layout = %s\ninput:kb_options = %s\n", l, strchr(l, ',') ? "grp:alt_shift_toggle" : "");
    }
    g_file_set_contents(p, s->str, -1, NULL);
    g_string_free(s, TRUE);
    g_free(p);
    run("hyprctl reload");
}
