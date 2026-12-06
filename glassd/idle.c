/* Turn the display off when inactive, and lock after it, as in macOS's Lock Screen settings.
 *   idle.battery / idle.ac   minutes before the display turns off on battery / on the power adapter (0: never)
 *   idle.lock                seconds after the display turns off before a password is needed (-1: never)
 * hypridle does the waiting (it is already running for lock-before-sleep); this writes its config when one of the
 * settings changes and restarts it. Its timers call back `glassd idle display|lock battery|ac`, which act only when
 * the power source matches. Nothing is rewritten until you change a setting. */
#include "common.h"

static int on_ac(void) {
    GDir *d = g_dir_open("/sys/class/power_supply", 0, NULL);
    const char *e;
    int ac = 0, any = 0;
    while (d && (e = g_dir_read_name(d))) {
        char *tp = g_strdup_printf("/sys/class/power_supply/%s/type", e), *op = g_strdup_printf("/sys/class/power_supply/%s/online", e), *t = NULL, *o = NULL;
        if (g_file_get_contents(tp, &t, NULL, NULL) && g_str_has_prefix(t, "Mains")) {
            any = 1;
            if (g_file_get_contents(op, &o, NULL, NULL) && *o == '1') ac = 1;
        }
        g_free(t); g_free(o); g_free(tp); g_free(op);
    }
    if (d) g_dir_close(d);
    return ac || !any;                     /* a desktop with no battery counts as plugged in */
}

void idle_apply(void) {
    char *p = g_build_filename(g_get_home_dir(), ".config/macshell/hypr/hypridle.conf", NULL);
    int bat = (int)cfg_num("idle.battery", 0), ac = (int)cfg_num("idle.ac", 0), lock = (int)cfg_num("idle.lock", -1), i;
    GString *s = g_string_new("# Written by glassd Settings > Lock Screen. Lock with hyprlock before the machine sleeps.\n"
                              "general {\n"
                              "    lock_cmd = ~/.config/macshell/hypr/shell.sh lock\n"
                              "    before_sleep_cmd = loginctl lock-session\n"
                              "    after_sleep_cmd = hyprctl dispatch 'hl.dsp.dpms({ action = \"on\" })'\n"
                              "    inhibit_sleep = 3\n"
                              "}\n");
    for (i = 0; i < 2; i++) {
        int mins = i ? ac : bat;
        const char *src = i ? "ac" : "battery";
        if (mins <= 0) continue;
        g_string_append_printf(s, "\nlistener {\n    timeout = %d\n    on-timeout = glassd idle display %s\n"
                                  "    on-resume = hyprctl dispatch 'hl.dsp.dpms({ action = \"on\" })'\n}\n", mins * 60, src);
        if (lock >= 0)
            g_string_append_printf(s, "\nlistener {\n    timeout = %d\n    on-timeout = glassd idle lock %s\n}\n", mins * 60 + MAX(lock, 1), src);
    }
    g_file_set_contents(p, s->str, -1, NULL);
    g_string_free(s, TRUE);
    g_free(p);
    run("pkill -u \"$(id -u)\" -x hypridle; command -v hypridle >/dev/null && setsid -f hypridle -c \"$HOME/.config/macshell/hypr/hypridle.conf\" >/dev/null 2>&1");
}

/* from hypridle's timers */
void idle_command(int argc, char **argv) {
    int want_ac;
    if (argc < 2) return;
    want_ac = !strcmp(argv[1], "ac");
    if (on_ac() != want_ac) return;        /* the other power source's timer */
    if (!strcmp(argv[0], "display")) hypr_dispatch("hl.dsp.dpms({ action = \"off\" })");
    else if (!strcmp(argv[0], "lock")) run("loginctl lock-session");
}
