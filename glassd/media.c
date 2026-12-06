/* The Now Playing widget: cover art, time-synced lyrics and a seek bar, over MPRIS. */
#include "common.h"
#include <glib/gstdio.h>

typedef struct { double t; char *s; } Line;

#define LY_TOP 116.0
#define LY_BOT 230.0
#define BAR_Y  (media_height() - 78)
#define BTN_Y  (media_height() - 28)

static GDBusProxy *player;
static GDBusConnection *dbus;
static char *title, *artist, *album, *status, *track_id, *art_url, *track_key, *first_artist;
static double length, position;          /* seconds */
static gint64 position_at, hold_until;   /* monotonic us */
static double rate = 1.0;
static GdkPixbuf *art;
static GArray *lyrics;                   /* of Line */
static int synced, plain_scroll, loading, instrumental, failed;
static guint tick_source, tick_count;
static int shown_sec = -1, shown_line = -1;
static int dragging;
static double drag_pos;
static void (*redraw)(void);

static int playing(void) { return status && !strcmp(status, "Playing"); }

static double now_pos(void) {
    double p = position;
    if (dragging) return drag_pos;
    if (playing()) p += (g_get_monotonic_time() - position_at) / 1e6 * rate;
    return length > 0 ? CLAMP(p, 0, length) : MAX(p, 0);
}

static void set_pos(double p) { position = p; position_at = g_get_monotonic_time(); }

static int lyrics_on(void) { return cfg_bool("widgets.lyrics", 1); }
double media_height(void) { return lyrics_on() ? MEDIA_H : MEDIA_H - (LY_BOT - LY_TOP); }

static int line_at(double pos) {
    int i, cur = -1;
    for (i = 0; synced && i < (int)lyrics->len && g_array_index(lyrics, Line, i).t <= pos + 0.15; i++) cur = i;
    return cur;
}

/* redraw only when the clock or the lyric line moves on: drawing four times a second costs real CPU */
static void redraw_if_moved(void) {
    double pos = now_pos();
    int sec = (int)pos, line = lyrics_on() ? line_at(pos) : -1;
    if (sec == shown_sec && line == shown_line) return;
    shown_sec = sec;
    shown_line = line;
    redraw();
}

/* ---- helpers ---- */
static char *cache_file(const char *kind, const char *key) {
    char *sum = g_compute_checksum_for_string(G_CHECKSUM_MD5, key, -1);
    char *dir = g_build_filename(g_get_user_cache_dir(), "glassd", kind, NULL);
    char *path = g_build_filename(dir, sum, NULL);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    g_free(sum);
    return path;
}

/* ---- cover art ---- */
static void load_art(const char *path) {
    g_clear_object(&art);
    art = gdk_pixbuf_new_from_file_at_size(path, 220, 220, NULL);
}

typedef struct { char *url, *path, *part; } ArtJob;

static void art_done(GObject *src, GAsyncResult *res, gpointer u) {
    ArtJob *j = u;
    if (g_subprocess_wait_check_finish(G_SUBPROCESS(src), res, NULL) && !g_rename(j->part, j->path)) {
        if (!g_strcmp0(j->url, art_url)) { load_art(j->path); redraw(); }
    } else g_unlink(j->part);
    g_object_unref(src);
    g_free(j->url); g_free(j->path); g_free(j->part);
    g_free(j);
}

static void new_art(const char *url) {
    g_free(art_url);
    art_url = g_strdup(url);
    g_clear_object(&art);
    if (!url) return;
    if (g_str_has_prefix(url, "file://")) {
        char *p = g_filename_from_uri(url, NULL, NULL);
        if (p) load_art(p);
        g_free(p);
    } else if (g_str_has_prefix(url, "https://")) {
        ArtJob *j;
        GSubprocess *s;
        char *path = cache_file("art", url);
        if (g_file_test(path, G_FILE_TEST_EXISTS)) { load_art(path); g_free(path); return; }
        j = g_new0(ArtJob, 1);
        j->url = g_strdup(url);
        j->path = path;
        j->part = g_strconcat(path, ".part", NULL);
        s = g_subprocess_new(G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, "curl", "-sfL", "--proto", "=https", "--max-time", "15",
                             "--max-filesize", "5000000", "-o", j->part, "--url", url, NULL);
        if (s) g_subprocess_wait_check_async(s, NULL, art_done, j);
        else { g_free(j->url); g_free(j->path); g_free(j->part); g_free(j); }
    }
}

