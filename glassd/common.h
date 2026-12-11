#ifndef GLASSD_COMMON_H
#define GLASSD_COMMON_H
#include <gtk/gtk.h>
#include <gtk-layer-shell.h>
#include <json-glib/json-glib.h>
#include <gio/gdesktopappinfo.h>
#include <math.h>
#include <string.h>

#define UI_FONT "Open Runde, sans-serif"

/* draw.c */
void rrect(cairo_t *cr, double x, double y, double w, double h, double r);
void glass(cairo_t *cr, double x, double y, double w, double h, double r, double tint);
void text(cairo_t *cr, const char *s, double x, double y, double size, int weight, double alpha, double maxw, int align);
GtkWidget *layer_window(const char *ns, GdkMonitor *mon, GtkLayerShellLayer layer);
void input_rect(GtkWidget *win, int x, int y, int w, int h);
char *hypr(const char *request);
JsonNode *hypr_json(const char *request);
void hypr_dispatch(const char *what);
int hypr_is_lua(void);
void hy_focus_window(const char *addr);
void hy_focus_workspace(const char *ws);
void hy_move_window(const char *ws, int follow);
void hy_move_window_id(gint64 ws, int follow);
void hy_close(void);
void hy_exit(void);
void hy_float_toggle(void);
void hy_pin(void);
void hy_to_top(void);
void hy_maximize(void);
void hy_dpms(int on);
char *hy_dpms_cmd(int on);
void run(const char *cmd);
char *run_out(const char *cmd);
JsonNode *load_json(const char *relative_to_home);

/* config.c: ~/.config/macshell/glassd.json */
double cfg_num(const char *key, double def);
int    cfg_bool(const char *key, int def);
const char *cfg_str(const char *key, const char *def);
void   cfg_set_num(const char *key, double v);
void   cfg_set_bool(const char *key, int v);
void   cfg_set_str(const char *key, const char *v);
void   accent(double *r, double *g, double *b);
void   apply_bar(void);          /* menu bar format and tint, then reload Waybar */
void   apply_hypr(void);         /* blur and input settings, then reload Hyprland */
void   apply_css(void);

/* netmenu.c / settings.c */
void net_menu_toggle(int bluetooth);
void settings_open(const char *pane);
void about_open(void);
GtkWidget *glass_window(const char *ns, GtkWidget *child, int width, int height);
void panel_close(void);

/* media.c: the Now Playing widget */
#define MEDIA_H 322.0
void media_init(void (*changed)(void));
double media_height(void);
void media_lyrics_changed(void);
void media_draw(cairo_t *cr, double x, double y, double width);
void media_press(double x, double y, double width);
void media_drag(double x, double width);
void media_release(double x, double width);
void media_scroll(double y, int dir);

/* weather.c */
void weather_active(int on, void (*redraw)(void));
void weather_refresh(void);
void weather_nc(int on, void (*redraw)(void));     /* Notification Center's widget */
int  weather_ready(void);
void weather_draw(cairo_t *cr, double x, double y, double w, double h, double unit);   /* unit: side of a small widget */
/* widgets.c: the layout lives in ~/.config/macwidgets/settings.json, shared with MacShell */
typedef struct { const char *type, *name, *hint, *sizes; } WidgetKind;   /* sizes: any of "S", "M", "L" */
extern const WidgetKind widget_kinds[];
gboolean widgets_add(const char *type, const char *size, const char *src);   /* FALSE when there is no free place */
void widgets_remove(guint index);
void widgets_set_scale(double scale);
void widgets_edit(void);           /* Edit Widgets on the desktop */
void widgets_edit_close(void);

/* osd.c */
void osd_command(const char *what, const char *how);
int  notify_height(void);         /* room taken by banners in the top right */

/* wall.c: MshellPaper companion (video pause, timed changes, accent) and memory trimming */
void wall_init(void);
void wall_event(void);
void wall_command(const char *a, const char *b);
void trim_later(void);
void settings_restyle(void);
void settings_widgets_changed(void);

/* menu.c: glass context menu */
enum { MENU_SEP = 1, MENU_OFF = 2, MENU_CHECK = 4, MENU_HEAD = 8 };
typedef struct { const char *label; int id, flags; const char *hint; } MenuItem;
typedef void (*MenuDone)(int id, gpointer data);
void menu_popup(GdkMonitor *mon, double x, double y, int up, const MenuItem *items, int n, MenuDone cb, gpointer data, GDestroyNotify free_data);
gboolean menu_is_open(void);
void menu_popup_at_pointer(const MenuItem *items, int n, MenuDone cb, gpointer data, GDestroyNotify free_data);

