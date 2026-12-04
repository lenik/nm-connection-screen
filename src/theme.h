/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef THEME_H
#define THEME_H

#include <glib.h>

typedef enum {
    NCS_THEME_GROUP_MINOR = 0,
    NCS_THEME_GROUP_VIBE,
    NCS_THEME_GROUP_COUNTRY,
} NcsThemeGroup;

typedef struct {
    const char *id;
    const char *label;
    NcsThemeGroup group;
    /* Hex colors with leading #. */
    const char *bg;
    const char *surface;
    const char *surface2;
    const char *ink;
    const char *muted;
    const char *accent;
    const char *accent2;
    const char *ok;
    const char *border;
    const char *sidebar;
    gboolean dark;
} NcsTheme;

const NcsTheme *ncs_themes(guint *n_out);
const NcsTheme *ncs_theme_find(const char *id);
char *ncs_theme_normalize(const char *name);
const char *ncs_theme_group_label(NcsThemeGroup group);

/* Build CSS for GTK CssProvider. Caller frees. */
char *ncs_theme_css(const NcsTheme *theme);

#endif /* THEME_H */