/* ---- lyrics (lrclib.net) ---- */
static void clear_lyrics(void) {
    guint i;
    for (i = 0; lyrics && i < lyrics->len; i++) g_free(g_array_index(lyrics, Line, i).s);
    if (lyrics) g_array_set_size(lyrics, 0);
    synced = plain_scroll = instrumental = failed = 0;
}

static int by_time(gconstpointer a, gconstpointer b) {
    double d = ((const Line *)a)->t - ((const Line *)b)->t;
    return d < 0 ? -1 : d > 0;
}

/* "[01:02.50] words", possibly with several stamps in front */
static void parse_synced(const char *lrc) {
    char **rows = g_strsplit(lrc, "\n", -1);
    int i;
    for (i = 0; rows[i]; i++) {
        const char *p = rows[i];
        double stamps[8];
        int n = 0, m, used;
        double sec;
        while (*p == '[' && sscanf(p, "[%d:%lf]%n", &m, &sec, &used) == 2) {
            if (n < 8) stamps[n++] = m * 60 + sec;
            p += used;
        }
        while (n--) {
            Line l = { stamps[n], g_strstrip(g_strdup(p)) };
            if (!*l.s) { g_free(l.s); l.s = g_strdup("\xe2\x99\xaa"); }
            g_array_append_val(lyrics, l);
        }
    }
    g_array_sort(lyrics, by_time);
    synced = lyrics->len > 0;
    g_strfreev(rows);
}

static void parse_plain(const char *s) {
    char **rows = g_strsplit(s, "\n", -1);
    int i;
    for (i = 0; rows[i]; i++) {
        Line l = { 0, g_strstrip(g_strdup(rows[i])) };
        g_array_append_val(lyrics, l);
    }
    g_strfreev(rows);
}

static const char *member_str(JsonObject *o, const char *k) {
    JsonNode *n = json_object_get_member(o, k);
    return n && JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING && *json_node_get_string(n)
           ? json_node_get_string(n) : NULL;
}

/* One record, or a search result list. Take synced words whose length matches the track, else plain words. */
static int use_lyrics(const char *json) {
    JsonNode *root = json_from_string(json, NULL);
    JsonArray *a;
    JsonObject *best = NULL;
    double best_score = 1e9;
    guint i;
    int ok = 0;
    if (!root) return 0;
    a = JSON_NODE_HOLDS_ARRAY(root) ? json_node_get_array(root) : NULL;
    for (i = 0; a && i < json_array_get_length(a); i++) {
        JsonNode *n = json_array_get_element(a, i);
        JsonObject *o;
        double off, score;
        if (!JSON_NODE_HOLDS_OBJECT(n)) continue;
        o = json_node_get_object(n);
        off = length > 0 ? fabs(json_object_get_double_member_with_default(o, "duration", 0) - length) : 0;
        if (off > 8) continue;                       /* a different version of the song */
        if (member_str(o, "syncedLyrics") && off <= 3) score = off;
        else if (member_str(o, "plainLyrics")) score = 100 + off;
        else if (json_object_get_boolean_member_with_default(o, "instrumental", FALSE)) score = 200 + off;
        else continue;
        if (score < best_score) { best_score = score; best = o; }
    }
    if (best) {
        const char *s = member_str(best, "syncedLyrics"), *p = member_str(best, "plainLyrics");
        if (best_score < 100 && s) parse_synced(s);
        else if (p) parse_plain(p);
        else instrumental = 1;
        ok = lyrics->len > 0 || instrumental;
    }
    json_node_unref(root);
    return ok;
}

