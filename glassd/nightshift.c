/* Night Shift: warmer colours at night through hyprsunset.
 * nightshift.schedule: "off" (manual), "sun" (sunset to sunrise) or "custom" (nightshift.from / .to, "HH:MM").
 * nightshift.temp: warmth in kelvin. Sunrise and sunset are worked out here from the place the weather widget
 * found (location.lat / .lon); with no place yet it uses 19:00 to 07:00. Turning it on or off by hand lasts
 * until the next scheduled change, like macOS. One timer, at most every 10 minutes; nothing else runs. */
#include "common.h"

static guint timer;
static int manual = -1;            /* -1 follow the schedule, else the hand-picked state */
static int was_scheduled = -1;

static double rad(double d) { return d * G_PI / 180; }
static double deg(double r) { return r * 180 / G_PI; }

/* NOAA's sunrise equation; returns local hours, or -1 when the sun does not rise or set that day */
static double sun_hours(int doy, double lat, double lon, int rising, double tz) {
    double lh = lon / 15, t = doy + ((rising ? 6 : 18) - lh) / 24, M = 0.9856 * t - 3.289, L, RA, sd, cd, ch, H, T, UT;
    L = fmod(M + 1.916 * sin(rad(M)) + 0.020 * sin(rad(2 * M)) + 282.634 + 360, 360);
    RA = fmod(deg(atan(0.91764 * tan(rad(L)))) + 360, 360);
    RA = (RA + (floor(L / 90) - floor(RA / 90)) * 90) / 15;
    sd = 0.39782 * sin(rad(L));
    cd = cos(asin(sd));
    ch = (cos(rad(90.833)) - sd * sin(rad(lat))) / (cd * cos(rad(lat)));
    if (ch > 1 || ch < -1) return -1;
    H = (rising ? 360 - deg(acos(ch)) : deg(acos(ch))) / 15;
    T = H + RA - 0.06571 * t - 6.622;
    UT = fmod(T - lh + 48, 24);
    return fmod(UT + tz + 48, 24);
}

static double hhmm(const char *s, double def) {
    int h, m;
    return s && sscanf(s, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60 ? h + m / 60.0 : def;
}

/* the night window today as [from, to) in hours, to may be < from (crosses midnight) */
void nightshift_window(double *from, double *to) {
    const char *mode = cfg_str("nightshift.schedule", "off");
    *from = 19; *to = 7;
    if (!strcmp(mode, "custom")) {
        *from = hhmm(cfg_str("nightshift.from", "22:00"), 22);
        *to = hhmm(cfg_str("nightshift.to", "07:00"), 7);
    } else if (!strcmp(mode, "sun") && cfg_num("location.lat", 999) < 900) {
        GDateTime *now = g_date_time_new_now_local();
        double tz = g_date_time_get_utc_offset(now) / 3.6e9, lat = cfg_num("location.lat", 0), lon = cfg_num("location.lon", 0);
        double rise = sun_hours(g_date_time_get_day_of_year(now), lat, lon, 1, tz), set = sun_hours(g_date_time_get_day_of_year(now), lat, lon, 0, tz);
        if (rise >= 0 && set >= 0) { *from = set; *to = rise; }
        g_date_time_unref(now);
    }
}

static int in_window(void) {
    GDateTime *now = g_date_time_new_now_local();
    double h = g_date_time_get_hour(now) + g_date_time_get_minute(now) / 60.0, from, to;
    g_date_time_unref(now);
    nightshift_window(&from, &to);
    return from > to ? (h >= from || h < to) : (h >= from && h < to);
}

int nightshift_on(void) {
    char *s = run_out("pgrep -x hyprsunset >/dev/null && echo 1");
    int on = *s == '1';
    g_free(s);
    return on;
}

static void set(int on) {
    if (on) {
        char *cmd = g_strdup_printf("pkill -x hyprsunset; setsid -f hyprsunset -t %d >/dev/null 2>&1", (int)cfg_num("nightshift.temp", 4000));
        run(cmd);
        g_free(cmd);
    } else run("pkill -x hyprsunset");
}

static gboolean tick(gpointer u) {
    int want;
    (void)u;
    if (strcmp(cfg_str("nightshift.schedule", "off"), "off")) {
        int sched = in_window();
        if (was_scheduled >= 0 && sched != was_scheduled) manual = -1;   /* a scheduled change ends the hand-picked state */
        was_scheduled = sched;
        want = manual >= 0 ? manual : sched;
        if (want != nightshift_on()) set(want);
    }
    return G_SOURCE_CONTINUE;
}

/* from Control Center, the menu bar or Settings */
void nightshift_set(int on) {
    manual = strcmp(cfg_str("nightshift.schedule", "off"), "off") ? on : -1;
    set(on);
}

void nightshift_changed(void) {          /* schedule or warmth changed in Settings */
    manual = -1;
    was_scheduled = -1;
    if (nightshift_on()) set(1);         /* new warmth right away */
    tick(NULL);
}

void nightshift_init(void) {
    tick(NULL);
    timer = g_timeout_add_seconds(600, tick, NULL);
}
