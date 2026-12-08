/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef UI_CONN_CARD_H
#define UI_CONN_CARD_H

#include "app.h"

typedef struct {
    AppState *app;
    char *uuid;
    char *id;
    char *type;
    NcsConnState state;
    guint uses;
    gboolean autoconnect;
    gboolean available;
    char *ssid;
    /* Touch tap vs scroll: connect only on release if finger barely moved. */
    double press_x;
    double press_y;
    gboolean touch_armed;
    gboolean touch_moved;
} CardCtx;

/* ui_conn_card.c */
void ui_card_activate(CardCtx *ctx);
void ui_card_select(CardCtx *ctx, GtkWidget *widget);

/* ui_conn_menu.c */
void ui_conn_menu_popup(CardCtx *ctx, GtkWidget *anchor, gdouble x, gdouble y);

#endif /* UI_CONN_CARD_H */