typedef struct { char *key, *title, *artist; int attempt; } LyricJob;
static void search_lyrics(LyricJob *j);

static void job_free(LyricJob *j) { g_free(j->key); g_free(j->title); g_free(j->artist); g_free(j); }

/* "Song - 2011 Remaster", "Song (feat. X)" -> "Song" */
static char *short_title(const char *t) {
    char *s = g_strdup(t), *p;
    if ((p = strstr(s, " - "))) *p = 0;
    if ((p = strstr(s, " (")) && p != s) *p = 0;
    if ((p = strstr(s, " [")) && p != s) *p = 0;
    return s;
}

static void lyrics_done(GObject *src, GAsyncResult *res, gpointer u) {
    LyricJob *j = u;
    char *out = NULL;
    int ran = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(src), res, &out, NULL, NULL)
              && g_subprocess_get_successful(G_SUBPROCESS(src));
    if (g_strcmp0(j->key, track_key)) job_free(j);                   /* the song changed meanwhile */
    else if (ran && out && use_lyrics(out)) {
        char *path = cache_file("lyrics", j->key);
        g_file_set_contents(path, out, -1, NULL);
        g_free(path);
        loading = 0;
        job_free(j);
    } else if (ran && !j->attempt) {
        char *s = short_title(j->title);
        j->attempt = 1;
        if (strcmp(s, j->title)) { g_free(j->title); j->title = s; search_lyrics(j); }
        else { g_free(s); loading = 0; job_free(j); }
    } else {
        loading = 0;
        failed = !ran;
        job_free(j);
    }
    redraw();
    g_free(out);
    g_object_unref(src);
}

static void search_lyrics(LyricJob *j) {
    char *t = g_strconcat("track_name=", j->title, NULL), *a = g_strconcat("artist_name=", j->artist, NULL);
    GSubprocess *s = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL,
        "curl", "-sf", "--proto", "=https", "--max-time", "20", "--max-filesize", "3000000", "-A", "glassd",
        "--get", "--data-urlencode", t, "--data-urlencode", a, "https://lrclib.net/api/search", NULL);
    g_free(t);
    g_free(a);
    if (s) g_subprocess_communicate_utf8_async(s, NULL, NULL, lyrics_done, j);
    else { loading = 0; failed = 1; job_free(j); }
}

static void new_lyrics(void) {
    char *path, *data = NULL;
    LyricJob *j;
    clear_lyrics();
    loading = 0;
    if (!lyrics_on() || !title || !*title || !first_artist || !*first_artist) return;   /* off: nothing is asked */
    path = cache_file("lyrics", track_key);
    if (g_file_get_contents(path, &data, NULL, NULL) && use_lyrics(data)) { g_free(data); g_free(path); return; }
    g_free(data);
    g_free(path);
    j = g_new0(LyricJob, 1);
    j->key = g_strdup(track_key);
    j->title = g_strdup(title);
    j->artist = g_strdup(first_artist);
    loading = 1;
    search_lyrics(j);
}

/* ---- MPRIS ---- */
static void got_position(GObject *src, GAsyncResult *res, gpointer u) {
    GVariant *r = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, NULL), *v;
    (void)u;
    if (!r) return;
    g_variant_get(r, "(v)", &v);
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_INT64) && !dragging && g_get_monotonic_time() > hold_until) {
        set_pos(g_variant_get_int64(v) / 1e6);
        redraw_if_moved();
    }
    g_variant_unref(v);
    g_variant_unref(r);
}

/* MPRIS sends no change signal for Position, so ask */
static void poll_position(void) {
    if (!player) return;
    g_dbus_connection_call(dbus, g_dbus_proxy_get_name(player), "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties",
                           "Get", g_variant_new("(ss)", "org.mpris.MediaPlayer2.Player", "Position"), G_VARIANT_TYPE("(v)"),
                           G_DBUS_CALL_FLAGS_NONE, 1000, NULL, got_position, NULL);
}

/* only runs while something is playing */
static gboolean tick(gpointer u) {
    (void)u;
    if (++tick_count % 4 == 0) poll_position();
    redraw_if_moved();
    return G_SOURCE_CONTINUE;
}

