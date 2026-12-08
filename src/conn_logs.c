/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "conn_logs.h"
#include "commons.h"

#include <stdio.h>
#include <string.h>

static char *conn_log_safe_uuid(const char *uuid) {
    char *safe = g_strdup(uuid ? uuid : "");
    for (char *p = safe; *p; p++) {
        if (!(g_ascii_isalnum(*p) || *p == '-' || *p == '_')) {
            *p = '_';
        }
    }
    return safe;
}

char *ncs_conn_log_path(const char *uuid) {
    char *logs_dir = ncs_cache_path("logs");
    ncs_ensure_dir(logs_dir, NULL);
    char *safe = conn_log_safe_uuid(uuid);
    char *file = g_strdup_printf("%s.log", safe);
    char *path = g_build_filename(logs_dir, file, NULL);
    g_free(safe);
    g_free(file);
    g_free(logs_dir);
    return path;
}

static gint cmp_log_line_ptrs(gconstpointer a, gconstpointer b, gpointer user_data) {
    (void)user_data;
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return g_strcmp0(sa, sb);
}

void ncs_conn_log_sort_ascending(GString *s) {
    if (!s || s->len == 0) {
        return;
    }
    char **lines = g_strsplit(s->str, "\n", -1);
    guint n = 0;
    while (lines[n]) {
        n++;
    }
    if (n > 0 && lines[n - 1] && lines[n - 1][0] == '\0') {
        g_free(lines[n - 1]);
        lines[n - 1] = NULL;
        n--;
    }
    if (n > 1) {
        g_sort_array(lines, n, sizeof(char *), cmp_log_line_ptrs, NULL);
    }
    g_string_truncate(s, 0);
    for (guint i = 0; i < n; i++) {
        if (lines[i] && *lines[i]) {
            g_string_append(s, lines[i]);
            g_string_append_c(s, '\n');
        }
    }
    g_strfreev(lines);
}

GString *ncs_conn_log_load(const char *uuid) {
    GString *s = g_string_new(NULL);
    if (!uuid || !*uuid) {
        return s;
    }
    char *path = ncs_conn_log_path(uuid);
    gchar *contents = NULL;
    gsize len = 0;
    if (g_file_get_contents(path, &contents, &len, NULL) && contents && len > 0) {
        g_string_append_len(s, contents, (gssize)len);
        ncs_conn_log_sort_ascending(s);
    }
    g_free(contents);
    g_free(path);
    return s;
}

void ncs_conn_log_append_file(const char *uuid, const char *line) {
    if (!uuid || !*uuid || !line) {
        return;
    }
    char *path = ncs_conn_log_path(uuid);
    FILE *fp = fopen(path, "a");
    if (fp) {
        fputs(line, fp);
        fclose(fp);
    }
    g_free(path);
}
