/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "nm_backend_private.h"
#include "bridge_util.h"

#include <string.h>

static void enrich_bridge_info(NcsConnInfo *info) {
    if (!info) {
        return;
    }
    const char *iface = info->iface;
    if ((!iface || !*iface) && info->id && ncs_iface_looks_like_bridge(info->id)) {
        iface = info->id;
    }
    if (!iface || !*iface) {
        return;
    }
    if (!ncs_conn_type_is_bridge(info->type) && !ncs_iface_looks_like_bridge(iface)) {
        return;
    }
    if (!info->iface) {
        info->iface = g_strdup(iface);
    }
    if (!info->scope) {
        info->scope = ncs_bridge_scope(iface);
    }
    if (!info->detail) {
        /* Prefer scope on tiles; fall back to short purpose label. */
        if (info->scope && *info->scope) {
            info->detail = g_strdup(info->scope);
        } else {
            info->detail = ncs_bridge_describe_short(iface);
        }
    }
}

static void free_conn_info(gpointer p) {
    NcsConnInfo *c = p;
    if (!c) {
        return;
    }
    g_free(c->uuid);
    g_free(c->id);
    g_free(c->type);
    g_free(c->ssid);
    g_free(c->iface);
    g_free(c->detail);
    g_free(c->scope);
    g_free(c->wifi_std);
    g_free(c);
}

typedef struct {
    guint8 strength;
    char *wifi_std; /* "802.11ac", … */
} SsidRadio;

static void ssid_radio_free(gpointer p) {
    SsidRadio *r = p;
    if (!r) {
        return;
    }
    g_free(r->wifi_std);
    g_free(r);
}

/* Infer highest 802.11 letter from freq / bitrate / channel width. */
static char *wifi_std_from_ap(NMAccessPoint *ap) {
    if (!ap) {
        return NULL;
    }
    guint32 freq = nm_access_point_get_frequency(ap);       /* MHz */
    guint32 rate = nm_access_point_get_max_bitrate(ap);     /* Kb/s */
    guint32 bw = nm_access_point_get_bandwidth(ap);         /* MHz, 0 if unknown */
    gboolean is_6ghz = freq >= 5925;
    gboolean is_5ghz = freq >= 4900 && !is_6ghz;
    gboolean is_24ghz = freq > 0 && freq < 3000;
    const char *letter = NULL;

    /* Prefer wider channels / higher advertised rates for newer PHYs. */
    if (is_6ghz || bw >= 160 || rate >= 1200000) {
        letter = "ax";
    } else if (bw >= 80 || rate > 300000) {
        letter = is_24ghz ? "n" : "ac";
    } else if (bw >= 40 || rate > 54000) {
        letter = "n";
    } else if (rate > 11000) {
        letter = is_5ghz ? "a" : "g";
    } else if (is_24ghz) {
        letter = "b";
    } else if (is_5ghz) {
        letter = "a";
    }
    if (!letter) {
        return NULL;
    }
    return g_strdup_printf("802.11%s", letter);
}

static int wifi_std_rank(const char *std) {
    if (!std) {
        return 0;
    }
    if (strstr(std, "ax")) {
        return 6;
    }
    if (strstr(std, "ac")) {
        return 5;
    }
    if (strstr(std, "n")) {
        return 4;
    }
    if (strstr(std, "g")) {
        return 3;
    }
    if (strstr(std, "a")) {
        return 2;
    }
    if (strstr(std, "b")) {
        return 1;
    }
    return 0;
}

