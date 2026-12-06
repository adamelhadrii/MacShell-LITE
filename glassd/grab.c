/* Things taken from the screen: a colour (hyprpicker) and text (Live Text, with tesseract).
 *   glassd color [recent]   pick a colour anywhere; it is copied as hex, rgb() or hsl() (color.format) and kept
 *                           with the last 8 in color.recent, which `recent` lists to copy again
 *   glassd text             select an area; its text is copied
 * Both say what happened in a notification, the colour with a swatch of itself. */
#include "common.h"
#include <glib/gstdio.h>

static void copy(const char *s) {
    const char *argv[] = { "wl-copy", "--", s, NULL };
    GSubprocess *p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_NONE, NULL);
    if (p) g_object_unref(p);
}

static int missing(const char *prog, const char *what, const char *pkgs) {
    char *f = g_find_program_in_path(prog), *body;
    if (f) { g_free(f); return 0; }
    body = g_strdup_printf("Install it with: sudo pacman -S %s", pkgs);
    notify_post(what, "dialog-information", "Needs one more package", body, 0);
    g_free(body);
    return 1;
}

/* ───────────── colour ───────────── */

static int parse_hex(const char *h, int *r, int *g, int *b) {
    unsigned v;
    if (*h == '#') h++;
    if (strlen(h) < 6 || sscanf(h, "%6x", &v) != 1) return 0;
    *r = v >> 16 & 255; *g = v >> 8 & 255; *b = v & 255;
    return 1;
}

static char *as_format(int r, int g, int b, const char *fmt) {
    if (!strcmp(fmt, "rgb")) return g_strdup_printf("rgb(%d, %d, %d)", r, g, b);
    if (!strcmp(fmt, "hsl")) {
        double R = r / 255.0, G = g / 255.0, B = b / 255.0, mx = MAX(R, MAX(G, B)), mn = MIN(R, MIN(G, B)), h = 0, s = 0, l = (mx + mn) / 2, d = mx - mn;
        if (d > 1e-9) {
            s = d / (1 - fabs(2 * l - 1));
            h = mx == R ? fmod((G - B) / d, 6) : mx == G ? (B - R) / d + 2 : (R - G) / d + 4;
            h *= 60;
            if (h < 0) h += 360;
        }
        return g_strdup_printf("hsl(%.0f, %.0f%%, %.0f%%)", h, s * 100, l * 100);
    }
    return g_strdup_printf("#%02X%02X%02X", r, g, b);
}

/* a rounded swatch of the colour, kept by name in the cache so the notification can show it */
static char *swatch(int r, int g, int b) {
    char *dir = g_build_filename(g_get_user_cache_dir(), "glassd", "colors", NULL), *name = g_strdup_printf("%02x%02x%02x.png", r, g, b);
    char *path = g_build_filename(dir, name, NULL);
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 96, 96);
        cairo_t *cr = cairo_create(s);
        g_mkdir_with_parents(dir, 0700);
        rrect(cr, 4, 4, 88, 88, 22);
        cairo_set_source_rgb(cr, r / 255.0, g / 255.0, b / 255.0);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.35);
        cairo_set_line_width(cr, 3);
        cairo_stroke(cr);
        cairo_destroy(cr);
        cairo_surface_write_to_png(s, path);
        cairo_surface_destroy(s);
    }
    g_free(dir); g_free(name);
    return path;
}

static void remember(const char *hex) {
    char **old = g_strsplit(cfg_str("color.recent", ""), " ", -1);
    GString *s = g_string_new(hex);
    int i, n = 1;
    for (i = 0; old[i] && n < 8; i++)
        if (*old[i] && g_ascii_strcasecmp(old[i], hex)) { g_string_append_printf(s, " %s", old[i]); n++; }
    cfg_set_str("color.recent", s->str);
    g_string_free(s, TRUE);
    g_strfreev(old);
}

static void give(const char *hex) {
    int r, g, b;
    char *out, *path, *body, *alt1, *alt2;
    if (!parse_hex(hex, &r, &g, &b)) return;
    out = as_format(r, g, b, cfg_str("color.format", "hex"));
    copy(out);
    alt1 = as_format(r, g, b, "rgb"); alt2 = as_format(r, g, b, "hsl");
    path = swatch(r, g, b);
    {
        char *h = as_format(r, g, b, "hex");
        body = g_strdup_printf("Copied \xc2\xb7 %s \xc2\xb7 %s", !strcmp(out, h) ? alt1 : h, strcmp(out, alt2) ? alt2 : alt1);
        remember(h);
        g_free(h);
    }
    notify_post("Color Picker", path, out, body, 0);
    g_free(out); g_free(alt1); g_free(alt2); g_free(path); g_free(body);
}

static void picked(GObject *o, GAsyncResult *res, gpointer u) {
    char *out = NULL;
    (void)u;
    if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(o), res, &out, NULL, NULL) && out) give(g_strstrip(out));
    g_free(out);
    g_object_unref(o);
}

