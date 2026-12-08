/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef GROUPS_H
#define GROUPS_H

#include <glib.h>

typedef struct {
    char *id;
    char *name;
    gint order;      /* priority: lower number = higher priority */
    char *color;     /* #RRGGBB or NULL */
    char *icon_name; /* theme icon, or NULL */
    char *icon_path; /* custom file path, or NULL */
    GPtrArray *members; /* char* uuids */
} NcsGroup;

typedef struct {
    GPtrArray *groups; /* NcsGroup* */
} NcsGroups;

void ncs_groups_init(NcsGroups *g);
void ncs_groups_clear(NcsGroups *g);
gboolean ncs_groups_load(NcsGroups *g, GError **error);
gboolean ncs_groups_save(const NcsGroups *g, GError **error);

NcsGroup *ncs_groups_add(NcsGroups *g, const char *name);
gboolean ncs_groups_rename(NcsGroups *g, const char *id, const char *name);
gboolean ncs_groups_remove(NcsGroups *g, const char *id);
NcsGroup *ncs_groups_find(NcsGroups *g, const char *id);

void ncs_group_add_member(NcsGroup *group, const char *uuid);
void ncs_group_remove_member(NcsGroup *group, const char *uuid);
gboolean ncs_group_has_member(const NcsGroup *group, const char *uuid);

/* True if uuid appears in any user group. */
gboolean ncs_groups_is_assigned(const NcsGroups *g, const char *uuid);

/* Group containing uuid with highest priority (lowest order). NULL if none. */
NcsGroup *ncs_groups_primary_for_uuid(const NcsGroups *g, const char *uuid);

/* Sort groups array by order ascending (in place). */
void ncs_groups_sort_by_order(NcsGroups *g);

/* Normalize to #RRGGBB or NULL. Caller frees. */
char *ncs_group_normalize_color(const char *color);

#endif /* GROUPS_H */
