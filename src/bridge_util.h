/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BRIDGE_UTIL_H
#define BRIDGE_UTIL_H

#include <glib.h>

gboolean ncs_conn_type_is_bridge(const char *conn_type);

/* True for Linux/Docker-style bridge interface names (br-*, docker0, …). */
gboolean ncs_iface_looks_like_bridge(const char *iface);

/* Short label for list/tiles (no port dump). Caller frees. */
char *ncs_bridge_describe_short(const char *iface);

/* Scope id for bridge list (e.g. "docker/cicc"). Caller frees; NULL if none. */
char *ncs_bridge_scope(const char *iface);

/* Longer description (purpose · ports). Caller frees. */
char *ncs_bridge_describe(const char *iface);

/* Extra inspector rows (kind, docker net, ports, sysfs). Caller frees with
 * ncs_prop_rows_free from conn_props.h — rows use the same NcsPropRow layout. */
/* include_stp_timing: sysfs STP timing rows (skip when NM bridge settings already shown). */
GPtrArray *ncs_bridge_prop_rows(const char *iface, gboolean include_stp_timing);

#endif /* BRIDGE_UTIL_H */
