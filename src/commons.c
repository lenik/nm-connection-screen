/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define _POSIX_C_SOURCE 200809L

#include "commons.h"

#include <errno.h>
#include <sys/stat.h>
#include <time.h>

char *ncs_config_dir(void) {
    const char *xdg = g_get_user_config_dir();
    return g_build_filename(xdg, "nm-connection-screen", NULL);
}

char *ncs_config_path(const char *filename) {
    char *dir = ncs_config_dir();
    char *path = g_build_filename(dir, filename, NULL);
    g_free(dir);
    return path;
}

char *ncs_cache_dir(void) {
    return g_build_filename(g_get_user_cache_dir(), "nm-connection-screen", NULL);
}

char *ncs_cache_path(const char *filename) {
    char *dir = ncs_cache_dir();
    char *path = g_build_filename(dir, filename, NULL);
    g_free(dir);
    return path;
}

gboolean ncs_ensure_dir(const char *path, GError **error) {
    if (g_mkdir_with_parents(path, 0700) != 0 && errno != EEXIST) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "cannot create directory %s: %s", path, g_strerror(errno));
        return FALSE;
    }
    return TRUE;
}

char *ncs_strdup0(const char *s) {
    return s ? g_strdup(s) : NULL;
}

guint64 ncs_now_unix(void) {
    return (guint64)time(NULL);
}
