#ifndef GLASSD_COMMON_H
#define GLASSD_COMMON_H
#include <gtk/gtk.h>
#include <gtk-layer-shell.h>
#include <json-glib/json-glib.h>
#include <gio/gdesktopappinfo.h>
#include <math.h>
#include <string.h>

#define UI_FONT "Open Runde, Inter, sans-serif"

/* draw.c */
void rrect(cairo_t *cr, double x, double y, double w, double h, double r);
void glass(cairo_t *cr, double x, double y, double w, double h, double r, double tint);
void text(cairo_t *cr, const char *s, double x, double y, double size, int weight, double alpha, double maxw, int align);
GtkWidget *layer_window(const char *ns, GdkMonitor *mon, GtkLayerShellLayer layer);
void input_rect(GtkWidget *win, int x, int y, int w, int h);
char *hypr(const char *request);
JsonNode *hypr_json(const char *request);
void hypr_dispatch(const char *lua);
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
GList *notify_history(void);   /* list of char* "summary\nbody", newest first */
void spot_toggle(void);
#endif
