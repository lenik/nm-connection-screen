/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "commons.h"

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
    char *dir = ncs_config_dir();
    expect_true("config dir", dir && strstr(dir, "nm-connection-screen") != NULL);
    g_free(dir);

    char *path = ncs_config_path("prefs.json");
    expect_true("config path", path && g_str_has_suffix(path, "prefs.json"));
    g_free(path);

    expect_true("strdup0 null", ncs_strdup0(NULL) == NULL);
    char *s = ncs_strdup0("hi");
    expect_true("strdup0", s && strcmp(s, "hi") == 0);
    g_free(s);

    expect_true("now", ncs_now_unix() > 0);
    return failures == 0 ? 0 : 1;
}
