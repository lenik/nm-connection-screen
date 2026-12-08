/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef WINDOW_GEOM_H
#define WINDOW_GEOM_H

#include "app.h"

void ncs_window_geom_connect(AppState *app);
void ncs_window_apply_fullscreen_chrome(AppState *app);
void ncs_window_geom_capture(AppState *app);
void ncs_window_geom_apply(AppState *app);
void ncs_window_geom_on_mode_change(AppState *app, gboolean was_compact, gboolean now_compact);

#endif /* WINDOW_GEOM_H */
