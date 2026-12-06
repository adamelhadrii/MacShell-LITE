/* The app menu: click the app's name in the menu bar (`glassd appmenu`).
 * Hide, Hide Others, Show All, Quit and Force Quit act on every window of the focused app, as on macOS.
 * With nothing focused it is the Finder-like desktop menu. Built only when clicked. */
#include "common.h"
#include <signal.h>
#include <unistd.h>

enum { A_PIN = 50, A_NEW = 1, A_HIDE, A_HIDE_OTHERS, A_SHOW_ALL, A_QUIT, A_FORCE, A_DESKTOP, A_MISSION, A_WALL, A_SETTINGS, A_KEYS, A_ABOUT };

static char *cls_now;
static int pinned_now, floating_now;

static void focus_addr(const char *addr) {
    char *s = g_strdup_printf("hl.dsp.focus({ window = 'address:%s' })", addr);
    hypr_dispatch(s);
    g_free(s);
}

static GDesktopAppInfo *app_for(const char *cls) {
    char *f = g_strdup_printf("%s.desktop", cls), *low = g_ascii_strdown(f, -1);
    GDesktopAppInfo *a = g_desktop_app_info_new(f);
    if (!a) a = g_desktop_app_info_new(low);
    g_free(f); g_free(low);
    return a;
}

/* every mapped window, with a test: mine (same class) or not; on normal desktops only */
typedef void (*Each)(JsonObject *c, const char *addr, gpointer u);
static void each(int mine, Each fn, gpointer u) {
    JsonNode *n = hypr_json("j/clients");
    guint i;
    for (i = 0; n && JSON_NODE_HOLDS_ARRAY(n) && i < json_array_get_length(json_node_get_array(n)); i++) {
        JsonObject *c = json_array_get_object_element(json_node_get_array(n), i);
        JsonObject *w = json_object_get_object_member(c, "workspace");
        int same = !g_ascii_strcasecmp(json_object_get_string_member_with_default(c, "class", ""), cls_now ? cls_now : "");
        if (mine >= 0 && same != mine) continue;
        if (mine >= 0 && w && json_object_get_int_member_with_default(w, "id", 1) <= 0) continue;   /* already hidden */
        fn(c, json_object_get_string_member_with_default(c, "address", ""), u);
    }
    if (n) json_node_unref(n);
}

static void hide_one(JsonObject *c, const char *addr, gpointer u) {
    (void)c; (void)u;
    focus_addr(addr);
    hypr_dispatch("hl.dsp.window.move({ workspace = 'special:minimized', follow = false })");
}

static void close_one(JsonObject *c, const char *addr, gpointer u) { (void)c; (void)u; focus_addr(addr); hypr_dispatch("hl.dsp.window.close()"); }

static void kill_one(JsonObject *c, const char *addr, gpointer u) {
    gint64 pid = json_object_get_int_member_with_default(c, "pid", 0);
    (void)addr; (void)u;
    if (pid > 1 && pid != getpid()) kill((pid_t)pid, SIGKILL);
}

static void show_one(JsonObject *c, const char *addr, gpointer ws) {
    JsonObject *w = json_object_get_object_member(c, "workspace");
    char *s;
    if (!w || g_strcmp0(json_object_get_string_member_with_default(w, "name", ""), "special:minimized")) return;
    s = g_strdup_printf("hl.dsp.window.move({ workspace = %" G_GINT64_FORMAT " })", *(gint64 *)ws);
    focus_addr(addr);
    hypr_dispatch(s);
    g_free(s);
}

