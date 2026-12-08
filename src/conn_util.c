/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "bridge_util.h"

#include <bas/locale/i18n.h>

#include <string.h>

char *ncs_normalize_group_token(const char *token) {
    if (!token || !*token) {
        return g_strdup("all");
    }
    if (g_ascii_strcasecmp(token, "all") == 0) {
        return g_strdup("all");
    }
    if (g_ascii_strcasecmp(token, "wireless") == 0 || g_ascii_strcasecmp(token, "wifi") == 0 ||
        g_ascii_strcasecmp(token, "wi-fi") == 0) {
        return g_strdup("wireless");
    }
    if (g_ascii_strcasecmp(token, "wired") == 0 || g_ascii_strcasecmp(token, "ethernet") == 0 ||
        g_ascii_strcasecmp(token, "cable") == 0) {
        return g_strdup("wired");
    }
    if (g_ascii_strcasecmp(token, "vpn") == 0 || g_ascii_strcasecmp(token, "wireguard") == 0) {
        return g_strdup("vpn");
    }
    if (g_ascii_strcasecmp(token, "bridge") == 0 || g_ascii_strcasecmp(token, "bridges") == 0) {
        return g_strdup("bridge");
    }
    if (g_ascii_strcasecmp(token, "bluetooth") == 0 || g_ascii_strcasecmp(token, "bt") == 0) {
        return g_strdup("bluetooth");
    }
    if (g_ascii_strcasecmp(token, "other") == 0) {
        return g_strdup("other");
    }
    if (g_ascii_strcasecmp(token, "favorites") == 0 ||
        g_ascii_strcasecmp(token, "favourite") == 0 ||
        g_ascii_strcasecmp(token, "favourites") == 0) {
        return g_strdup("favorites");
    }
    if (g_ascii_strcasecmp(token, "frequent") == 0) {
        return g_strdup("frequent");
    }
    if (g_ascii_strcasecmp(token, "ungrouped") == 0) {
        return g_strdup("ungrouped");
    }
    if (g_ascii_strcasecmp(token, "history") == 0 || g_ascii_strcasecmp(token, "archive") == 0) {
        return g_strdup("history");
    }
    return g_ascii_strdown(token, -1);
}

static gboolean type_is_vpn_like(const char *t) {
    if (!t || !*t) {
        return FALSE;
    }
    return g_str_has_prefix(t, "vpn") || g_str_has_prefix(t, "wireguard") ||
           g_str_has_prefix(t, "amneziawg") || strcmp(t, "amneziawg") == 0 ||
           g_ascii_strcasecmp(t, "awg") == 0;
}

gboolean ncs_conn_type_is_other_system(const char *conn_type) {
    const char *t = conn_type ? conn_type : "";
    if (!*t) {
        return FALSE;
    }
    if (ncs_conn_type_is_bridge(t)) {
        return FALSE; /* Bridges have their own filter group. */
    }
    /* Bonds, tunnels, loopback, etc. (bridges excluded). */
    static const char *const prefixes[] = {
        "bond", "team", "vlan", "tun", "tap", "ip-tunnel", "ip_tunnel",
        "macvlan", "macsec", "vxlan", "dummy", "loopback", "ovs", "vrf", "veth",
        "wimax", "adsl", "pppoe", "ppp", "infiniband", "olpc-mesh", "wpan",
        "6lowpan", "hsr", "ipvlan", "generic", NULL};
    for (guint i = 0; prefixes[i]; i++) {
        if (g_str_has_prefix(t, prefixes[i]) || strcmp(t, prefixes[i]) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

gboolean ncs_conn_type_matches_group(const char *conn_type, const char *group_id) {
    if (!group_id || strcmp(group_id, "all") == 0) {
        return TRUE;
    }
    const char *t = conn_type ? conn_type : "";
    if (strcmp(group_id, "wireless") == 0) {
        return g_str_has_prefix(t, "802-11-wireless") || strcmp(t, "wifi") == 0;
    }
    if (strcmp(group_id, "wired") == 0) {
        return g_str_has_prefix(t, "802-3-ethernet") || strcmp(t, "ethernet") == 0;
    }
    if (strcmp(group_id, "vpn") == 0) {
        return type_is_vpn_like(t);
    }
    if (strcmp(group_id, "bridge") == 0) {
        return ncs_conn_type_is_bridge(t);
    }
    if (strcmp(group_id, "bluetooth") == 0) {
        return g_str_has_prefix(t, "bluetooth");
    }
    if (strcmp(group_id, "other") == 0) {
        if (ncs_conn_type_is_other_system(t)) {
            return TRUE;
        }
        return !ncs_conn_type_matches_group(conn_type, "wireless") &&
               !ncs_conn_type_matches_group(conn_type, "wired") &&
               !ncs_conn_type_matches_group(conn_type, "vpn") &&
               !ncs_conn_type_matches_group(conn_type, "bridge") &&
               !ncs_conn_type_matches_group(conn_type, "bluetooth");
    }
    return FALSE;
}

const char *ncs_state_label(NcsConnState state) {
    switch (state) {
    case NCS_CONN_STATE_ACTIVATED:
        return _("Connected");
    case NCS_CONN_STATE_ACTIVATING:
        return _("Connecting");
    case NCS_CONN_STATE_DEACTIVATING:
        return _("Disconnecting");
    case NCS_CONN_STATE_DISCONNECTED:
        return _("Disconnected");
    default:
        return _("Unknown");
    }
}