/* SSID → best radio snapshot (strongest AP; keep highest PHY seen). */
static GHashTable *collect_visible_ssid_radios(NcsNmBackend *backend) {
    GHashTable *ssids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, ssid_radio_free);
    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        if (!NM_IS_DEVICE_WIFI(dev)) {
            continue;
        }
        const GPtrArray *aps = nm_device_wifi_get_access_points(NM_DEVICE_WIFI(dev));
        for (guint j = 0; j < aps->len; j++) {
            NMAccessPoint *ap = g_ptr_array_index(aps, j);
            char *ssid = ncs_nm_ssid_from_bytes(nm_access_point_get_ssid(ap));
            if (!ssid || !*ssid) {
                g_free(ssid);
                continue;
            }
            guint8 strength = nm_access_point_get_strength(ap);
            char *std = wifi_std_from_ap(ap);
            SsidRadio *prev = g_hash_table_lookup(ssids, ssid);
            if (!prev) {
                SsidRadio *r = g_new0(SsidRadio, 1);
                r->strength = strength;
                r->wifi_std = std;
                g_hash_table_insert(ssids, ssid, r);
                continue;
            }
            if (strength > prev->strength) {
                prev->strength = strength;
            }
            if (wifi_std_rank(std) > wifi_std_rank(prev->wifi_std)) {
                g_free(prev->wifi_std);
                prev->wifi_std = std;
            } else {
                g_free(std);
            }
            g_free(ssid);
        }
    }
    return ssids;
}

static gboolean ethernet_device_ready(NcsNmBackend *backend) {
    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        if (!NM_IS_DEVICE_ETHERNET(dev)) {
            continue;
        }
        NMDeviceState st = nm_device_get_state(dev);
        if (st != NM_DEVICE_STATE_UNAVAILABLE && st != NM_DEVICE_STATE_UNMANAGED) {
            return TRUE;
        }
    }
    return FALSE;
}

void ncs_conn_info_list_free(GPtrArray *list) {
    if (list) {
        g_ptr_array_free(list, TRUE);
    }
}

static NcsConnState state_from_active(NMActiveConnection *ac) {
    if (!ac) {
        return NCS_CONN_STATE_DISCONNECTED;
    }
    switch (nm_active_connection_get_state(ac)) {
    case NM_ACTIVE_CONNECTION_STATE_ACTIVATING:
        return NCS_CONN_STATE_ACTIVATING;
    case NM_ACTIVE_CONNECTION_STATE_ACTIVATED:
        return NCS_CONN_STATE_ACTIVATED;
    case NM_ACTIVE_CONNECTION_STATE_DEACTIVATING:
        return NCS_CONN_STATE_DEACTIVATING;
    default:
        return NCS_CONN_STATE_DISCONNECTED;
    }
}

static NcsConnState state_from_device(NMDevice *dev) {
    if (!dev) {
        return NCS_CONN_STATE_DISCONNECTED;
    }
    switch (nm_device_get_state(dev)) {
    case NM_DEVICE_STATE_PREPARE:
    case NM_DEVICE_STATE_CONFIG:
    case NM_DEVICE_STATE_NEED_AUTH:
    case NM_DEVICE_STATE_IP_CONFIG:
    case NM_DEVICE_STATE_IP_CHECK:
    case NM_DEVICE_STATE_SECONDARIES:
        return NCS_CONN_STATE_ACTIVATING;
    case NM_DEVICE_STATE_ACTIVATED:
        return NCS_CONN_STATE_ACTIVATED;
    case NM_DEVICE_STATE_DEACTIVATING:
        return NCS_CONN_STATE_DEACTIVATING;
    default:
        return NCS_CONN_STATE_DISCONNECTED;
    }
}

