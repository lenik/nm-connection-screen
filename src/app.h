/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef APP_H
#define APP_H

#include "groups.h"
#include "history.h"
#include "icons_meta.h"
#include "nm_backend.h"
#include "prefs.h"
#include "theme.h"

#include <gtk/gtk.h>

typedef enum {
    NCS_VIEW_ICONS = 0,
    NCS_VIEW_LIST = 1,
} NcsViewMode;

typedef enum {
    NCS_SORT_RECENT = 0,
    NCS_SORT_NAME,
    NCS_SORT_TYPE,
    NCS_SORT_SCOPE,
    NCS_SORT_STATE,
    NCS_SORT_SIGNAL,
    NCS_SORT_PHY,
    NCS_SORT_RATE,
    NCS_SORT_USES,
} NcsSortColumn;

/* List-view column width slots (px); 0 ⇒ built-in default. */
enum {
    NCS_LIST_COL_ICON = 0,
    NCS_LIST_COL_NAME,
    NCS_LIST_COL_TYPE,
    NCS_LIST_COL_SCOPE,
    NCS_LIST_COL_STATE,
    NCS_LIST_COL_SIGNAL,
    NCS_LIST_COL_PHY,
    NCS_LIST_COL_RATE,
    NCS_LIST_COL_RECENT,
    NCS_LIST_COL_USES,
    NCS_LIST_COL_COUNT
};

typedef struct AppState AppState;

struct AppState {
    GtkApplication *gtk_app;
    GtkWindow *window;
    GtkStack *stack;
    GtkWidget *refresh_btn;
    GtkWidget *zoom_out_btn;
    GtkWidget *zoom_reset_btn;
    GtkWidget *zoom_in_btn;
    GtkWidget *right_pane_btn;
    GtkWidget *show_all_btn;
    GtkWidget *grouping_btn;
    GtkWidget *view_icons_btn;
    GtkWidget *view_list_btn;
    GtkWidget *menu_btn;
    GtkWidget *status_bar;
    GtkWidget *status_label;   /* left: selection / verbose messages */
    GtkWidget *status_work;    /* right: busy spinner / work icon */
    GtkWidget *window_overlay; /* root overlay: paned + ctx-menu dismiss shield */
    GtkWidget *ctx_dismiss;    /* transparent overlay while context menu is open */
    GtkWidget *paned;          /* left sidebar | content */
    GtkWidget *content_paned;  /* main | right inspector */
    GtkWidget *right_pane;
    GtkWidget *right_props_box;
    GtkWidget *inspector_split; /* properties | log, vertical */
    gboolean inspector_split_ratio_set;
    GtkWidget *right_log_list; /* GtkListBox of Time | Event rows */
    GtkSizeGroup *right_log_time_sg;
    GHashTable *conn_logs; /* uuid -> GString* of log text */
    GtkWidget *sidebar;        /* paned start: EXTERNAL scroll clip (min-width ≈ 0) */
    GtkWidget *sidebar_rail;   /* fixed-width menu column; hadj=0 → clip on the right */
    GtkWidget *sidebar_scroll; /* same as sidebar (scrolled clip host) */
    GtkWidget *sidebar_box;
    GtkWidget *sidebar_brand_box;
    GtkWidget *sidebar_brand_label;
    GtkWidget *sidebar_footer;     /* vertical: tools row + Exit entry */
    GtkWidget *footer_tools;       /* Style + Shortcuts icon row */
    GtkWidget *footer_style_btn;
    GtkWidget *footer_keys_btn;
    GtkWidget *footer_exit_btn; /* nav-style Exit (icon+label) */
    gboolean sidebar_compact;
    gboolean sidebar_skip_leading_sep; /* compact: hide sep under logo */
    GtkCssProvider *base_css;
    GtkCssProvider *theme_css;

    NcsNmBackend *nm;
    NcsGroups groups;
    NcsHistory history;
    NcsIcons icons;
    NcsPrefs prefs;

