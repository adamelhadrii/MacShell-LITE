/* Input sources: keyboard layouts, as in macOS's Keyboard settings and menu bar.
 *   input.layouts  "us,fr,ara" (empty: Hyprland's own setting is left alone)
 * With two or more, the menu bar shows the current one (click it for the list, Alt + Shift switches) and
 * glassd keeps $XDG_RUNTIME_DIR/glassd-layout up to date from Hyprland's activelayout event. */
#include "common.h"

const InputSource input_sources[] = {
    { "us", "English (US)", "US" }, { "gb", "English (UK)", "GB" }, { "fr", "French", "FR" }, { "ara", "Arabic", "AR" },
    { "ma", "Arabic (Morocco)", "MA" }, { "de", "German", "DE" }, { "es", "Spanish", "ES" }, { "latam", "Spanish (Latin American)", "LA" },
    { "it", "Italian", "IT" }, { "pt", "Portuguese", "PT" }, { "br", "Portuguese (Brazil)", "BR" }, { "nl", "Dutch", "NL" },
    { "be", "Belgian", "BE" }, { "ch", "German (Switzerland)", "CH" }, { "ca", "French (Canada)", "CA" }, { "pl", "Polish", "PL" },
    { "se", "Swedish", "SE" }, { "no", "Norwegian", "NO" }, { "dk", "Danish", "DK" }, { "tr", "Turkish", "TR" },
    { "ru", "Russian", "RU" }, { "ua", "Ukrainian", "UA" }, { "gr", "Greek", "GR" }, { "il", "Hebrew", "HE" },
    { "ir", "Persian", "FA" }, { "in", "Indian", "IN" }, { "jp", "Japanese", "JP" }, { "kr", "Korean", "KR" }, { "cn", "Chinese", "CN" },
    { NULL, NULL, NULL } };

const InputSource *input_source(const char *code) {
    int i;
    for (i = 0; input_sources[i].code; i++) if (!strcmp(input_sources[i].code, code)) return &input_sources[i];
    return NULL;
}

static char **layouts(void) {
    const char *v = cfg_str("input.layouts", "");
    return g_strsplit(*v ? v : "us", ",", -1);
}

/* write the menu bar's file: the short name when there is a choice, nothing otherwise */
static void show(const char *name) {
    char **l = layouts(), *f = g_build_filename(g_get_user_runtime_dir(), "glassd-layout", NULL);
    const char *shortname = "";
    int i;
    if (g_strv_length(l) > 1) {
        for (i = 0; l[i]; i++) { const InputSource *s = input_source(l[i]); if (s && name && !strcmp(s->name, name)) shortname = s->label; }
        if (!*shortname && l[0]) { const InputSource *s = input_source(l[0]); shortname = s ? s->label : "?"; }
        if (name && !*shortname) shortname = "?";
    }
    g_file_set_contents(f, shortname, -1, NULL);
    run("pkill -RTMIN+10 -x waybar");
    g_free(f);
    g_strfreev(l);
}

/* "activelayout>>keyboard name,French" from the Hyprland event socket */
void input_event(const char *line) {
    const char *comma = strrchr(line, ',');
    static char *last;
    if (!comma || !g_strcmp0(last, comma + 1)) return;
    g_free(last);
    last = g_strdup(comma + 1);
    show(last);
}

void input_init(void) {
    JsonNode *n = hypr_json("j/devices");
    const char *name = NULL;
    guint i;
    JsonArray *k = n && JSON_NODE_HOLDS_OBJECT(n) && json_object_has_member(json_node_get_object(n), "keyboards")
                 ? json_object_get_array_member(json_node_get_object(n), "keyboards") : NULL;
    for (i = 0; k && i < json_array_get_length(k); i++) {
        JsonObject *o = json_array_get_object_element(k, i);
        if (json_object_get_boolean_member_with_default(o, "main", FALSE)) name = json_object_get_string_member_with_default(o, "active_keymap", NULL);
    }
    show(name);
    if (n) json_node_unref(n);
}

static void picked(int id, gpointer u) {
    char *cmd;
    (void)u;
    if (id == 999) { settings_open("keyboard"); return; }
    cmd = g_strdup_printf("hyprctl switchxkblayout all %d", id - 1);
    run(cmd);
    g_free(cmd);
}

/* `glassd input`: the menu bar's list */
void input_menu(void) {
    char **l = layouts(), *cur = NULL;
    MenuItem m[40];
    int i, n = 0;
    {
        char *f = g_build_filename(g_get_user_runtime_dir(), "glassd-layout", NULL);
        g_file_get_contents(f, &cur, NULL, NULL);
        g_free(f);
    }
    for (i = 0; l[i] && n < 36; i++) {
        const InputSource *s = input_source(l[i]);
        m[n++] = (MenuItem){ s ? s->name : l[i], i + 1, s && cur && !strcmp(cur, s->label) ? MENU_CHECK : 0, s ? s->label : NULL };
    }
    m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
    m[n++] = (MenuItem){ "Switch with Alt + Shift", 0, MENU_OFF, NULL };
    m[n++] = (MenuItem){ "Keyboard Settings\xe2\x80\xa6", 999, 0, NULL };
    menu_popup_at_pointer(m, n, picked, NULL, NULL);
    g_free(cur);
    g_strfreev(l);
}
