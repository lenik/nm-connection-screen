/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef APP_WINDOW_H
#define APP_WINDOW_H

#include "app.h"

void app_window_build(AppState *app);
void app_window_refresh(AppState *app);
void app_window_toggle_unused(AppState *app);
void app_window_toggle_grouping(AppState *app);
void app_window_toggle_fullscreen(AppState *app);

#endif /* APP_WINDOW_H */
