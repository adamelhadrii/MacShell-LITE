/* Weather widget: current conditions, the next hours and the coming days, from open-meteo.com (no account or key).
 * The place comes from the city set in Settings, or else from the IP address (ipwho.is, then ipapi.co), as in MacShell.
 * curl runs every 30 minutes and only while a weather widget is on the desktop; nothing stays running in between.
 * Sunrise and sunset go to ~/.cache/glassd/sun.json for MshellPaper's light / dark and time-of-day wallpapers. */
#include "common.h"

typedef struct { char h[8]; int t, code, day; } Hour;
typedef struct { char d[8]; int lo, hi, code; } Day;

static struct {
    int ok, located, temp, hi, lo, code, day, nh, nd;
    char city[64], error[48];
    Hour hours[6];
    Day days[5];
} wx;

static void (*widget_cb)(void), (*nc_cb)(void);
static int want_widget, want_nc;
static void changed(void) { if (widget_cb) widget_cb(); if (nc_cb) nc_cb(); }
static guint timer;
static int busy, fails, active;
static gint64 got_at;                 /* when the forecast last arrived (monotonic µs) */
static double lat, lon;
static char place[64], key[160];     /* key: the place and unit the data is for; a change refetches */

static const char *icon_of(int code, int day) {
    if (code == 0) return day ? "\xf3\xb0\x96\x99" : "\xf3\xb0\x96\x94";                    /* sun, moon */
    if (code <= 2) return day ? "\xf3\xb0\x96\x95" : "\xf3\xb0\xbc\xb1";                    /* partly cloudy */
    if (code == 3) return "\xf3\xb0\x96\x90";                                               /* cloud */
    if (code == 45 || code == 48) return "\xf3\xb0\x96\x91";                                /* fog */
    if (code == 65 || code == 67 || code == 82) return "\xf3\xb0\x96\x96";                  /* pouring */
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "\xf3\xb0\x96\x98";  /* snow */
    if (code >= 95) return "\xf3\xb0\x96\x93";                                              /* lightning */
    return "\xf3\xb0\x96\x97";                                                              /* rain, drizzle */
}

static const char *label_of(int code, int day) {
    if (code == 0) return day ? "Sunny" : "Clear";
    if (code == 1) return day ? "Mostly Sunny" : "Mostly Clear";
    if (code == 2) return "Partly Cloudy";
    if (code == 3) return "Cloudy";
    if (code == 45 || code == 48) return "Foggy";
    if (code >= 51 && code <= 57) return "Drizzle";
    if (code == 65 || code == 67 || code == 82) return "Heavy Rain";
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return "Rain";
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "Snow";
    if (code >= 95) return "Thunderstorms";
    return "";
}

/* ---------------- fetching ---------------- */
static JsonObject *obj_of(JsonObject *o, const char *k) { return o && json_object_has_member(o, k) ? json_object_get_object_member(o, k) : NULL; }
static JsonArray *arr_of(JsonObject *o, const char *k) { return o && json_object_has_member(o, k) ? json_object_get_array_member(o, k) : NULL; }

typedef void (*Got)(JsonObject *o);

static void got_output(GObject *src, GAsyncResult *res, gpointer cb) {
    char *out = NULL;
    JsonNode *n = NULL;
    g_subprocess_communicate_utf8_finish(G_SUBPROCESS(src), res, &out, NULL, NULL);
    g_object_unref(src);
    if (out && *out) n = json_from_string(out, NULL);
    ((Got)cb)(n && JSON_NODE_HOLDS_OBJECT(n) ? json_node_get_object(n) : NULL);
    if (n) json_node_unref(n);
    g_free(out);
}

static void spawn(const char *const *argv, Got cb) {
    GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (!p) { cb(NULL); return; }
    g_subprocess_communicate_utf8_async(p, NULL, NULL, got_output, (gpointer)cb);
}

static gboolean fetch(gpointer u);
static void failed(const char *why) {
    busy = 0;
    g_strlcpy(wx.error, why, sizeof wx.error);
    if (timer) g_source_remove(timer);
    timer = g_timeout_add_seconds(++fails < 5 ? 120 : 1800, fetch, NULL);     /* try again soon, then every 30 minutes */
    if (!wx.ok) changed();
}

static int minutes_of(const char *iso) {          /* "2026-12-05T08:12" -> 492 */
    const char *t = iso ? strchr(iso, 'T') : NULL;
    return t ? atoi(t + 1) * 60 + atoi(t + 4) : -1;
}

