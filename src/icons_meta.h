/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef ICONS_META_H
#define ICONS_META_H

#include <glib.h>

typedef struct {
    char *path;      /* custom file path, or NULL */
    char *icon_name; /* theme icon name, or NULL */
} NcsIconEntry;

typedef struct {
    GHashTable *by_uuid; /* uuid -> NcsIconEntry* */
} NcsIcons;

void ncs_icons_init(NcsIcons *icons);
void ncs_icons_clear(NcsIcons *icons);
gboolean ncs_icons_load(NcsIcons *icons, GError **error);
gboolean ncs_icons_save(const NcsIcons *icons, GError **error);

void ncs_icons_set_path(NcsIcons *icons, const char *uuid, const char *path);
void ncs_icons_set_name(NcsIcons *icons, const char *uuid, const char *icon_name);
void ncs_icons_clear_uuid(NcsIcons *icons, const char *uuid);
const NcsIconEntry *ncs_icons_get(const NcsIcons *icons, const char *uuid);

const char *ncs_default_icon_for_type(const char *connection_type);

#endif /* ICONS_META_H */