    gboolean fullscreen;
    gboolean once;           /* -1/--once: quit after successful connect */
    char *cli_group;         /* from -g/--group, normalized */
    char *selected_group_id; /* all|wireless|…|favorites|frequent|ungrouped|uuid */
    char *selected_uuid;     /* currently selected connection (mouse click) */
    char *selected_bssid;
    NcsViewMode view_mode;
    NcsSortColumn sort_column;
    gboolean sort_asc;
    int list_col_width[NCS_LIST_COL_COUNT]; /* 0 ⇒ default; user-resized otherwise */
    gboolean show_all_unused; /* reveal never-used / stale (>1mo) profiles */
    gboolean groups_nav_expanded; /* GROUPS sidebar section */
    gboolean draft_new_group; /* temporary sidebar name entry */
    char *draft_new_group_member_uuid; /* optional UUID to add on create */

    GtkWidget *connections_page;
    GtkWidget *scanner_page;
    GtkWidget *about_page;

    guint sample_timer;
    GHashTable *signal_series; /* bssid -> NcsSignalSeries* */
    int scanner_band;          /* 0=all 1=2.4 2=5 3=6 4=2.4+5 */
};

/* Wi-Fi scanner per-BSSID time series (owned by signal_series). */
typedef struct {
    char *ssid;
    GArray *samples; /* gint8 dBm */
} NcsSignalSeries;

typedef struct {
    gboolean fullscreen;
    gboolean compact;     /* -c: start with icon-only menu pane */
    gboolean large_icons; /* -l/--large: larger UI font + chrome icons */
    gboolean once;        /* -1/--once: quit after one successful connect */
    char *group; /* owned by caller until app_run copies */
} AppRunOpts;

int app_run(int argc, char **argv, const AppRunOpts *opts);

void app_persist_all(AppState *app);
void app_show_status(AppState *app, const char *msg);
void app_set_busy(AppState *app, gboolean busy);
void app_log_line(AppState *app, const char *msg);
void app_log_line_for(AppState *app, const char *uuid, const char *msg);
void app_show_conn_log(AppState *app, const char *uuid);
void app_set_right_pane_visible(AppState *app, gboolean visible);
void ui_inspector_update(AppState *app, const NcsConnInfo *info);
GtkWidget *ui_inspector_build(AppState *app);
void app_refresh_connections(AppState *app);
void app_refresh_scanner(AppState *app);
void app_load_css(AppState *app);
void app_apply_theme(AppState *app, const char *theme_id);
void app_show_page(AppState *app, const char *page);
void app_set_view_mode(AppState *app, NcsViewMode mode);
double app_icon_zoom(const AppState *app);
void app_set_icon_zoom(AppState *app, double zoom, gboolean user);
void app_icon_zoom_step(AppState *app, int dir); /* -1 out, 0 reset, +1 in */
void app_set_large_icons(AppState *app, gboolean large, gboolean user);
int app_compact_sidebar_width(const AppState *app);
int app_expanded_sidebar_width(const AppState *app); /* full icon+label menu */
int app_sidebar_max_width(const AppState *app);      /* sash upper clamp */
int app_chrome_icon_size(const AppState *app, int base_px);
void app_window_toggle_fullscreen(AppState *app);
void app_quit(AppState *app);
void ui_style_settings_open(AppState *app);
void ui_shortcuts_open(AppState *app);
void ui_settings_open(AppState *app);
void ui_about_show(AppState *app);
GtkWidget *ui_about_build(AppState *app);
void ui_about_reload(AppState *app);
void app_sidebar_apply_mode(AppState *app);
void app_toggle_menu_labels(AppState *app);

/* Normalize CLI/UI group tokens: wireless, wifi, wired, ethernet, vpn, … */
char *ncs_normalize_group_token(const char *token);
gboolean ncs_conn_type_matches_group(const char *conn_type, const char *group_id);
gboolean ncs_conn_type_is_other_system(const char *conn_type);
const char *ncs_state_label(NcsConnState state);

GtkWidget *ui_connections_build(AppState *app);
void ui_connections_reload(AppState *app);
void ui_sidebar_reload(AppState *app);

GtkWidget *ui_scanner_build(AppState *app);
void ui_scanner_reload(AppState *app);
void ui_scanner_sample(AppState *app);

void ui_connection_detail_open(AppState *app, const NcsConnInfo *info);

#endif /* APP_H */