static void got_forecast(JsonObject *o) {
    JsonObject *cur = obj_of(o, "current"), *hourly = obj_of(o, "hourly"), *daily = obj_of(o, "daily");
    JsonArray *ht, *htemp, *hcode, *hday, *dt, *dmax, *dmin, *dcode, *rise, *set;
    const char *now;
    guint i, start = 0;
    if (!cur || !hourly || !daily) { failed("No weather data"); return; }
    ht = arr_of(hourly, "time");
    htemp = arr_of(hourly, "temperature_2m");
    hcode = arr_of(hourly, "weather_code");
    hday = arr_of(hourly, "is_day");
    dt = arr_of(daily, "time");
    dmax = arr_of(daily, "temperature_2m_max");
    dmin = arr_of(daily, "temperature_2m_min");
    dcode = arr_of(daily, "weather_code");
    rise = arr_of(daily, "sunrise");
    set = arr_of(daily, "sunset");
    if (!ht || !htemp || !hcode || !hday || !dt || !dmax || !dmin || !dcode || !json_array_get_length(dt)) { failed("No weather data"); return; }
    wx.temp = lround(json_object_get_double_member_with_default(cur, "temperature_2m", 0));
    wx.code = json_object_get_int_member_with_default(cur, "weather_code", 0);
    wx.day = json_object_get_int_member_with_default(cur, "is_day", 1) == 1;
    wx.hi = lround(json_array_get_double_element(dmax, 0));
    wx.lo = lround(json_array_get_double_element(dmin, 0));
    now = json_object_get_string_member_with_default(cur, "time", "");
    for (i = 0; i < json_array_get_length(ht); i++)
        if (!strncmp(json_array_get_string_element(ht, i), now, 13)) { start = i; break; }
    for (wx.nh = 0, i = start; i < json_array_get_length(ht) && wx.nh < 6; i++, wx.nh++) {
        Hour *h = &wx.hours[wx.nh];
        const char *t = json_array_get_string_element(ht, i);
        if (wx.nh) g_snprintf(h->h, sizeof h->h, "%.2s", strlen(t) > 12 ? t + 11 : "");
        else g_strlcpy(h->h, "Now", sizeof h->h);
        h->t = lround(json_array_get_double_element(htemp, i));
        h->code = json_array_get_int_element(hcode, i);
        h->day = json_array_get_int_element(hday, i) == 1;
    }
    for (wx.nd = 0; wx.nd < 5 && (guint)wx.nd < json_array_get_length(dt); wx.nd++) {
        Day *d = &wx.days[wx.nd];
        if (wx.nd) {
            int y = 0, m = 0, dd = 0;
            GDateTime *t;
            sscanf(json_array_get_string_element(dt, wx.nd), "%d-%d-%d", &y, &m, &dd);
            t = g_date_time_new_local(y, m, dd, 12, 0, 0);
            if (t) { char *s = g_date_time_format(t, "%a"); g_strlcpy(d->d, s, sizeof d->d); g_free(s); g_date_time_unref(t); }
        } else g_strlcpy(d->d, "Today", sizeof d->d);
        d->lo = lround(json_array_get_double_element(dmin, wx.nd));
        d->hi = lround(json_array_get_double_element(dmax, wx.nd));
        d->code = json_array_get_int_element(dcode, wx.nd);
    }
    if (rise && set && json_array_get_length(rise) && json_array_get_length(set)) {
        char *dir = g_build_filename(g_get_user_cache_dir(), "glassd", NULL), *p = g_build_filename(dir, "sun.json", NULL), *s;
        s = g_strdup_printf("{\"rise\": %d, \"set\": %d}\n", minutes_of(json_array_get_string_element(rise, 0)),
                            minutes_of(json_array_get_string_element(set, 0)));
        g_mkdir_with_parents(dir, 0700);
        g_file_set_contents(p, s, -1, NULL);
        g_free(s); g_free(p); g_free(dir);
    }
    g_strlcpy(wx.city, place, sizeof wx.city);
    wx.ok = 1;
    *wx.error = 0;
    fails = busy = 0;
    got_at = g_get_monotonic_time();
    if (timer) g_source_remove(timer);
    timer = g_timeout_add_seconds(1800, fetch, NULL);
    changed();
}

