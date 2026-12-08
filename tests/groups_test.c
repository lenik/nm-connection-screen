/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "groups.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect_true(const char *name, int cond) {
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", name);
        failures++;
    }
}

int main(void) {
    NcsGroups g;
    ncs_groups_init(&g);

    NcsGroup *home = ncs_groups_add(&g, "Home");
    expect_true("add", home && home->id && strcmp(home->name, "Home") == 0);

    ncs_group_add_member(home, "uuid-1");
    ncs_group_add_member(home, "uuid-1");
    expect_true("member once", home->members->len == 1);
    expect_true("has member", ncs_group_has_member(home, "uuid-1"));
    expect_true("assigned", ncs_groups_is_assigned(&g, "uuid-1"));
    expect_true("unassigned", !ncs_groups_is_assigned(&g, "uuid-2"));

    ncs_groups_rename(&g, home->id, "House");
    expect_true("rename", strcmp(home->name, "House") == 0);

    NcsGroup *work = ncs_groups_add(&g, "Work");
    work->order = 0;
    home->order = 5;
    ncs_group_add_member(work, "uuid-1");
    home->color = g_strdup("#112233");
    work->color = g_strdup("#AABBCC");
    NcsGroup *prim = ncs_groups_primary_for_uuid(&g, "uuid-1");
    expect_true("primary lowest order", prim == work);
    {
        char *c = ncs_group_normalize_color("#aBc");
        expect_true("normalize 3", c && strcmp(c, "#AABBCC") == 0);
        g_free(c);
    }

    NcsGroup *zeta = ncs_groups_add(&g, "zeta");
    NcsGroup *Alpha = ncs_groups_add(&g, "Alpha");
    zeta->order = 3;
    Alpha->order = 3;
    ncs_groups_sort_by_order(&g);
    expect_true("sort by priority then name", g.groups->len >= 4);
    {
        /* Among order==3, Alpha before zeta (case-insensitive). */
        int ai = -1, zi = -1;
        for (guint i = 0; i < g.groups->len; i++) {
            NcsGroup *gr = g_ptr_array_index(g.groups, i);
            if (gr == Alpha) {
                ai = (int)i;
            }
            if (gr == zeta) {
                zi = (int)i;
            }
        }
        expect_true("alpha before zeta", ai >= 0 && zi >= 0 && ai < zi);
        expect_true("work first by priority", g_ptr_array_index(g.groups, 0) == work);
    }

    char *id = g_strdup(home->id);
    expect_true("remove", ncs_groups_remove(&g, id));
    expect_true("gone", ncs_groups_find(&g, id) == NULL);
    g_free(id);

    ncs_groups_clear(&g);
    return failures == 0 ? 0 : 1;
}
