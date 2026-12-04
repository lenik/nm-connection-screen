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

    char *id = g_strdup(home->id);
    expect_true("remove", ncs_groups_remove(&g, id));
    expect_true("gone", ncs_groups_find(&g, id) == NULL);
    g_free(id);

    ncs_groups_clear(&g);
    return failures == 0 ? 0 : 1;
}