static void forecast(void) {
    char la[G_ASCII_DTOSTR_BUF_SIZE], lo[G_ASCII_DTOSTR_BUF_SIZE], *a, *b, *unit;
    JsonNode *s = load_json(".config/macwidgets/settings.json");
    int f = s && JSON_NODE_HOLDS_OBJECT(s) && !g_strcmp0(json_object_get_string_member_with_default(json_node_get_object(s), "tempUnit", "C"), "F");
    if (s) json_node_unref(s);
    g_ascii_formatd(la, sizeof la, "%.4f", lat);
    g_ascii_formatd(lo, sizeof lo, "%.4f", lon);
    a = g_strdup_printf("latitude=%s", la);
    b = g_strdup_printf("longitude=%s", lo);
    unit = g_strdup_printf("temperature_unit=%s", f ? "fahrenheit" : "celsius");
    {
        const char *argv[] = { "curl", "-fsS", "--retry", "2", "--retry-all-errors", "--retry-delay", "1", "--max-time", "10", "-G",
                               "https://api.open-meteo.com/v1/forecast", "-d", a, "-d", b,
                               "-d", "current=temperature_2m,weather_code,is_day", "-d", "hourly=temperature_2m,weather_code,is_day",
                               "-d", "daily=temperature_2m_max,temperature_2m_min,weather_code,sunrise,sunset",
                               "-d", unit, "-d", "timezone=auto", "-d", "forecast_days=5", NULL };
        spawn(argv, got_forecast);
    }
    g_free(a); g_free(b); g_free(unit);
}

static void got_place(JsonObject *o) {
    JsonArray *r;
    if (o && json_object_has_member(o, "results") && (r = json_object_get_array_member(o, "results")) && json_array_get_length(r)) o = json_array_get_object_element(r, 0);  /* geocoding */
    if (!o || !json_object_has_member(o, "latitude")) { failed("Location not found"); return; }
    lat = json_object_get_double_member(o, "latitude");
    lon = json_object_get_double_member(o, "longitude");
    if (fabs(cfg_num("location.lat", 999) - lat) > 0.01 || fabs(cfg_num("location.lon", 999) - lon) > 0.01) {
        cfg_set_num("location.lat", lat);                /* Night Shift works out sunset from this */
        cfg_set_num("location.lon", lon);
        nightshift_changed();
    }
    g_strlcpy(place, json_object_get_string_member_with_default(o, json_object_has_member(o, "city") ? "city" : "name",
                     json_object_get_string_member_with_default(o, "region", "Current Location")), sizeof place);
    forecast();
}

static gboolean fetch(gpointer u) {
    JsonNode *s = load_json(".config/macwidgets/settings.json");
    JsonObject *o = s && JSON_NODE_HOLDS_OBJECT(s) ? json_node_get_object(s) : NULL;
    const char *city = o ? json_object_get_string_member_with_default(o, "cityName", "") : "";
    int automatic = !o || g_strcmp0(json_object_get_string_member_with_default(o, "locMode", "auto"), "city") || !*city;
    char k[160];
    (void)u;
    timer = 0;
    if (busy || !active) { if (s) json_node_unref(s); return G_SOURCE_REMOVE; }
    busy = 1;
    g_snprintf(k, sizeof k, "%s|%s", automatic ? "" : city, o ? json_object_get_string_member_with_default(o, "tempUnit", "C") : "C");
    if (strcmp(k, key)) { wx.ok = 0; *place = 0; g_strlcpy(key, k, sizeof key); }
    wx.located = automatic;
    if (*place) forecast();                     /* the place is looked up once; the forecast every time */
    else if (automatic) {
        const char *argv[] = { "sh", "-c",
            "o=$(curl -fsS --retry 2 --retry-all-errors --retry-delay 1 --max-time 8 https://ipwho.is/ 2>/dev/null); "
            "case \"$o\" in *'\"latitude\"'*) printf '%s' \"$o\";; *) curl -fsS --retry 2 --retry-all-errors --retry-delay 1 --max-time 8 https://ipapi.co/json/;; esac",
            NULL };
        spawn(argv, got_place);
    } else {
        char *name = g_strdup_printf("name=%s", city);
        const char *argv[] = { "curl", "-fsS", "--retry", "2", "--retry-all-errors", "--retry-delay", "1", "--max-time", "8", "-G",
                               "https://geocoding-api.open-meteo.com/v1/search", "--data-urlencode", name,
                               "-d", "count=1", "-d", "language=en", "-d", "format=json", NULL };
        spawn(argv, got_place);
        g_free(name);
    }
    if (s) json_node_unref(s);
    return G_SOURCE_REMOVE;
}

