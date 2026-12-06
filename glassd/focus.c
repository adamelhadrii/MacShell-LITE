/* Automatic Do Not Disturb, on top of the manual switch:
 *   notify.dndSchedule  quiet every day from notify.dndFrom to notify.dndTo ("HH:MM")
 *   notify.dndFullscreen quiet while the focused window is truly full screen (videos, games, slides)
 * Neither keeps anything running: the schedule is one check a minute, full screen is read only when Hyprland
 * says focus or full screen changed. Notifications still go to Notification Center; only banners and sounds stop. */
#include "common.h"

static int fullscreen, scheduled;
static guint minute_timer;

static double hhmm(const char *s, double def) {
    int h, m;
    return s && sscanf(s, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60 ? h + m / 60.0 : def;
}

/* why notifications are quiet right now, or NULL */
const char *focus_reason(void) {
    if (scheduled) return "Scheduled";
    if (fullscreen) return "Full screen";
    return NULL;
}

static void update(int fs, int sch) {
    int was = fullscreen || scheduled;
    fullscreen = fs;
    scheduled = sch;
    if (was != (fullscreen || scheduled)) notify_refresh();
}

static gboolean check_schedule(gpointer u) {
    int on = 0;
    (void)u;
    if (cfg_bool("notify.dndSchedule", 0)) {
        GDateTime *now = g_date_time_new_now_local();
        double h = g_date_time_get_hour(now) + g_date_time_get_minute(now) / 60.0;
        double from = hhmm(cfg_str("notify.dndFrom", "22:00"), 22), to = hhmm(cfg_str("notify.dndTo", "07:00"), 7);
        on = from > to ? (h >= from || h < to) : (h >= from && h < to);
        g_date_time_unref(now);
    }
    update(fullscreen, on);
    return G_SOURCE_CONTINUE;
}

/* called by the Hyprland event reader on focus, workspace and full screen changes */
void focus_event(void) {
    JsonNode *n;
    int fs = 0;
    if (!cfg_bool("notify.dndFullscreen", 1)) { if (fullscreen) update(0, scheduled); return; }
    n = hypr_json("j/activewindow");
    if (n && JSON_NODE_HOLDS_OBJECT(n)) fs = json_object_get_int_member_with_default(json_node_get_object(n), "fullscreen", 0) >= 2;
    if (n) json_node_unref(n);
    update(fs, scheduled);
}

void focus_changed(void) { check_schedule(NULL); focus_event(); }   /* Settings changed */

void focus_init(void) {
    focus_changed();
    minute_timer = g_timeout_add_seconds(60, check_schedule, NULL);
}
