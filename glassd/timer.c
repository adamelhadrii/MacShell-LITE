/* Timers and reminders: `glassd timer 5m [label]`, or type "timer 10m tea" / "remind me in 20 min to call mom"
 * into Spotlight. When one ends: a notification that stays until dismissed and the alarm sound.
 * They live in memory only (nothing runs between them: one GLib timeout each). */
#include "common.h"

typedef struct { guint id; gint64 end; char *label; } Timer;
static GList *timers;

/* "90", "90s", "5m", "5 min", "1h30", "1.5 hours", "2h 15m" → seconds; the rest of the text is the label */
int timer_parse(const char *q, int *secs, char **label) {
    const char *p = q;
    double total = 0;
    int got = 0;
    GString *rest = g_string_new(NULL);
    while (*p == ' ') p++;
    if (!g_ascii_strncasecmp(p, "timer", 5)) p += 5;
    else if (!g_ascii_strncasecmp(p, "remind me in", 12)) p += 12;
    else if (!g_ascii_strncasecmp(p, "remind me", 9)) p += 9;
    else if (!g_ascii_strncasecmp(p, "in ", 3)) p += 3;
    else { g_string_free(rest, TRUE); return 0; }
    while (*p) {
        char *end;
        double v;
        while (*p == ' ') p++;
        if (!g_ascii_isdigit(*p)) break;
        v = g_ascii_strtod(p, &end);
        p = end;
        while (*p == ' ') p++;
        if (!g_ascii_strncasecmp(p, "hours", 5) || !g_ascii_strncasecmp(p, "hour", 4) || !g_ascii_strncasecmp(p, "hrs", 3) || !g_ascii_strncasecmp(p, "hr", 2) || *p == 'h' || *p == 'H') {
            total += v * 3600;
            while (g_ascii_isalpha(*p)) p++;
        } else if (!g_ascii_strncasecmp(p, "sec", 3) || *p == 's' || *p == 'S') {
            total += v;
            while (g_ascii_isalpha(*p)) p++;
        } else {                                   /* minutes is the default unit */
            total += v * 60;
            while (g_ascii_isalpha(*p)) p++;
        }
        got = 1;
    }
    if (!got || total < 1 || total > 7 * 86400) { g_string_free(rest, TRUE); return 0; }
    while (*p == ' ') p++;
    if (!g_ascii_strncasecmp(p, "to ", 3)) p += 3;
    else if (!g_ascii_strncasecmp(p, "for ", 4)) p += 4;
    g_string_append(rest, p);
    *secs = (int)total;
    *label = g_string_free(rest, FALSE);
    return 1;
}

char *timer_describe(int secs) {
    int h = secs / 3600, m = secs % 3600 / 60, s = secs % 60;
    if (h && m) return g_strdup_printf("%d h %d min", h, m);
    if (h) return g_strdup_printf("%d hour%s", h, h == 1 ? "" : "s");
    if (m && s) return g_strdup_printf("%d min %d s", m, s);
    if (m) return g_strdup_printf("%d minute%s", m, m == 1 ? "" : "s");
    return g_strdup_printf("%d second%s", s, s == 1 ? "" : "s");
}

static gboolean ring(gpointer d) {
    Timer *t = d;
    timers = g_list_remove(timers, t);
    notify_post("Timer", "alarm-symbolic", *t->label ? t->label : "Timer", *t->label ? "Your timer is done." : "Time's up.", 1);
    run("canberra-gtk-play -i alarm-clock-elapsed 2>/dev/null || canberra-gtk-play -i complete 2>/dev/null");
    g_free(t->label);
    g_free(t);
    return G_SOURCE_REMOVE;
}

void timer_start(int secs, const char *label) {
    Timer *t = g_new0(Timer, 1);
    char *d = timer_describe(secs), *b;
    t->end = g_get_real_time() + (gint64)secs * 1000000;
    t->label = g_strdup(label ? label : "");
    t->id = g_timeout_add_seconds(secs, ring, t);
    timers = g_list_append(timers, t);
    b = g_strdup_printf("%s%s%s", d, *t->label ? " \xc2\xb7 " : "", t->label);
    notify_post("Timer", "alarm-symbolic", "Timer started", b, 0);
    g_free(b);
    g_free(d);
}

/* for Spotlight: "Tea · 4:32 left" */
GList *timer_list(void) {
    GList *out = NULL, *l;
    for (l = timers; l; l = l->next) {
        Timer *t = l->data;
        int left = (int)MAX(0, (t->end - g_get_real_time()) / 1000000);
        out = g_list_append(out, g_strdup_printf("%s \xc2\xb7 %d:%02d left", *t->label ? t->label : "Timer", left / 60, left % 60));
    }
    return out;
}

void timer_cancel_all(void) {
    GList *l;
    for (l = timers; l; l = l->next) { Timer *t = l->data; g_source_remove(t->id); g_free(t->label); g_free(t); }
    g_list_free(timers);
    timers = NULL;
}

void timer_command(int argc, char **argv) {
    char *q, *label = NULL;
    int secs;
    if (argc < 1) return;
    if (!strcmp(argv[0], "cancel")) { timer_cancel_all(); return; }
    q = g_strjoinv(" ", argv);
    {
        char *full = g_strconcat("timer ", q, NULL);
        if (timer_parse(full, &secs, &label)) timer_start(secs, label);
        g_free(full);
    }
    g_free(label);
    g_free(q);
}