/* widgets.c says whether a weather widget is on the desktop: fetching runs only then */
static void set_active(int on) {
    if (on == active) return;
    active = on;
    if (timer) { g_source_remove(timer); timer = 0; }
    if (on) {                          /* a forecast under 30 minutes old is still good: fetch when it goes stale */
        gint64 age = wx.ok ? (g_get_monotonic_time() - got_at) / 1000000 : 1800;
        timer = age < 1800 ? g_timeout_add_seconds((guint)(1800 - age), fetch, NULL) : g_timeout_add(400, fetch, NULL);
    }
}

/* the desktop widget and Notification Center each ask for the weather; it is fetched while either shows it */
void weather_active(int on, void (*redraw)(void)) { widget_cb = on ? redraw : NULL; want_widget = on; set_active(want_widget || want_nc); }
void weather_nc(int on, void (*redraw)(void)) { nc_cb = on ? redraw : NULL; want_nc = on; set_active(want_widget || want_nc); }
int weather_ready(void) { return wx.ok; }

/* the city or unit changed in Settings */
void weather_refresh(void) {
    if (!active || busy) return;
    if (timer) g_source_remove(timer);
    fails = 0;
    timer = g_timeout_add(300, fetch, NULL);
}

/* ---------------- drawing ---------------- */
static void glyph(cairo_t *cr, const char *s, double x, double y, double size, int code, int day, int align) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string("Symbols Nerd Font");
    int tw, th, sun = day && code <= 2;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, s, -1);
    pango_layout_get_pixel_size(l, &tw, &th);
    if (align == 1) x -= tw / 2.0;
    cairo_move_to(cr, x, y);
    if (sun) cairo_set_source_rgb(cr, 1.0, 0.84, 0.04);           /* the sun in yellow, as on macOS */
    else cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(f);
    g_object_unref(l);
}

static double width_of(cairo_t *cr, const char *s, double size, int weight) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
    int tw, th;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_font_description_set_weight(f, weight);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, s, -1);
    pango_layout_get_pixel_size(l, &tw, &th);
    pango_font_description_free(f);
    g_object_unref(l);
    return tw;
}