static void picked(int id, gpointer u) {
    (void)u;
    switch (id) {
    case A_NEW: {
        GDesktopAppInfo *a = app_for(cls_now);
        if (a) { g_app_info_launch(G_APP_INFO(a), NULL, NULL, NULL); g_object_unref(a); }
        break;
    }
    case A_HIDE: each(1, hide_one, NULL); break;
    case A_HIDE_OTHERS: {
        JsonNode *aw = hypr_json("j/activewindow");
        char *keep = aw && JSON_NODE_HOLDS_OBJECT(aw) ? g_strdup(json_object_get_string_member_with_default(json_node_get_object(aw), "address", "")) : NULL;
        each(0, hide_one, NULL);
        if (keep) focus_addr(keep);
        g_free(keep);
        if (aw) json_node_unref(aw);
        break;
    }
    case A_SHOW_ALL: {
        JsonNode *aw = hypr_json("j/activeworkspace");
        gint64 ws = aw && JSON_NODE_HOLDS_OBJECT(aw) ? json_object_get_int_member(json_node_get_object(aw), "id") : 1;
        each(-1, show_one, &ws);
        if (aw) json_node_unref(aw);
        break;
    }
    case A_QUIT: each(1, close_one, NULL); break;
    case A_PIN:                                     /* only floating windows can be pinned: float it first */
        if (!pinned_now && !floating_now) hypr_dispatch("hl.dsp.window.float({ action = \"toggle\" })");
        hypr_dispatch("hl.dsp.window.pin()");
        break;
    case A_FORCE: each(1, kill_one, NULL); break;
    case A_DESKTOP: desktop_toggle(); break;
    case A_MISSION: overview_toggle(NULL); break;
    case A_WALL: run("~/.local/bin/mshellpaper toggle"); break;
    case A_SETTINGS: settings_open(NULL); break;
    case A_KEYS: keys_toggle(); break;
    case A_ABOUT: run("glassd about"); break;
    }
}

void appmenu_open(void) {
    JsonNode *aw = hypr_json("j/activewindow");
    const char *cls = aw && JSON_NODE_HOLDS_OBJECT(aw) ? json_object_get_string_member_with_default(json_node_get_object(aw), "class", "") : "";
    g_free(cls_now);
    cls_now = g_strdup(cls);
    if (!*cls) {
        static const MenuItem desk[] = {
            { "Desktop", 0, MENU_HEAD, NULL }, { "Show Desktop", A_DESKTOP, 0, "\xe2\x8c\x98\xe2\x8c\x83" "D" },
            { "Mission Control", A_MISSION, 0, "\xe2\x8c\x98Tab" }, { NULL, 0, MENU_SEP, NULL },
            { "Change Wallpaper\xe2\x80\xa6", A_WALL, 0, "\xe2\x8c\x83\xe2\x8c\xa5W" }, { "System Settings\xe2\x80\xa6", A_SETTINGS, 0, NULL },
            { "Keyboard Shortcuts", A_KEYS, 0, "\xe2\x8c\x98/" } };
        menu_popup_at_pointer(desk, G_N_ELEMENTS(desk), picked, NULL, NULL);
    } else {
        GDesktopAppInfo *a = app_for(cls);
        const char *name = a ? g_app_info_get_name(G_APP_INFO(a)) : cls;
        char *hide = g_strdup_printf("Hide %s", name), *quit = g_strdup_printf("Quit %s", name), *force = g_strdup_printf("Force Quit %s", name);
        pinned_now = json_object_get_boolean_member_with_default(json_node_get_object(aw), "pinned", FALSE);
        floating_now = json_object_get_boolean_member_with_default(json_node_get_object(aw), "floating", FALSE);
        MenuItem items[] = {
            { name, 0, MENU_HEAD, NULL }, { "New Window", A_NEW, a ? 0 : MENU_OFF, NULL }, { NULL, 0, MENU_SEP, NULL },
            { hide, A_HIDE, 0, NULL }, { "Hide Others", A_HIDE_OTHERS, 0, NULL }, { "Show All", A_SHOW_ALL, 0, NULL },
            { NULL, 0, MENU_SEP, NULL }, { "Keep on Top of All Desktops", A_PIN, pinned_now ? MENU_CHECK : 0, NULL },
            { NULL, 0, MENU_SEP, NULL }, { quit, A_QUIT, 0, "\xe2\x8c\x98Q" }, { force, A_FORCE, 0, NULL } };
        menu_popup_at_pointer(items, G_N_ELEMENTS(items), picked, NULL, NULL);
        g_free(hide); g_free(quit); g_free(force);
        if (a) g_object_unref(a);
    }
    if (aw) json_node_unref(aw);
}
