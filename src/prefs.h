/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef PREFS_H
#define PREFS_H

#include <glib.h>

typedef struct {
    guint frequent_days;
    guint frequent_min_count;
    gboolean auto_rescan;
    char *default_page; /* "connections" or "scanner" */
    char *view_mode;    /* "icons" or "list" */
    char *theme;        /* observer-compatible theme id */
    gint sidebar_width; /* paned position; <120 ⇒ icon-only */
    gboolean right_pane_visible;
    gint right_pane_width;
    gboolean grouping; /* when TRUE, hide grouped conns from type views */
    double icon_zoom;      /* 1.0 = default icon-view size */
    gboolean icon_zoom_user; /* TRUE once the user sets zoom explicitly */
    gboolean large_icons; /* larger UI font + menu/toolbar/button icons */
    gboolean large_icons_user; /* TRUE once user/CLI sets --large */
    gint window_width;  /* expanded (full menu) mode */
    gint window_height;
    gint window_width_compact; /* icon-only menu mode */
    gint window_height_compact;
    GPtrArray *favorites; /* char* connection uuids */
    GPtrArray *hidden;    /* char* connection uuids marked hidden */
} NcsPrefs;

void ncs_prefs_init(NcsPrefs *p);
void ncs_prefs_clear(NcsPrefs *p);
gboolean ncs_prefs_load(NcsPrefs *p, GError **error);
gboolean ncs_prefs_save(const NcsPrefs *p, GError **error);

gboolean ncs_prefs_is_favorite(const NcsPrefs *p, const char *uuid);
void ncs_prefs_set_favorite(NcsPrefs *p, const char *uuid, gboolean favorite);

gboolean ncs_prefs_is_hidden(const NcsPrefs *p, const char *uuid);
void ncs_prefs_set_hidden(NcsPrefs *p, const char *uuid, gboolean hidden);

#endif /* PREFS_H */