static void recent_picked(int id, gpointer u) {
    char **c = u;
    if (id >= 100) { static const char *f[] = { "hex", "rgb", "hsl" }; cfg_set_str("color.format", f[id - 100]); return; }
    if (id == 99) { color_pick(); return; }
    if (id > 0 && c[id - 1]) give(c[id - 1]);
}

void color_pick(void) {
    const char *argv[] = { "/bin/sh", "-c", "sleep 0.3; exec hyprpicker -f hex -b", NULL };
    GSubprocess *p;
    if (missing("hyprpicker", "Color Picker", "hyprpicker")) return;
    p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (p) g_subprocess_communicate_utf8_async(p, NULL, NULL, picked, NULL);
}

/* `glassd color recent`: the last colours, to copy again, and the format */
void color_recent(void) {
    char **c = g_strsplit(cfg_str("color.recent", ""), " ", -1);
    const char *fmt = cfg_str("color.format", "hex");
    MenuItem m[20];
    int i, n = 0;
    m[n++] = (MenuItem){ "Pick a Color\xe2\x80\xa6", 99, 0, NULL };
    m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
    m[n++] = (MenuItem){ "Recent Colors", 0, MENU_HEAD, NULL };
    for (i = 0; c[i] && i < 8; i++) if (*c[i]) m[n++] = (MenuItem){ c[i], i + 1, 0, NULL };
    if (n == 3) m[n++] = (MenuItem){ "None yet", 0, MENU_OFF, NULL };
    m[n++] = (MenuItem){ NULL, 0, MENU_SEP, NULL };
    m[n++] = (MenuItem){ "Copy as Hex", 100, !strcmp(fmt, "hex") ? MENU_CHECK : 0, NULL };
    m[n++] = (MenuItem){ "Copy as rgb()", 101, !strcmp(fmt, "rgb") ? MENU_CHECK : 0, NULL };
    m[n++] = (MenuItem){ "Copy as hsl()", 102, !strcmp(fmt, "hsl") ? MENU_CHECK : 0, NULL };
    menu_popup_at_pointer(m, n, recent_picked, c, (GDestroyNotify)g_strfreev);
}

/* ───────────── Live Text ───────────── */

/* the installed languages, English first, at most three (each one more slows it down) */
static char *langs(void) {
    char *out = run_out("tesseract --list-langs 2>/dev/null | tail -n +2"), **l = g_strsplit(out, "\n", -1);
    GString *s = g_string_new(NULL);
    int i, n = 0;
    const char *want = cfg_str("text.langs", "");
    if (*want) { g_string_assign(s, want); goto done; }
    for (i = 0; l[i]; i++) if (!strcmp(l[i], "eng")) { g_string_append(s, "eng"); n++; }
    for (i = 0; l[i] && n < 3; i++)
        if (*l[i] && strcmp(l[i], "eng") && strcmp(l[i], "osd") && strcmp(l[i], "equ") && !strchr(l[i], '/')) {
            g_string_append_printf(s, "%s%s", n ? "+" : "", l[i]); n++;
        }
done:
    g_strfreev(l); g_free(out);
    return g_string_free(s, FALSE);
}

static void read_done(GObject *o, GAsyncResult *res, gpointer u) {
    char *out = NULL;
    int ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(o), res, &out, NULL, NULL) && g_subprocess_get_exit_status(G_SUBPROCESS(o)) == 0;
    (void)u;
    if (ok && out) {
        g_strstrip(out);
        if (*out) {
            char *preview = g_utf8_substring(out, 0, MIN(g_utf8_strlen(out, -1), 140));
            int words = 0;
            char **w = g_strsplit_set(out, " \n\t", -1), *sum;
            for (int i = 0; w[i]; i++) if (*w[i]) words++;
            g_strfreev(w);
            copy(out);
            sum = g_strdup_printf("Text Copied \xc2\xb7 %d word%s", words, words == 1 ? "" : "s");
            notify_post("Live Text", "edit-copy", sum, preview, 0);
            g_free(sum); g_free(preview);
        } else notify_post("Live Text", "dialog-information", "No text found", "Try a larger area, or text with more contrast", 0);
    }
    g_free(out);
    g_object_unref(o);
}

void text_grab(void) {
    char *l, *cmd;
    GSubprocess *p;
    if (missing("tesseract", "Live Text", "tesseract tesseract-data-eng")) return;
    l = langs();
    if (!*l) { notify_post("Live Text", "dialog-information", "No language installed", "Install one with: sudo pacman -S tesseract-data-eng", 0); g_free(l); return; }
    /* twice the pixels reads small text far better; the 0.1 s lets slurp's overlay go first */
    cmd = g_strdup_printf("sleep 0.2; g=$(slurp -d -b '#00000040' -c '#ffffffd0' -w 1) || exit 1; sleep 0.1; "
                          "grim -s 2 -g \"$g\" - | tesseract stdin stdout -l %s 2>/dev/null", l);
    {
        const char *argv[] = { "/bin/sh", "-c", cmd, NULL };
        p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
        if (p) g_subprocess_communicate_utf8_async(p, NULL, NULL, read_done, NULL);
    }
    g_free(cmd); g_free(l);
}