void weather_draw(cairo_t *cr, double x, double y, double w, double h, double unit) {
    double k = unit / 167.0, pad = 15 * k, sky;
    char buf[48];
    cairo_pattern_t *g;
    int i;
    /* a sky behind the glass: blue by day, deep blue at night */
    glass(cr, x, y, w, h, 24, 0.27);
    sky = wx.ok && !wx.day ? 0.0 : 1.0;
    g = cairo_pattern_create_linear(0, y, 0, y + h);
    cairo_pattern_add_color_stop_rgba(g, 0, 0.16 * sky + 0.04, 0.42 * sky + 0.08, 0.80 * sky + 0.22, 0.30);
    cairo_pattern_add_color_stop_rgba(g, 1, 0.30 * sky + 0.10, 0.56 * sky + 0.12, 0.90 * sky + 0.30, 0.18);
    rrect(cr, x, y, w, h, 24);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    if (!wx.ok) {
        text(cr, "Weather", x + pad, y + pad, 13 * k, 700, 0.97, w - 2 * pad, 0);
        text(cr, *wx.error ? wx.error : "Loading\xe2\x80\xa6", x + pad, y + h - pad - 16 * k, 12 * k, 500, 0.7, w - 2 * pad, 0);
        return;
    }
    {
        double room = (w < unit * 1.5 ? w - 2 * pad : w / 2 - pad) - (wx.located ? 14 * k : 0);
        double cw = MIN(width_of(cr, wx.city, 13.5 * k, 700), room);
        text(cr, wx.city, x + pad, y + pad - 2 * k, 13.5 * k, 700, 0.97, room, 0);
        if (wx.located) {                                    /* the location arrow macOS shows for "My Location" */
            PangoLayout *l = pango_cairo_create_layout(cr);
            PangoFontDescription *f = pango_font_description_from_string("Symbols Nerd Font");
            pango_font_description_set_absolute_size(f, 9 * k * PANGO_SCALE);
            pango_layout_set_font_description(l, f);
            pango_layout_set_text(l, "\xef\x84\xa4", -1);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
            cairo_move_to(cr, x + pad + cw + 4 * k, y + pad + 2 * k);
            pango_cairo_show_layout(cr, l);
            pango_font_description_free(f);
            g_object_unref(l);
        }
    }
    g_snprintf(buf, sizeof buf, "%d\xc2\xb0", wx.temp);
    text(cr, buf, x + pad - 2 * k, y + pad + 14 * k, 44 * k, 300, 0.97, 0, 0);
    if (w < unit * 1.5) {                                    /* small: conditions at the bottom */
        glyph(cr, icon_of(wx.code, wx.day), x + pad - 1 * k, y + h - pad - 58 * k, 23 * k, wx.code, wx.day, 0);
        text(cr, label_of(wx.code, wx.day), x + pad, y + h - pad - 30 * k, 12.5 * k, 600, 0.97, w - 2 * pad, 0);
        g_snprintf(buf, sizeof buf, "H:%d\xc2\xb0 L:%d\xc2\xb0", wx.hi, wx.lo);
        text(cr, buf, x + pad, y + h - pad - 14 * k, 12.5 * k, 600, 0.97, 0, 0);
        return;
    }
    /* medium / large: conditions top right, the next hours below */
    glyph(cr, icon_of(wx.code, wx.day), x + w - pad - 24 * k, y + pad - 5 * k, 23 * k, wx.code, wx.day, 0);
    text(cr, label_of(wx.code, wx.day), x + w - pad, y + pad + 24 * k, 12.5 * k, 600, 0.97, 0, 2);
    g_snprintf(buf, sizeof buf, "H:%d\xc2\xb0 L:%d\xc2\xb0", wx.hi, wx.lo);
    text(cr, buf, x + w - pad, y + pad + 40 * k, 12.5 * k, 600, 0.97, 0, 2);
    for (i = 0; i < wx.nh; i++) {
        double cw = (w - 2 * pad) / 6, cx = x + pad + cw * i + cw / 2, top = y + 167 * k - pad - 64 * k;
        text(cr, wx.hours[i].h, cx, top, 11 * k, 600, 0.75, 0, 1);
        glyph(cr, icon_of(wx.hours[i].code, wx.hours[i].day), cx, top + 15 * k, 21 * k, wx.hours[i].code, wx.hours[i].day, 1);
        g_snprintf(buf, sizeof buf, "%d\xc2\xb0", wx.hours[i].t);
        text(cr, buf, cx + 2 * k, top + 42 * k, 13 * k, 600, 0.97, 0, 1);
    }
    if (h > unit * 1.5) {                                    /* large: the coming days */
        int lo = 999, hi = -999;
        double top = y + 167 * k + 6 * k, rh = (h - 167 * k - pad - 6 * k) / MAX(wx.nd, 1);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.18);
        cairo_rectangle(cr, x + pad, top - 4 * k, w - 2 * pad, 1);
        cairo_fill(cr);
        for (i = 0; i < wx.nd; i++) { lo = MIN(lo, wx.days[i].lo); hi = MAX(hi, wx.days[i].hi); }
        for (i = 0; i < wx.nd; i++) {
            double ry = top + rh * i + rh / 2 - 8 * k, bx = x + w * 0.46, bw = w * 0.30, span = MAX(hi - lo, 1);
            text(cr, wx.days[i].d, x + pad, ry, 13 * k, 600, 0.97, 0, 0);
            glyph(cr, icon_of(wx.days[i].code, 1), x + w * 0.30, ry - 3 * k, 19 * k, wx.days[i].code, 1, 1);
            g_snprintf(buf, sizeof buf, "%d\xc2\xb0", wx.days[i].lo);
            text(cr, buf, bx - 8 * k, ry, 13 * k, 600, 0.6, 0, 2);
            rrect(cr, bx, ry + 7 * k, bw, 4 * k, 2 * k);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.2);
            cairo_fill(cr);
            rrect(cr, bx + bw * (wx.days[i].lo - lo) / span, ry + 7 * k, MAX(bw * (wx.days[i].hi - wx.days[i].lo) / span, 4 * k), 4 * k, 2 * k);
            cairo_set_source_rgba(cr, 1.0, 0.80, 0.25, 0.95);
            cairo_fill(cr);
            g_snprintf(buf, sizeof buf, "%d\xc2\xb0", wx.days[i].hi);
            text(cr, buf, x + w - pad, ry, 13 * k, 600, 0.97, 0, 2);
        }
    }
}
