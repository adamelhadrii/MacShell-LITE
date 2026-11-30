/* glassd: dock, desktop widgets, control centre, notifications and app grid in one process.
 * The look follows MacShell (MIT, (c) 2026 Rickky); MacShell's own settings files are read when present. */
#include "common.h"

/* first run: carry over the keyboard and trackpad settings MacShell was applying for you */
static void seed(void) {
    static const struct { const char *from, *to; int kind; } map[] = {
        { "kbRepeatRate", "input.rate", 0 }, { "kbRepeatDelay", "input.delay", 0 }, { "mouseSens", "input.sensitivity", 0 },
        { "tpScroll", "input.scroll", 0 }, { "tpNatural", "input.natural", 1 }, { "tpTap", "input.tap", 1 }, { "tpDwt", "input.dwt", 1 } };
    JsonNode *n;
    guint i;
    if (cfg_bool("seeded", 0)) return;
    n = load_json(".config/macbar/settings.json");
    if (n && JSON_NODE_HOLDS_OBJECT(n)) {
        JsonObject *o = json_node_get_object(n);
        for (i = 0; i < G_N_ELEMENTS(map); i++) {
            if (!json_object_has_member(o, map[i].from)) continue;
            if (map[i].kind) cfg_set_bool(map[i].to, json_object_get_boolean_member(o, map[i].from));
            else cfg_set_num(map[i].to, json_object_get_double_member(o, map[i].from));
        }
        apply_hypr();
    }
    if (n) json_node_unref(n);
    cfg_set_bool("seeded", 1);
}

static int command_line(GApplication *app, GApplicationCommandLine *cl, gpointer d) {
    static int started;
    int argc;
    char **argv = g_application_command_line_get_arguments(cl, &argc);
    (void)d;
    if (!started) {
        started = 1;
        g_application_hold(app);
        seed();
        apply_css();
        notify_init();
        dock_init();
        widgets_init();
    }
    if (argc > 1) {
        if (!strcmp(argv[1], "cc")) cc_toggle();
        else if (!strcmp(argv[1], "spotlight")) spot_toggle();
        else if (!strcmp(argv[1], "wifi")) net_menu_toggle(0);
        else if (!strcmp(argv[1], "bluetooth")) net_menu_toggle(1);
        else if (!strcmp(argv[1], "settings")) settings_open(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "about")) about_open();
        else if (!strcmp(argv[1], "dnd")) notify_dnd_set(!notify_dnd_get());
        else if (!strcmp(argv[1], "quit")) g_application_quit(app);
    }
    g_strfreev(argv);
    return 0;
}

int main(int argc, char **argv) {
    GtkApplication *app = gtk_application_new("io.github.glassd", G_APPLICATION_HANDLES_COMMAND_LINE);
    int status;
    g_signal_connect(app, "command-line", G_CALLBACK(command_line), NULL);
    status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