/* minfx.c: genie animation when a window goes to / comes back from the Dock */
void minfx_hide(const char *addr);
void minfx_show(const char *addr, gint64 ws);
void minfx_command(const char *addr);
int  dock_icon_target(const char *cls, GdkMonitor *mon, double *x, double *y);

/* desk.c: icons of ~/Desktop */
void desk_init(void);
void desk_reload(void);
void desk_command(const char *how);

/* overview.c: Mission Control */
void overview_toggle(const char *what);

/* shot.c: screenshots and recording */
void shot_command(const char *how, const char *arg);
int  shot_recording(void);

/* power.c: battery alerts, Low Power Mode, the shutdown dialog */
void power_init(void);
int  power_low_get(void);
void power_low_set(int on);
void power_command(const char *what);

/* corners.c: hot corners and Show Desktop */
void corners_init(void);
void corners_reload(void);
void desktop_toggle(void);

/* timer.c */
int  timer_parse(const char *q, int *secs, char **label);
char *timer_describe(int secs);
void timer_start(int secs, const char *label);
GList *timer_list(void);
void timer_command(int argc, char **argv);

/* keys.c: shortcut cheat sheet */
void keys_toggle(void);

/* sound.c: Sound and Battery menus from the menu bar */
void sound_toggle(const char *what);
void sound_close(void);

/* focus.c: scheduled and full screen Do Not Disturb */
void focus_init(void);
void focus_event(void);
void focus_changed(void);
const char *focus_reason(void);
void notify_refresh(void);
void notify_hide_banners(void);

/* appmenu.c */
void appmenu_open(void);

/* stack.c: the Downloads stack in the Dock */
void stack_toggle(GdkMonitor *mon, double cx, double bottom);
void stack_close(void);
int  stack_is_open(void);
const char *stack_folder(void);

/* idle.c: display off and lock when inactive */
void idle_apply(void);
void idle_command(int argc, char **argv);

/* input.c: keyboard layouts */
typedef struct { const char *code, *name, *label; } InputSource;
extern const InputSource input_sources[];
const InputSource *input_source(const char *code);
void input_init(void);
void input_event(const char *line);
void input_menu(void);

/* quicklook.c */
void quicklook_open(const char *path);
void quicklook_close(void);
int  quicklook_is_open(void);

/* nightshift.c */
void nightshift_init(void);
int  nightshift_on(void);
void nightshift_set(int on);
void nightshift_changed(void);
void nightshift_window(double *from, double *to);

/* grab.c: colour picker and Live Text */
void color_pick(void);
void color_recent(void);
void text_grab(void);

/* privacy.c: camera and microphone dots */
void privacy_init(void);
void privacy_menu(void);
void privacy_changed(void);

/* screentime.c */
typedef struct { char *cls; double secs; } StUse;
void screentime_init(void);
void screentime_focus(const char *cls);
double screentime_day(int ago, GPtrArray **apps, double *hrs);
void screentime_clear(void);
char *screentime_format(double secs);
GDesktopAppInfo *screentime_app(const char *cls);

/* share.c: Wi-Fi as a QR code */
void share_wifi(void);
void share_close(void);

/* switcher.c */
void switcher_command(const char *how);

/* modules */
void dock_init(void);
void dock_refresh(void);
void dock_reload(void);
void widgets_init(void);
void widgets_reload(void);
void cc_toggle(void);
void notify_init(void);
int  notify_dnd_get(void);
void notify_dnd_set(int on);
void notify_clear(void);
typedef struct { guint32 id; char *app, *summary, *body, *icon; GdkPixbuf *image; gint64 time; int read; } Note;
GList *notify_history(void);   /* of Note*, newest first */
void notify_listen(void (*changed)(void));
void notify_post(const char *app, const char *icon, const char *summary, const char *body, int urgent);
void notify_seen(void);
int  notify_badge(const char *id, const char *name, const char *wmclass);
void notify_app_seen(const char *cls);
void nc_toggle(void);
void notify_forget(Note *n);
void notify_forget_app(const char *app);
int  notify_app_muted(const char *app);
void notify_mute_app(const char *app, int mute);
void notify_focus_app(const char *app);
void note_free(Note *n);
char *note_age(gint64 t);
void note_picture(cairo_t *cr, Note *n, double x, double y, double size);
/* spotlight.c: search, apps, clipboard and emoji */
void spot_init(void);            /* starts recording the clipboard */
void spot_toggle(const char *what);  /* NULL, "apps", "actions", "clip" or "emoji" */
#endif
