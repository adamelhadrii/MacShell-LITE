/* glassd: dock, desktop widgets, control centre, notifications and Spotlight in one process.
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
        desk_init();
        spot_init();
        wall_init();
        power_init();
        corners_init();
        nightshift_init();
        focus_init();
        input_init();
        privacy_init();
        screentime_init();
    }
    if (argc > 1) {
        if (!strcmp(argv[1], "cc")) cc_toggle();
        else if (!strcmp(argv[1], "spotlight")) spot_toggle(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "volume") || !strcmp(argv[1], "brightness") || !strcmp(argv[1], "mic") || !strcmp(argv[1], "caps")) osd_command(argv[1], argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "switcher")) switcher_command(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "overview")) overview_toggle(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "shot")) shot_command(argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : NULL);
        else if (!strcmp(argv[1], "nc")) nc_toggle();
        else if (!strcmp(argv[1], "power")) power_command(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "desktop")) desktop_toggle();
        else if (!strcmp(argv[1], "desktopicons")) desk_command(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "minimize")) minfx_command(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "timer")) timer_command(argc - 2, argv + 2);
        else if (!strcmp(argv[1], "idle")) idle_command(argc - 2, argv + 2);
        else if (!strcmp(argv[1], "keys")) keys_toggle();
        else if (!strcmp(argv[1], "widgets") && argc > 2 && !strcmp(argv[2], "edit")) widgets_edit();
        else if (!strcmp(argv[1], "color")) { if (argc > 2 && !strcmp(argv[2], "recent")) color_recent(); else color_pick(); }
        else if (!strcmp(argv[1], "text")) text_grab();
        else if (!strcmp(argv[1], "privacy")) privacy_menu();
        else if (!strcmp(argv[1], "share")) share_wifi();
        else if (!strcmp(argv[1], "screentime")) { if (argc > 2 && !strcmp(argv[2], "clear")) screentime_clear(); else settings_open("screentime"); }
        else if (!strcmp(argv[1], "appmenu")) appmenu_open();
        else if (!strcmp(argv[1], "input")) input_menu();
        else if (!strcmp(argv[1], "sound")) sound_toggle("sound");
        else if (!strcmp(argv[1], "battery")) sound_toggle("battery");
        else if (!strcmp(argv[1], "wifi")) net_menu_toggle(0);
        else if (!strcmp(argv[1], "bluetooth")) net_menu_toggle(1);
        else if (!strcmp(argv[1], "settings")) settings_open(argc > 2 ? argv[2] : NULL);
        else if (!strcmp(argv[1], "about")) about_open();
        else if (!strcmp(argv[1], "widget") && argc > 3 && !strcmp(argv[2], "add"))      /* glassd widget add <type> [small|medium|large] [picture] */
            { widgets_add(argv[3], argc > 4 ? argv[4] : "small", argc > 5 ? argv[5] : NULL); settings_widgets_changed(); }
        else if (!strcmp(argv[1], "widget") && argc > 3 && !strcmp(argv[2], "remove"))   /* glassd widget remove <index> */
            { widgets_remove(atoi(argv[3])); settings_widgets_changed(); }
        else if (!strcmp(argv[1], "wall")) wall_command(argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : NULL);
        else if (!strcmp(argv[1], "accent")) wall_command("accent", argc > 2 ? argv[2] : NULL);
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