static const char *type_for_device(NMDevice *dev) {
    NMDeviceType t = nm_device_get_device_type(dev);
    const char *desc = nm_device_get_type_description(dev);
    if (desc && (g_ascii_strcasecmp(desc, "amneziawg") == 0 ||
                 g_str_has_prefix(desc, "amnezia"))) {
        return "amneziawg";
    }
    switch (t) {
    case NM_DEVICE_TYPE_WIREGUARD:
        return "wireguard";
    case NM_DEVICE_TYPE_BRIDGE:
        return "bridge";
    case NM_DEVICE_TYPE_BOND:
        return "bond";
    case NM_DEVICE_TYPE_TEAM:
        return "team";
    case NM_DEVICE_TYPE_VLAN:
        return "vlan";
    case NM_DEVICE_TYPE_TUN:
        return "tun";
    case NM_DEVICE_TYPE_IP_TUNNEL:
        return "ip-tunnel";
    case NM_DEVICE_TYPE_MACVLAN:
        return "macvlan";
    case NM_DEVICE_TYPE_MACSEC:
        return "macsec";
    case NM_DEVICE_TYPE_VXLAN:
        return "vxlan";
    case NM_DEVICE_TYPE_DUMMY:
        return "dummy";
    case NM_DEVICE_TYPE_LOOPBACK:
        return "loopback";
    case NM_DEVICE_TYPE_VETH:
        return "veth";
    case NM_DEVICE_TYPE_OVS_BRIDGE:
        return "ovs-bridge";
    case NM_DEVICE_TYPE_OVS_INTERFACE:
        return "ovs-interface";
    case NM_DEVICE_TYPE_OVS_PORT:
        return "ovs-port";
    case NM_DEVICE_TYPE_VRF:
        return "vrf";
    case NM_DEVICE_TYPE_GENERIC:
        return desc && *desc ? desc : "generic";
    default:
        return NULL;
    }
}

static gboolean device_is_vpn_like(NMDevice *dev) {
    const char *t = type_for_device(dev);
    if (!t) {
        return FALSE;
    }
    return g_str_has_prefix(t, "wireguard") || g_str_has_prefix(t, "amneziawg") ||
           g_str_has_prefix(t, "vpn");
}

static gboolean device_is_other_system(NMDevice *dev) {
    NMDeviceType t = nm_device_get_device_type(dev);
    switch (t) {
    case NM_DEVICE_TYPE_BRIDGE:
    case NM_DEVICE_TYPE_BOND:
    case NM_DEVICE_TYPE_TEAM:
    case NM_DEVICE_TYPE_VLAN:
    case NM_DEVICE_TYPE_TUN:
    case NM_DEVICE_TYPE_IP_TUNNEL:
    case NM_DEVICE_TYPE_MACVLAN:
    case NM_DEVICE_TYPE_MACSEC:
    case NM_DEVICE_TYPE_VXLAN:
    case NM_DEVICE_TYPE_DUMMY:
    case NM_DEVICE_TYPE_LOOPBACK:
    case NM_DEVICE_TYPE_OVS_BRIDGE:
    case NM_DEVICE_TYPE_OVS_INTERFACE:
    case NM_DEVICE_TYPE_OVS_PORT:
    case NM_DEVICE_TYPE_VRF:
        return TRUE;
    case NM_DEVICE_TYPE_GENERIC:
        /* AmneziaWG is handled as VPN-like; skip other generics. */
        return FALSE;
    default:
        return FALSE;
    }
}