static double number(GVariant *v) {
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_INT64)) return g_variant_get_int64(v);
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT64)) return g_variant_get_uint64(v);
    return 0;
}

static void read_player(void) {
    GVariant *md = NULL, *st, *v;
    char *url = NULL, *key;
    double was = now_pos();
    set_pos(was);                                        /* freeze before the status changes */
    g_clear_pointer(&title, g_free);
    g_clear_pointer(&artist, g_free);
    g_clear_pointer(&album, g_free);
    g_clear_pointer(&status, g_free);
    g_clear_pointer(&track_id, g_free);
    g_clear_pointer(&first_artist, g_free);
    length = 0;
    rate = 1.0;
    if (player) {
        if ((st = g_dbus_proxy_get_cached_property(player, "PlaybackStatus"))) { status = g_variant_dup_string(st, NULL); g_variant_unref(st); }
        if ((st = g_dbus_proxy_get_cached_property(player, "Rate"))) {
            if (g_variant_is_of_type(st, G_VARIANT_TYPE_DOUBLE) && g_variant_get_double(st) > 0) rate = g_variant_get_double(st);
            g_variant_unref(st);
        }
        md = g_dbus_proxy_get_cached_property(player, "Metadata");
    }
    if (md) {
        if ((v = g_variant_lookup_value(md, "xesam:title", G_VARIANT_TYPE_STRING))) { title = g_variant_dup_string(v, NULL); g_variant_unref(v); }
        if ((v = g_variant_lookup_value(md, "xesam:album", G_VARIANT_TYPE_STRING))) { album = g_variant_dup_string(v, NULL); g_variant_unref(v); }
        if ((v = g_variant_lookup_value(md, "xesam:artist", G_VARIANT_TYPE_STRING_ARRAY))) {
            const char **a = g_variant_get_strv(v, NULL);
            if (a[0]) first_artist = g_strdup(a[0]);
            artist = g_strjoinv(", ", (char **)a);
            g_free(a);
            g_variant_unref(v);
        }
        if ((v = g_variant_lookup_value(md, "mpris:artUrl", G_VARIANT_TYPE_STRING))) { url = g_variant_dup_string(v, NULL); g_variant_unref(v); }
        if ((v = g_variant_lookup_value(md, "mpris:length", NULL))) { length = number(v) / 1e6; g_variant_unref(v); }
        /* an object path by the book, a plain string from some players */
        if ((v = g_variant_lookup_value(md, "mpris:trackid", NULL))) {
            if (g_variant_is_of_type(v, G_VARIANT_TYPE_STRING) || g_variant_is_of_type(v, G_VARIANT_TYPE_OBJECT_PATH))
                track_id = g_variant_dup_string(v, NULL);
            g_variant_unref(v);
        }
        g_variant_unref(md);
    }
    if (g_strcmp0(url, art_url)) new_art(url);
    key = g_strdup_printf("%s\n%s\n%s\n%.0f", title ? title : "", artist ? artist : "", album ? album : "", length);
    if (g_strcmp0(key, track_key)) {
        g_free(track_key);
        track_key = key;
        dragging = 0;
        hold_until = 0;
        set_pos(0);
        new_lyrics();
    } else g_free(key);
    if (playing() && !tick_source) tick_source = g_timeout_add(250, tick, NULL);
    if (!playing() && tick_source) { g_source_remove(tick_source); tick_source = 0; }
    poll_position();
    g_free(url);
    redraw();
}

