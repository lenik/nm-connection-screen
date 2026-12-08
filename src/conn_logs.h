/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef CONN_LOGS_H
#define CONN_LOGS_H

#include <glib.h>

/* Per-connection logs under ~/.cache/nm-connection-screen/logs/<uuid>.log */

char *ncs_conn_log_path(const char *uuid);
GString *ncs_conn_log_load(const char *uuid);
void ncs_conn_log_append_file(const char *uuid, const char *line);
void ncs_conn_log_sort_ascending(GString *s);

#endif /* CONN_LOGS_H */
