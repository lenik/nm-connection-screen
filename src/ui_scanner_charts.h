/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef UI_SCANNER_CHARTS_H
#define UI_SCANNER_CHARTS_H

#include "app.h"

#define NCS_SERIES_LEN 60

enum {
    NCS_BAND_ALL = 0,
    NCS_BAND_24 = 1,
    NCS_BAND_5 = 2,
    NCS_BAND_6 = 3,
    NCS_BAND_24_5 = 4,
};

gboolean ui_scanner_band_matches(int filter, const char *band);
void ui_scanner_refresh_legend(AppState *app);
void ui_scanner_draw_timeline(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                              gpointer user_data);
void ui_scanner_draw_channel(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                             gpointer user_data);

#endif /* UI_SCANNER_CHARTS_H */
