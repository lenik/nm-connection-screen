/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef UI_CONNECTIONS_PRIVATE_H
#define UI_CONNECTIONS_PRIVATE_H

#include "app.h"

/* ui_conn_list.c */
GtkWidget *ui_conn_list_row(AppState *app, const NcsConnInfo *info, guint uses);
void ui_conn_list_update_header(AppState *app);
GtkWidget *ui_conn_list_build(AppState *app, GtkWidget *page);

/* ui_connections.c */
GtkWidget *ui_find_icon_board(AppState *app);
GtkWidget *ui_find_list_box(AppState *app);
guint64 ui_conn_recent_ts(AppState *app, const NcsConnInfo *info);
gboolean ui_conn_is_wifi(const NcsConnInfo *info);
void ui_apply_conn_dim_classes(GtkWidget *widget, AppState *app, const NcsConnInfo *info);
char *ui_safe_conn_name(const char *id);
char *ui_format_last_used(guint64 ts, guint64 now);
char *ui_format_conn_type_label(const char *type);
char *ui_format_rate_kbps(guint32 rate_kbps);
void ui_clear_box_children(GtkWidget *box);
void ui_connections_reload_items(AppState *app);
/* Toggle user-hidden mark; reloads UI. Returns new hidden state. */
gboolean ui_conn_toggle_hidden(AppState *app, const char *uuid);

/* ui_conn_card.c */
void ui_set_card_icon(GtkImage *image, AppState *app, const NcsConnInfo *info);
GtkWidget *ui_make_icon_with_badges(GtkWidget *icon, gboolean autoconnect, gboolean favorite,
                                    int badge_px);
void ui_conn_install_gestures(GtkWidget *widget, AppState *app,
                              const NcsConnInfo *info, guint uses);
GtkWidget *ui_conn_icon_tile(AppState *app, const NcsConnInfo *info, guint uses);

/* ui_conn_menu.c */
GtkWidget *ui_ctx_menu_row(const char *label, const char *icon_name, const char *icon_path,
                           const char *action_name, GVariant *target);
GtkWidget *ui_ctx_menu_separator(void);

/* ui_wifi_qr.c */
void ui_wifi_qr_schedule(AppState *app, const char *uuid, const char *id);

/* ui_sidebar.c */
void ui_sidebar_begin_group(AppState *app, const char *uuid);

/* ui_group_editor.c */
void ui_group_editor_reload(AppState *app);

/* ui_style_menu.c */
void ui_ensure_swatch_base_css(void);
void ui_apply_group_color_class(GtkWidget *widget, const char *hex);
void ui_apply_conn_group_color(GtkWidget *widget, AppState *app, const NcsConnInfo *info);
void ui_group_colors_retheme(AppState *app);
void ui_prepare_themed_dialog(GtkWidget *dialog);

/* ui_inspector.c */
void ui_conn_pick_icon(AppState *app, const char *uuid);

#endif /* UI_CONNECTIONS_PRIVATE_H */