static gboolean list_covers_iface(GPtrArray *out, GHashTable *ifaces, const char *iface) {
    if (!iface || !*iface) {
        return TRUE;
    }
    if (ifaces && g_hash_table_contains(ifaces, iface)) {
        return TRUE;
    }
    for (guint i = 0; i < out->len; i++) {
        NcsConnInfo *info = g_ptr_array_index(out, i);
        if (info->id && strcmp(info->id, iface) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

GPtrArray *ncs_nm_backend_list_connections(NcsNmBackend *backend) {
    GPtrArray *out = g_ptr_array_new_with_free_func(free_conn_info);
    if (!backend || !backend->client) {
        return out;
    }

    const GPtrArray *conns = nm_client_get_connections(backend->client);
    const GPtrArray *actives = nm_client_get_active_connections(backend->client);
    GHashTable *visible_ssids = collect_visible_ssid_radios(backend);
    GHashTable *covered_ifaces = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GHashTable *covered_ssids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    gboolean eth_ready = ethernet_device_ready(backend);

    for (guint i = 0; i < conns->len; i++) {
        NMRemoteConnection *rc = g_ptr_array_index(conns, i);
        NMConnection *c = NM_CONNECTION(rc);
        if (!nm_remote_connection_get_visible(rc)) {
            continue;
        }

        const char *uuid = nm_connection_get_uuid(c);
        NcsConnInfo *info = g_new0(NcsConnInfo, 1);
        info->uuid = g_strdup(uuid);
        {
            const char *raw_id = nm_connection_get_id(c);
            info->id = raw_id ? g_utf8_make_valid(raw_id, -1) : g_strdup("");
        }
        info->type = g_strdup(nm_connection_get_connection_type(c));
        info->visible = TRUE;
        info->state = NCS_CONN_STATE_DISCONNECTED;
        info->available = TRUE;
        info->autoconnect = FALSE;

        NMSettingWireless *sw = nm_connection_get_setting_wireless(c);
        if (sw) {
            info->ssid = ncs_nm_ssid_from_bytes(nm_setting_wireless_get_ssid(sw));
            if (info->ssid && *info->ssid) {
                g_hash_table_insert(covered_ssids, g_strdup(info->ssid), GINT_TO_POINTER(1));
            }
        }

        NMSettingConnection *sc = nm_connection_get_setting_connection(c);
        if (sc) {
            info->autoconnect = nm_setting_connection_get_autoconnect(sc);
            info->last_nm_ts = nm_setting_connection_get_timestamp(sc);
            const char *iface = nm_setting_connection_get_interface_name(sc);
            if (iface && *iface) {
                info->iface = g_strdup(iface);
                g_hash_table_insert(covered_ifaces, g_strdup(iface), GINT_TO_POINTER(1));
            }
        }
        if (info->id && *info->id) {
            g_hash_table_insert(covered_ifaces, g_strdup(info->id), GINT_TO_POINTER(1));
        }
        enrich_bridge_info(info);

        for (guint j = 0; j < actives->len; j++) {
            NMActiveConnection *ac = g_ptr_array_index(actives, j);
            const char *au = nm_active_connection_get_uuid(ac);
            NMConnection *acc = NM_CONNECTION(nm_active_connection_get_connection(ac));
            const char *acu = acc ? nm_connection_get_uuid(acc) : NULL;
            if (uuid && ((au && strcmp(au, uuid) == 0) || (acu && strcmp(acu, uuid) == 0))) {
                info->state = state_from_active(ac);
                const GPtrArray *devs = nm_active_connection_get_devices(ac);
                if (devs) {
                    for (guint d = 0; d < devs->len; d++) {
                        NMDevice *dev = g_ptr_array_index(devs, d);
                        if (NM_IS_DEVICE_WIFI(dev)) {
                            info->rate_kbps = nm_device_wifi_get_bitrate(NM_DEVICE_WIFI(dev));
                            break;
                        }
                        if (NM_IS_DEVICE_ETHERNET(dev)) {
                            /* Ethernet speed is Mbit/s. */
                            guint32 mbps = nm_device_ethernet_get_speed(NM_DEVICE_ETHERNET(dev));
                            info->rate_kbps = mbps * 1000u;
                            break;
                        }
                    }
                }
                break;
            }
        }
        /* Optimistic in-flight state while async activate/deactivate is pending. */
        if (backend->pending_uuid && uuid && strcmp(backend->pending_uuid, uuid) == 0) {
            if (backend->pending_is_deactivate) {
                if (info->state == NCS_CONN_STATE_ACTIVATED) {
                    info->state = NCS_CONN_STATE_DEACTIVATING;
                }
            } else if (info->state != NCS_CONN_STATE_ACTIVATED) {
                info->state = NCS_CONN_STATE_ACTIVATING;
            }
        }

        gboolean is_wifi = info->type && (g_str_has_prefix(info->type, "802-11-wireless") ||
                                          strcmp(info->type, "wifi") == 0);
        if (is_wifi) {
            SsidRadio *hit =
                info->ssid ? g_hash_table_lookup(visible_ssids, info->ssid) : NULL;
            if (hit) {
                info->strength = hit->strength;
                if (hit->wifi_std) {
                    info->wifi_std = g_strdup(hit->wifi_std);
                }
            }
            if (info->state == NCS_CONN_STATE_ACTIVATED ||
                info->state == NCS_CONN_STATE_ACTIVATING) {
                info->available = TRUE;
                const GPtrArray *wdevs = nm_client_get_devices(backend->client);
                for (guint d = 0; d < wdevs->len; d++) {
                    NMDevice *dev = g_ptr_array_index(wdevs, d);
                    if (!NM_IS_DEVICE_WIFI(dev)) {
                        continue;
                    }
                    NMAccessPoint *ap =
                        nm_device_wifi_get_active_access_point(NM_DEVICE_WIFI(dev));
                    if (ap) {
                        info->strength = nm_access_point_get_strength(ap);
                        char *std = wifi_std_from_ap(ap);
                        if (std) {
                            g_free(info->wifi_std);
                            info->wifi_std = std;
                        }
                        break;
                    }
                }
            } else {
                info->available = hit != NULL;
            }
        } else if (info->state == NCS_CONN_STATE_ACTIVATED ||
                   info->state == NCS_CONN_STATE_ACTIVATING) {
            info->available = TRUE;
        } else if (info->type && (g_str_has_prefix(info->type, "802-3-ethernet") ||
                                  strcmp(info->type, "ethernet") == 0)) {
            info->available = eth_ready;
        } else {
            /* VPN / bridge / container / system virtual links stay in their groups. */
            info->available = TRUE;
        }

        g_ptr_array_add(out, info);
    }

    /* Surface WireGuard / system virtual devices that have no NM profile yet. */
    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        const char *iface = nm_device_get_iface(dev);
        if (!iface || !*iface) {
            continue;
        }
        if (!device_is_vpn_like(dev) && !device_is_other_system(dev)) {
            continue;
        }
        if (list_covers_iface(out, covered_ifaces, iface)) {
            continue;
        }
        const char *dtype = type_for_device(dev);
        if (!dtype) {
            continue;
        }

        NcsConnInfo *info = g_new0(NcsConnInfo, 1);
        info->uuid = g_strdup_printf("device:%s", iface);
        info->id = g_strdup(iface);
        info->type = g_strdup(dtype);
        info->iface = g_strdup(iface);
        info->visible = TRUE;
        info->state = state_from_device(dev);
        info->available = TRUE;
        info->autoconnect = FALSE;
        enrich_bridge_info(info);
        g_ptr_array_add(out, info);
        g_hash_table_insert(covered_ifaces, g_strdup(iface), GINT_TO_POINTER(1));
    }

    /* Live Wi-Fi stations with no saved NM profile (ssid:<name> synthetic rows). */
    GHashTableIter ssid_iter;
    gpointer ssid_key, ssid_val;
    g_hash_table_iter_init(&ssid_iter, visible_ssids);
    while (g_hash_table_iter_next(&ssid_iter, &ssid_key, &ssid_val)) {
        const char *ssid = ssid_key;
        SsidRadio *radio = ssid_val;
        if (!ssid || !*ssid || g_hash_table_contains(covered_ssids, ssid)) {
            continue;
        }
        NcsConnInfo *info = g_new0(NcsConnInfo, 1);
        info->uuid = g_strdup_printf("ssid:%s", ssid);
        info->id = g_strdup(ssid);
        info->ssid = g_strdup(ssid);
        info->type = g_strdup(NM_SETTING_WIRELESS_SETTING_NAME);
        info->visible = TRUE;
        info->state = NCS_CONN_STATE_DISCONNECTED;
        info->available = TRUE;
        info->autoconnect = FALSE;
        info->strength = radio ? radio->strength : 0;
        if (radio && radio->wifi_std) {
            info->wifi_std = g_strdup(radio->wifi_std);
        }
        g_ptr_array_add(out, info);
    }

    g_hash_table_unref(visible_ssids);
    g_hash_table_unref(covered_ifaces);
    g_hash_table_unref(covered_ssids);
    return out;
}
