/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef APP_SIDEBAR_H
#define APP_SIDEBAR_H

#include "app.h"

/* Height-fit priority (lower = keep longer when the pane is short). */
enum {
    NCS_FIT_EXIT = 0,
    NCS_FIT_WIRELESS = 1,
    NCS_FIT_WIRED = 2,
    NCS_FIT_FAVORITES = 3,
    NCS_FIT_GROUPS = 4,
    NCS_FIT_FREQUENT = 5,
    NCS_FIT_LOCALE = 6, /* Shortcuts (footer); historically called locale */
    NCS_FIT_HISTORY = 7,
    NCS_FIT_VPN = 8,
    NCS_FIT_WIFISCAN = 9,
    NCS_FIT_OTHER = 10,
    NCS_FIT_THEME = 11, /* Style (footer) */
    NCS_FIT_BLUETOOTH = 12,
    NCS_FIT_BRIDGE = 13,
    NCS_FIT_ALL = 14,
    NCS_FIT_ABOUT = 15,
    NCS_FIT_BRAND = 16
};

void app_sidebar_build(AppState *app);
void app_sidebar_clip_lock_hadj(AppState *app);
void app_sidebar_sync_rail_width(AppState *app);
void app_sidebar_tag_fit(GtkWidget *w, const char *key, int prio, int sub, const char *kind,
                         const char *section);
void app_sidebar_queue_fit(AppState *app);
void app_sidebar_install_fit_watch(AppState *app);

#endif /* APP_SIDEBAR_H */
