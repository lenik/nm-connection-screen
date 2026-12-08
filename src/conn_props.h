/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef CONN_PROPS_H
#define CONN_PROPS_H

#include "nm_backend.h"

#include <glib.h>

typedef struct {
    char *key;
    char *value;
} NcsPropRow;

/* Extra property rows for the inspector / details (beyond basic NcsConnInfo).
 * Caller frees with ncs_prop_rows_free. */
GPtrArray *ncs_conn_props_collect(NcsNmBackend *backend, const NcsConnInfo *info);
void ncs_prop_rows_free(GPtrArray *rows);

#endif /* CONN_PROPS_H */