static void find_player(void) {
    GVariant *r = g_dbus_connection_call_sync(dbus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                              "ListNames", NULL, G_VARIANT_TYPE("(as)"), 0, 1000, NULL, NULL);
    char *found = NULL;
    g_clear_object(&player);
    if (r) {
        GVariantIter *it;
        const char *n;
        g_variant_get(r, "(as)", &it);
        while (g_variant_iter_loop(it, "&s", &n))
            if (g_str_has_prefix(n, "org.mpris.MediaPlayer2.") && !strstr(n, "playerctld") && (!found || strstr(n, "spotify"))) {
                g_free(found);
                found = g_strdup(n);
            }
        g_variant_iter_free(it);
        g_variant_unref(r);
    }
    if (found) {
        player = g_dbus_proxy_new_sync(dbus, G_DBUS_PROXY_FLAGS_NONE, NULL, found, "/org/mpris/MediaPlayer2",
                                       "org.mpris.MediaPlayer2.Player", NULL, NULL);
        if (player) g_signal_connect(player, "g-properties-changed", G_CALLBACK(read_player), NULL);
        g_free(found);
    }
    read_player();
}

static void names_changed(GDBusConnection *bus, const char *s, const char *p, const char *i, const char *sig, GVariant *args, gpointer u) {
    const char *name;
    (void)bus; (void)s; (void)p; (void)i; (void)sig; (void)u;
    g_variant_get_child(args, 0, "&s", &name);
    if (g_str_has_prefix(name, "org.mpris.MediaPlayer2.")) find_player();
}

static void seeked(GDBusConnection *bus, const char *sender, const char *p, const char *i, const char *sig, GVariant *args, gpointer u) {
    (void)bus; (void)sender; (void)p; (void)i; (void)sig; (void)args; (void)u;
    poll_position();
}

static void seek_to(double secs) {
    set_pos(secs);
    hold_until = g_get_monotonic_time() + 700000;       /* players report the old position for a moment */
    if (!player || !track_id || !g_variant_is_object_path(track_id)) return;
    g_dbus_proxy_call(player, "SetPosition", g_variant_new("(ox)", track_id, (gint64)(secs * 1e6)),
                      G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

void media_init(void (*changed)(void)) {
    redraw = changed;
    lyrics = g_array_new(FALSE, FALSE, sizeof(Line));
    dbus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!dbus) return;
    g_dbus_connection_signal_subscribe(dbus, "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged",
                                       "/org/freedesktop/DBus", NULL, 0, names_changed, NULL, NULL);
    g_dbus_connection_signal_subscribe(dbus, NULL, "org.mpris.MediaPlayer2.Player", "Seeked",
                                       "/org/mpris/MediaPlayer2", NULL, 0, seeked, NULL, NULL);
    find_player();
}

/* the lyrics were switched on or off: fetch them if they are wanted and missing */
void media_lyrics_changed(void) {
    if (lyrics_on() && lyrics && !lyrics->len && !instrumental && !loading) new_lyrics();
}

/* ---- drawing; sizes are for a widget 355 wide; without lyrics the bar and buttons move up ---- */

static void cover(cairo_t *cr, double x, double y, double s) {
    double k;
    cairo_save(cr);
    rrect(cr, x, y, s, s, 12);
    cairo_clip(cr);
    if (art) {
        k = MAX(s / gdk_pixbuf_get_width(art), s / gdk_pixbuf_get_height(art));
        cairo_translate(cr, x + (s - gdk_pixbuf_get_width(art) * k) / 2, y + (s - gdk_pixbuf_get_height(art) * k) / 2);
        cairo_scale(cr, k, k);
        gdk_cairo_set_source_pixbuf(cr, art, 0, 0);
        cairo_paint(cr);
    } else {
        cairo_set_source_rgba(cr, 0.13, 0.13, 0.15, 0.82);
        cairo_paint(cr);
        text(cr, "\xe2\x99\xab", x + s / 2, y + s / 2 - 26, 40, 400, 0.85, 0, 1);
    }
    cairo_restore(cr);
}

/* a wrapped lyric line (two rows at most); draws when cr_draw, returns its height */
static double lyric(cairo_t *cr, const char *s, double x, double y, double w, double size, int weight, double alpha, int draw) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string(UI_FONT);
    int tw, th;
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_font_description_set_weight(f, weight);
    pango_layout_set_font_description(l, f);
    pango_layout_set_text(l, *s ? s : " ", -1);
    pango_layout_set_width(l, w * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_height(l, -2);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_get_pixel_size(l, &tw, &th);
    if (draw) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0.30 * alpha);
        cairo_move_to(cr, x, y + 1);
        pango_cairo_show_layout(cr, l);
        cairo_set_source_rgba(cr, 1, 1, 1, alpha);
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, l);
    }
    pango_font_description_free(f);
    g_object_unref(l);
    return th;
}

