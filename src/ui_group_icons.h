/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef UI_GROUP_ICONS_H
#define UI_GROUP_ICONS_H

#include "app.h"

typedef struct {
    AppState *app;
    char *group_id;
} GroupEditCtx;

/* ui_group_editor.c */
GtkWidget *ui_find_group_bar(AppState *app);
void ui_group_edit_ctx_free(gpointer p);

/* ui_group_icons.c */
void ui_clear_stock_icon_popover(GtkWidget *bar);
void ui_group_icon_picker_open(GtkWidget *anchor, GroupEditCtx *ctx);

#endif /* UI_GROUP_ICONS_H */
