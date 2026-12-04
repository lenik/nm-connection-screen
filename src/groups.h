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
    gint order;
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

#endif /* GROUPS_H */