static void draw_lyrics(cairo_t *cr, double x, double y, double w, double h) {
    double pos = now_pos(), mid, cur_h, yy;
    int i, cur = -1, n = lyrics ? (int)lyrics->len : 0;
    if (!n) {
        const char *s = !player || !title || !*title ? "" : loading ? "Looking for lyrics\xe2\x80\xa6"
                        : instrumental ? "\xe2\x99\xaa Instrumental" : failed ? "Could not reach the lyrics server" : "No lyrics found";
        text(cr, s, x + w / 2, y + h / 2 - 9, 13.5, 500, 0.55, 0, 1);
        return;
    }
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    if (!synced) {                                      /* no timing: scroll with the wheel */
        for (i = plain_scroll, yy = y; i < n && yy < y + h; i++)
            yy += lyric(cr, g_array_index(lyrics, Line, i).s, x, yy, w, 13.5, 500, 0.85, 1) + 3;
        cairo_restore(cr);
        return;
    }
    cur = line_at(pos);
    i = MAX(cur, 0);
    cur_h = lyric(cr, g_array_index(lyrics, Line, i).s, x, 0, w, 17, 700, 1, 0);
    mid = y + h * 0.42 - cur_h / 2;
    lyric(cr, g_array_index(lyrics, Line, i).s, x, mid, w, 17, 700, cur < 0 ? 0.45 : 1, 1);
    for (i = MAX(cur, 0) + 1, yy = mid + cur_h + 6; i < n && yy < y + h; i++)
        yy += lyric(cr, g_array_index(lyrics, Line, i).s, x, yy, w, 13.5, 500, 0.45, 1) + 5;
    for (i = cur - 1, yy = mid - 6; i >= 0 && yy > y; i--) {
        double lh = lyric(cr, g_array_index(lyrics, Line, i).s, x, 0, w, 13.5, 500, 1, 0);
        yy -= lh;
        if (yy < y) break;                              /* no half lines at the top */
        lyric(cr, g_array_index(lyrics, Line, i).s, x, yy, w, 13.5, 500, 0.35, 1);
        yy -= 5;
    }
    cairo_restore(cr);
}

static void clock_text(char *out, size_t n, double s) {
    int t = (int)MAX(s, 0);
    if (t >= 3600) g_snprintf(out, n, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    else g_snprintf(out, n, "%d:%02d", t / 60, t % 60);
}

static void tri(cairo_t *cr, double x, double y, double s, int dir) {
    cairo_move_to(cr, x - s * 0.45 * dir, y - s / 2);
    cairo_line_to(cr, x + s * 0.55 * dir, y);
    cairo_line_to(cr, x - s * 0.45 * dir, y + s / 2);
    cairo_close_path(cr);
    cairo_fill(cr);
}

void media_draw(cairo_t *cr, double x, double y, double width) {
    double k = width / 355.0, bx = x + 15, bw = width - 30, frac, pos = now_pos(), cy = y + BTN_Y;
    char a[16], b[16];
    glass(cr, x, y, width, media_height(), 24, 0.20);
    cover(cr, x + 15, y + 15, 90);
    text(cr, title && *title ? title : "Not Playing", x + 118, y + 36, 17, 600, 0.97, width - 133, 0);
    text(cr, artist && *artist ? artist : "Open a music app", x + 118, y + 60, 13.5, 500, 0.65, width - 133, 0);
    text(cr, album ? album : "", x + 118, y + 79, 11.5, 500, 0.45, width - 133, 0);
    if (lyrics_on()) draw_lyrics(cr, x + 18, y + LY_TOP, width - 36, LY_BOT - LY_TOP);

    frac = length > 0 ? CLAMP(pos / length, 0, 1) : 0;
    rrect(cr, bx, y + BAR_Y, bw, dragging ? 7 : 5, 4);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.22);
    cairo_fill(cr);
    if (frac > 0) {
        rrect(cr, bx, y + BAR_Y, MAX(bw * frac, 5), dragging ? 7 : 5, 4);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.92);
        cairo_fill(cr);
    }
    if (length > 0) {
        cairo_arc(cr, bx + bw * frac, y + BAR_Y + (dragging ? 3.5 : 2.5), dragging ? 8 : 6, 0, 2 * G_PI);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_fill(cr);
    }
    clock_text(a, sizeof a, pos);
    clock_text(b, sizeof b, length);
    text(cr, length > 0 ? a : "-:--", bx, y + BAR_Y + 12, 11, 600, dragging ? 0.97 : 0.60, 0, 0);
    text(cr, length > 0 ? b : "-:--", bx + bw, y + BAR_Y + 12, 11, 600, 0.60, 0, 2);

    cairo_set_source_rgba(cr, 1, 1, 1, player ? 0.95 : 0.45);
    tri(cr, x + 101 * k, cy, 15, -1); tri(cr, x + 114 * k, cy, 15, -1);
    if (playing()) {
        cairo_rectangle(cr, x + 177 * k - 7, cy - 10, 5, 20);
        cairo_rectangle(cr, x + 177 * k + 3, cy - 10, 5, 20);
        cairo_fill(cr);
    } else tri(cr, x + 177 * k, cy, 20, 1);
    tri(cr, x + 242 * k, cy, 15, 1); tri(cr, x + 255 * k, cy, 15, 1);

    /* lyrics switch: three lines of text, lit when on */
    if (lyrics_on()) {
        rrect(cr, x + 17, cy - 15, 32, 30, 9);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.22);
        cairo_fill(cr);
    }
    cairo_set_source_rgba(cr, 1, 1, 1, lyrics_on() ? 0.97 : 0.45);
    rrect(cr, x + 24, cy - 7, 18, 2.5, 1.2);
    rrect(cr, x + 24, cy - 1, 13, 2.5, 1.2);
    rrect(cr, x + 24, cy + 5, 16, 2.5, 1.2);
    cairo_fill(cr);
}

/* ---- input; x, y are relative to the widget ---- */
static double bar_time(double x, double width) { return CLAMP((x - 15) / (width - 30), 0, 1) * length; }

static gboolean toggle_lyrics(gpointer u) {
    (void)u;
    cfg_set_bool("widgets.lyrics", !lyrics_on());
    widgets_reload();                       /* the widget changes height */
    return G_SOURCE_REMOVE;
}

void media_press(double x, double y, double width) {
    double k = width / 355.0;
    const char *m = NULL;
    if (fabs(x - 33) < 20 && fabs(y - BTN_Y) <= 20) { g_idle_add(toggle_lyrics, NULL); return; }   /* not from inside the click */
    if (!player) return;
    if (y >= BAR_Y - 11 && y <= BAR_Y + 15 && length > 0) {
        dragging = 1;
        drag_pos = bar_time(x, width);
        redraw();
        return;
    }
    if (fabs(y - BTN_Y) > 20) return;
    if (fabs(x - 107 * k) < 28) m = "Previous";
    else if (fabs(x - 177 * k) < 28) m = "PlayPause";
    else if (fabs(x - 249 * k) < 28) m = "Next";
    if (m) g_dbus_proxy_call(player, m, NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

void media_drag(double x, double width) {
    if (!dragging) return;
    drag_pos = bar_time(x, width);
    redraw();
}

void media_release(double x, double width) {
    if (!dragging) return;
    dragging = 0;
    seek_to(bar_time(x, width));
    redraw();
}

void media_scroll(double y, int dir) {
    if (!lyrics_on() || synced || !lyrics || !lyrics->len || y < LY_TOP || y > LY_BOT) return;
    plain_scroll = CLAMP(plain_scroll + dir * 2, 0, (int)lyrics->len - 1);
    redraw();
}
