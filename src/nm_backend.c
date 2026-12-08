/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "nm_backend.h"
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

struct NcsNmBackend {
    NMClient *client;
    NcsNmChangedFn changed_cb;
    gpointer changed_data;
    NcsNmActivatedFn activated_cb;
    gpointer activated_data;
    NcsNmErrorFn error_cb;
    gpointer error_data;
    char *pending_uuid;
    gboolean pending_is_deactivate;
    NMActiveConnection *watched_ac;
    gulong watched_ac_sig;
    gulong sig_active;
    gulong sig_devices;
    gulong sig_connections;
};

static void clear_watched_ac(NcsNmBackend *backend) {
    if (backend->watched_ac) {
        if (backend->watched_ac_sig) {
            g_signal_handler_disconnect(backend->watched_ac, backend->watched_ac_sig);
            backend->watched_ac_sig = 0;
        }
        g_clear_object(&backend->watched_ac);
    }
}

static void emit_changed(NcsNmBackend *backend) {
    if (backend->changed_cb) {
        backend->changed_cb(backend, backend->changed_data);
    }
}

static void on_nm_notify(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)obj;
    (void)pspec;
    emit_changed(user_data);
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

static char *ssid_from_bytes(GBytes *bytes) {
    if (!bytes) {
        return NULL;
    }
    gsize len = 0;
    const guint8 *data = g_bytes_get_data(bytes, &len);
    if (!data || len == 0) {
        return NULL;
    }
    return g_utf8_make_valid((const char *)data, (gssize)len);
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
            char *ssid = ssid_from_bytes(nm_access_point_get_ssid(ap));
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

static void free_ap_info(gpointer p) {
    NcsApInfo *a = p;
    if (!a) {
        return;
    }
    g_free(a->ssid);
    g_free(a->bssid);
    g_free(a->security);
    g_free(a->band);
    g_free(a);
}

void ncs_conn_info_list_free(GPtrArray *list) {
    if (list) {
        g_ptr_array_free(list, TRUE);
    }
}

void ncs_ap_info_list_free(GPtrArray *list) {
    if (list) {
        g_ptr_array_free(list, TRUE);
    }
}

NcsNmBackend *ncs_nm_backend_new(GError **error) {
    NcsNmBackend *backend = g_new0(NcsNmBackend, 1);
    backend->client = nm_client_new(NULL, error);
    if (!backend->client) {
        g_free(backend);
        return NULL;
    }

    backend->sig_active =
        g_signal_connect(backend->client, "notify::active-connections", G_CALLBACK(on_nm_notify),
                         backend);
    backend->sig_devices =
        g_signal_connect(backend->client, "notify::devices", G_CALLBACK(on_nm_notify), backend);
    backend->sig_connections =
        g_signal_connect(backend->client, "notify::connections", G_CALLBACK(on_nm_notify),
                         backend);
    return backend;
}

void ncs_nm_backend_free(NcsNmBackend *backend) {
    if (!backend) {
        return;
    }
    if (backend->client) {
        if (backend->sig_active) {
            g_signal_handler_disconnect(backend->client, backend->sig_active);
        }
        if (backend->sig_devices) {
            g_signal_handler_disconnect(backend->client, backend->sig_devices);
        }
        if (backend->sig_connections) {
            g_signal_handler_disconnect(backend->client, backend->sig_connections);
        }
        g_object_unref(backend->client);
    }
    clear_watched_ac(backend);
    g_free(backend->pending_uuid);
    g_free(backend);
}

const char *ncs_nm_backend_pending_uuid(NcsNmBackend *backend) {
    return backend ? backend->pending_uuid : NULL;
}

void ncs_nm_backend_set_changed_cb(NcsNmBackend *backend, NcsNmChangedFn cb, gpointer user_data) {
    backend->changed_cb = cb;
    backend->changed_data = user_data;
}

void ncs_nm_backend_set_activated_cb(NcsNmBackend *backend, NcsNmActivatedFn cb,
                                     gpointer user_data) {
    backend->activated_cb = cb;
    backend->activated_data = user_data;
}

void ncs_nm_backend_set_error_cb(NcsNmBackend *backend, NcsNmErrorFn cb, gpointer user_data) {
    backend->error_cb = cb;
    backend->error_data = user_data;
}

NMClient *ncs_nm_backend_client(NcsNmBackend *backend) {
    return backend ? backend->client : NULL;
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
            info->ssid = ssid_from_bytes(nm_setting_wireless_get_ssid(sw));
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

static void finish_pending_success(NcsNmBackend *backend, const char *uuid) {
    clear_watched_ac(backend);
    char *u = g_strdup(uuid);
    gboolean was_deactivate = backend->pending_is_deactivate;
    g_clear_pointer(&backend->pending_uuid, g_free);
    backend->pending_is_deactivate = FALSE;
    emit_changed(backend);
    if (backend->activated_cb && u && !was_deactivate) {
        backend->activated_cb(backend, u, backend->activated_data);
    }
    g_free(u);
}

static void finish_pending_error(NcsNmBackend *backend, const char *message) {
    clear_watched_ac(backend);
    if (backend->error_cb && message) {
        backend->error_cb(backend, message, backend->error_data);
    }
    g_clear_pointer(&backend->pending_uuid, g_free);
    backend->pending_is_deactivate = FALSE;
    emit_changed(backend);
}

static void on_watched_ac_state(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    NcsNmBackend *backend = user_data;
    NMActiveConnection *ac = NM_ACTIVE_CONNECTION(obj);
    NMActiveConnectionState st = nm_active_connection_get_state(ac);
    const char *uuid = backend->pending_uuid;
    if (st == NM_ACTIVE_CONNECTION_STATE_ACTIVATED) {
        finish_pending_success(backend, uuid);
        return;
    }
    if (st == NM_ACTIVE_CONNECTION_STATE_DEACTIVATED) {
        if (backend->pending_is_deactivate) {
            clear_watched_ac(backend);
            g_clear_pointer(&backend->pending_uuid, g_free);
            backend->pending_is_deactivate = FALSE;
            emit_changed(backend);
        } else {
            finish_pending_error(backend, "Activation failed");
        }
        return;
    }
    emit_changed(backend);
}

static void watch_active_connection(NcsNmBackend *backend, NMActiveConnection *ac) {
    clear_watched_ac(backend);
    if (!ac) {
        return;
    }
    backend->watched_ac = g_object_ref(ac);
    backend->watched_ac_sig =
        g_signal_connect(ac, "notify::state", G_CALLBACK(on_watched_ac_state), backend);
    on_watched_ac_state(G_OBJECT(ac), NULL, backend);
}

static void activate_cb(GObject *source, GAsyncResult *res, gpointer user_data) {
    NcsNmBackend *backend = user_data;
    GError *error = NULL;
    NMActiveConnection *ac =
        nm_client_activate_connection_finish(NM_CLIENT(source), res, &error);
    if (error) {
        g_warning("activate failed: %s", error->message);
        finish_pending_error(backend, error->message);
        g_error_free(error);
        return;
    }
    if (ac) {
        watch_active_connection(backend, ac);
        g_object_unref(ac);
    } else {
        finish_pending_error(backend, "Activation failed");
    }
}

static void add_activate_cb(GObject *source, GAsyncResult *res, gpointer user_data) {
    NcsNmBackend *backend = user_data;
    GError *error = NULL;
    NMActiveConnection *ac =
        nm_client_add_and_activate_connection_finish(NM_CLIENT(source), res, &error);
    if (error) {
        g_warning("add-and-activate failed: %s", error->message);
        finish_pending_error(backend, error->message);
        g_error_free(error);
        return;
    }
    if (ac) {
        /* Prefer the new profile UUID once NM creates it. */
        const char *new_uuid = nm_active_connection_get_uuid(ac);
        if (new_uuid && *new_uuid) {
            g_free(backend->pending_uuid);
            backend->pending_uuid = g_strdup(new_uuid);
        }
        watch_active_connection(backend, ac);
        g_object_unref(ac);
    } else {
        finish_pending_error(backend, "Activation failed");
    }
}

static void deactivate_cb(GObject *source, GAsyncResult *res, gpointer user_data) {
    NcsNmBackend *backend = user_data;
    GError *error = NULL;
    if (!nm_client_deactivate_connection_finish(NM_CLIENT(source), res, &error)) {
        g_warning("deactivate failed: %s", error->message);
        finish_pending_error(backend, error->message);
        g_error_free(error);
        return;
    }
    clear_watched_ac(backend);
    g_clear_pointer(&backend->pending_uuid, g_free);
    backend->pending_is_deactivate = FALSE;
    emit_changed(backend);
}

static gboolean find_wifi_ap_for_ssid(NcsNmBackend *backend, const char *ssid, NMDevice **out_dev,
                                      NMAccessPoint **out_ap) {
    if (out_dev) {
        *out_dev = NULL;
    }
    if (out_ap) {
        *out_ap = NULL;
    }
    if (!backend || !ssid || !*ssid) {
        return FALSE;
    }
    NMDevice *best_dev = NULL;
    NMAccessPoint *best_ap = NULL;
    guint8 best_str = 0;
    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        if (!NM_IS_DEVICE_WIFI(dev)) {
            continue;
        }
        const GPtrArray *aps = nm_device_wifi_get_access_points(NM_DEVICE_WIFI(dev));
        for (guint j = 0; j < aps->len; j++) {
            NMAccessPoint *ap = g_ptr_array_index(aps, j);
            char *label = ssid_from_bytes(nm_access_point_get_ssid(ap));
            if (!label || strcmp(label, ssid) != 0) {
                g_free(label);
                continue;
            }
            g_free(label);
            guint8 strength = nm_access_point_get_strength(ap);
            if (!best_ap || strength > best_str) {
                best_dev = dev;
                best_ap = ap;
                best_str = strength;
            }
        }
    }
    if (!best_ap) {
        return FALSE;
    }
    if (out_dev) {
        *out_dev = best_dev;
    }
    if (out_ap) {
        *out_ap = best_ap;
    }
    return TRUE;
}

static void activate_unsaved_ssid(NcsNmBackend *backend, const char *ssid) {
    NMDevice *dev = NULL;
    NMAccessPoint *ap = NULL;
    if (!find_wifi_ap_for_ssid(backend, ssid, &dev, &ap)) {
        if (backend->error_cb) {
            backend->error_cb(backend, "Wi-Fi network is not in range", backend->error_data);
        }
        return;
    }

    NMConnection *conn = nm_simple_connection_new();
    NMSettingConnection *s_con = NM_SETTING_CONNECTION(nm_setting_connection_new());
    char *gen_uuid = nm_utils_uuid_generate();
    g_object_set(s_con, NM_SETTING_CONNECTION_ID, ssid, NM_SETTING_CONNECTION_UUID, gen_uuid,
                 NM_SETTING_CONNECTION_TYPE, NM_SETTING_WIRELESS_SETTING_NAME,
                 NM_SETTING_CONNECTION_AUTOCONNECT, FALSE, NULL);
    g_free(gen_uuid);
    nm_connection_add_setting(conn, NM_SETTING(s_con));

    NMSettingWireless *s_wifi = NM_SETTING_WIRELESS(nm_setting_wireless_new());
    GBytes *ssid_bytes = g_bytes_new(ssid, strlen(ssid));
    g_object_set(s_wifi, NM_SETTING_WIRELESS_SSID, ssid_bytes, NULL);
    g_bytes_unref(ssid_bytes);
    nm_connection_add_setting(conn, NM_SETTING(s_wifi));

    clear_watched_ac(backend);
    g_free(backend->pending_uuid);
    backend->pending_uuid = g_strdup_printf("ssid:%s", ssid);
    backend->pending_is_deactivate = FALSE;
    emit_changed(backend);

    const char *ap_path = nm_object_get_path(NM_OBJECT(ap));
    nm_client_add_and_activate_connection_async(backend->client, conn, dev, ap_path, NULL,
                                                add_activate_cb, backend);
    g_object_unref(conn);
}

void ncs_nm_backend_activate(NcsNmBackend *backend, const char *uuid) {
    if (!backend || !uuid) {
        return;
    }
    if (g_str_has_prefix(uuid, "ssid:")) {
        activate_unsaved_ssid(backend, uuid + 5);
        return;
    }
    NMRemoteConnection *rc = nm_client_get_connection_by_uuid(backend->client, uuid);
    if (!rc) {
        g_warning("connection not found: %s", uuid);
        if (backend->error_cb) {
            backend->error_cb(backend, "Connection not found", backend->error_data);
        }
        return;
    }
    clear_watched_ac(backend);
    g_free(backend->pending_uuid);
    backend->pending_uuid = g_strdup(uuid);
    backend->pending_is_deactivate = FALSE;
    emit_changed(backend); /* optimistic ACTIVATING in the UI */
    nm_client_activate_connection_async(backend->client, NM_CONNECTION(rc), NULL, NULL, NULL,
                                        activate_cb, backend);
}

void ncs_nm_backend_deactivate(NcsNmBackend *backend, const char *uuid) {
    if (!backend || !uuid) {
        return;
    }
    const GPtrArray *actives = nm_client_get_active_connections(backend->client);
    for (guint i = 0; i < actives->len; i++) {
        NMActiveConnection *ac = g_ptr_array_index(actives, i);
        const char *au = nm_active_connection_get_uuid(ac);
        NMConnection *acc = NM_CONNECTION(nm_active_connection_get_connection(ac));
        const char *acu = acc ? nm_connection_get_uuid(acc) : NULL;
        if ((au && strcmp(au, uuid) == 0) || (acu && strcmp(acu, uuid) == 0)) {
            clear_watched_ac(backend);
            g_free(backend->pending_uuid);
            backend->pending_uuid = g_strdup(uuid);
            backend->pending_is_deactivate = TRUE;
            emit_changed(backend);
            nm_client_deactivate_connection_async(backend->client, ac, NULL, deactivate_cb,
                                                  backend);
            return;
        }
    }
}

gboolean ncs_nm_backend_has_wifi(NcsNmBackend *backend) {
    if (!backend) {
        return FALSE;
    }
    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        if (NM_IS_DEVICE_WIFI(dev)) {
            return TRUE;
        }
    }
    return FALSE;
}

static void scan_cb(GObject *source, GAsyncResult *res, gpointer user_data) {
    NcsNmBackend *backend = user_data;
    GError *error = NULL;
    if (!nm_device_wifi_request_scan_finish(NM_DEVICE_WIFI(source), res, &error)) {
        g_warning("wifi scan failed: %s", error->message);
        g_error_free(error);
    }
    emit_changed(backend);
}

void ncs_nm_backend_request_wifi_scan(NcsNmBackend *backend) {
    if (!backend) {
        return;
    }
    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        if (NM_IS_DEVICE_WIFI(dev)) {
            nm_device_wifi_request_scan_async(NM_DEVICE_WIFI(dev), NULL, scan_cb, backend);
        }
    }
}

static char *ap_ssid_label(GBytes *bytes) {
    char *s = ssid_from_bytes(bytes);
    if (!s || !*s) {
        g_free(s);
        return g_strdup("<hidden>");
    }
    return s;
}

static char *security_from_flags(NM80211ApFlags flags, NM80211ApSecurityFlags wpa,
                                 NM80211ApSecurityFlags rsn) {
    if (!(flags & NM_802_11_AP_FLAGS_PRIVACY) && wpa == NM_802_11_AP_SEC_NONE &&
        rsn == NM_802_11_AP_SEC_NONE) {
        return g_strdup("Open");
    }
    if (rsn != NM_802_11_AP_SEC_NONE) {
        if (rsn & NM_802_11_AP_SEC_KEY_MGMT_SAE) {
            return g_strdup("WPA3");
        }
        return g_strdup("WPA2");
    }
    if (wpa != NM_802_11_AP_SEC_NONE) {
        return g_strdup("WPA");
    }
    return g_strdup("WEP");
}

static char *band_from_freq(guint32 freq) {
    if (freq >= 5925) {
        return g_strdup("6");
    }
    if (freq >= 4900) {
        return g_strdup("5");
    }
    return g_strdup("2.4");
}

static gint8 strength_to_dbm(guint8 strength) {
    /* Map 0..100 quality to approximate dBm range -100..-40. */
    if (strength > 100) {
        strength = 100;
    }
    return (gint8)(-100 + (strength * 60) / 100);
}

GPtrArray *ncs_nm_backend_list_access_points(NcsNmBackend *backend) {
    GPtrArray *out = g_ptr_array_new_with_free_func(free_ap_info);
    if (!backend) {
        return out;
    }

    const GPtrArray *devices = nm_client_get_devices(backend->client);
    for (guint i = 0; i < devices->len; i++) {
        NMDevice *dev = g_ptr_array_index(devices, i);
        if (!NM_IS_DEVICE_WIFI(dev)) {
            continue;
        }
        NMDeviceWifi *wifi = NM_DEVICE_WIFI(dev);
        NMAccessPoint *active = nm_device_wifi_get_active_access_point(wifi);
        const GPtrArray *aps = nm_device_wifi_get_access_points(wifi);
        for (guint j = 0; j < aps->len; j++) {
            NMAccessPoint *ap = g_ptr_array_index(aps, j);
            NcsApInfo *info = g_new0(NcsApInfo, 1);
            GBytes *ssid = nm_access_point_get_ssid(ap);
            info->ssid = ap_ssid_label(ssid);
            info->bssid = g_strdup(nm_access_point_get_bssid(ap));
            info->frequency = nm_access_point_get_frequency(ap);
            info->channel = nm_utils_wifi_freq_to_channel(info->frequency);
            info->strength = nm_access_point_get_strength(ap);
            info->strength_dbm = strength_to_dbm(info->strength);
            info->security =
                security_from_flags(nm_access_point_get_flags(ap),
                                    nm_access_point_get_wpa_flags(ap),
                                    nm_access_point_get_rsn_flags(ap));
            info->band = band_from_freq(info->frequency);
            info->active = (ap == active);
            g_ptr_array_add(out, info);
        }
    }
    return out;
}

gboolean ncs_nm_backend_conn_is_wifi(NcsNmBackend *backend, const char *uuid) {
    if (!backend || !uuid) {
        return FALSE;
    }
    NMRemoteConnection *rc = nm_client_get_connection_by_uuid(backend->client, uuid);
    if (!rc) {
        return FALSE;
    }
    NMSettingConnection *sc = nm_connection_get_setting_connection(NM_CONNECTION(rc));
    const char *ctype = sc ? nm_setting_connection_get_connection_type(sc) : NULL;
    return ctype && (g_str_has_prefix(ctype, "802-11-wireless") || strcmp(ctype, "wifi") == 0);
}

static char *wifi_qr_escape(const char *s) {
    GString *out = g_string_new(NULL);
    if (!s) {
        return g_string_free(out, FALSE);
    }
    for (const char *p = s; *p; p++) {
        if (*p == '\\' || *p == ';' || *p == ',' || *p == '"' || *p == ':') {
            g_string_append_c(out, '\\');
        }
        g_string_append_c(out, *p);
    }
    return g_string_free(out, FALSE);
}

static char *wifi_qr_build(const char *ssid, const char *auth, const char *password,
                           gboolean hidden) {
    char *esc_s = wifi_qr_escape(ssid ? ssid : "");
    char *esc_p = wifi_qr_escape(password ? password : "");
    char *payload =
        g_strdup_printf("WIFI:T:%s;S:%s;P:%s;H:%s;;", auth ? auth : "nopass", esc_s, esc_p,
                        hidden ? "true" : "false");
    g_free(esc_s);
    g_free(esc_p);
    return payload;
}

typedef struct {
    NcsNmBackend *backend;
    char *uuid;
    NcsNmWifiQrCb cb;
    gpointer user_data;
} WifiQrReq;

static void wifi_qr_req_free(WifiQrReq *req) {
    if (!req) {
        return;
    }
    g_free(req->uuid);
    g_free(req);
}

static void wifi_qr_finish(WifiQrReq *req, const char *payload, const char *ssid,
                           const char *security_label, const char *error) {
    if (req->cb) {
        req->cb(req->backend, payload, ssid, security_label, error, req->user_data);
    }
    wifi_qr_req_free(req);
}

/* NM may return either a flat setting dict a{sv} or a full connection dict a{sa{sv}}. */
static GVariant *wifi_security_dict(GVariant *secrets) {
    if (!secrets) {
        return NULL;
    }
    if (g_variant_is_of_type(secrets, G_VARIANT_TYPE("a{sa{sv}}"))) {
        GVariant *inner = NULL;
        if (g_variant_lookup(secrets, NM_SETTING_WIRELESS_SECURITY_SETTING_NAME, "@a{sv}",
                             &inner)) {
            return inner; /* transfer full */
        }
        return NULL;
    }
    if (g_variant_is_of_type(secrets, G_VARIANT_TYPE_VARDICT)) {
        return g_variant_ref(secrets);
    }
    return NULL;
}

static char *lookup_secret_string(GVariant *secrets, const char *key) {
    if (!secrets || !key) {
        return NULL;
    }
    GVariant *dict = wifi_security_dict(secrets);
    if (!dict) {
        return NULL;
    }
    GVariant *v = g_variant_lookup_value(dict, key, G_VARIANT_TYPE_STRING);
    g_variant_unref(dict);
    if (!v) {
        return NULL;
    }
    char *s = g_variant_dup_string(v, NULL);
    g_variant_unref(v);
    return s;
}

static void wifi_qr_from_connection(WifiQrReq *req, NMConnection *conn, GVariant *secrets) {
    NMSettingWireless *sw = nm_connection_get_setting_wireless(conn);
    if (!sw) {
        wifi_qr_finish(req, NULL, NULL, NULL, "Not a Wi-Fi connection");
        return;
    }

    char *ssid = ssid_from_bytes(nm_setting_wireless_get_ssid(sw));
    if (!ssid || !*ssid) {
        g_free(ssid);
        wifi_qr_finish(req, NULL, NULL, NULL, "Wi-Fi SSID is missing");
        return;
    }
    gboolean hidden = nm_setting_wireless_get_hidden(sw);
    NMSettingWirelessSecurity *sec = nm_connection_get_setting_wireless_security(conn);
    const char *key_mgmt = sec ? nm_setting_wireless_security_get_key_mgmt(sec) : NULL;

    const char *auth = "nopass";
    const char *label = "Open";
    char *password = NULL;

    if (key_mgmt && (g_str_has_prefix(key_mgmt, "wpa-eap") || strcmp(key_mgmt, "ieee8021x") == 0)) {
        g_free(ssid);
        wifi_qr_finish(req, NULL, NULL, NULL, "Enterprise Wi-Fi cannot be shared as a QR code");
        return;
    }

    if (key_mgmt && (strcmp(key_mgmt, "wpa-psk") == 0 || strcmp(key_mgmt, "wpa-psk-sha256") == 0 ||
                     strcmp(key_mgmt, "sae") == 0)) {
        auth = "WPA";
        label = strcmp(key_mgmt, "sae") == 0 ? "WPA3" : "WPA/WPA2";
        const char *psk = nm_setting_wireless_security_get_psk(sec);
        password = (psk && *psk) ? g_strdup(psk) : lookup_secret_string(secrets, "psk");
        if (!password || !*password) {
            g_free(ssid);
            g_free(password);
            wifi_qr_finish(req, NULL, NULL, NULL, "Wi-Fi password is not available");
            return;
        }
    } else {
        /* Open or WEP (key-mgmt often "none"). */
        const char *wep = sec ? nm_setting_wireless_security_get_wep_key(sec, 0) : NULL;
        password = (wep && *wep) ? g_strdup(wep) : lookup_secret_string(secrets, "wep-key0");
        if (password && *password) {
            auth = "WEP";
            label = "WEP";
        } else {
            g_clear_pointer(&password, g_free);
            auth = "nopass";
            label = "Open";
        }
    }

    char *payload = wifi_qr_build(ssid, auth, password, hidden);
    wifi_qr_finish(req, payload, ssid, label, NULL);
    g_free(payload);
    g_free(ssid);
    g_free(password);
}

void ncs_nm_backend_wifi_qr(NcsNmBackend *backend, const char *uuid, NcsNmWifiQrCb cb,
                            gpointer user_data) {
    WifiQrReq *req = g_new0(WifiQrReq, 1);
    req->backend = backend;
    req->uuid = g_strdup(uuid);
    req->cb = cb;
    req->user_data = user_data;

    if (!backend || !uuid) {
        wifi_qr_finish(req, NULL, NULL, NULL, "Missing connection");
        return;
    }

    NMRemoteConnection *rc = nm_client_get_connection_by_uuid(backend->client, uuid);
    if (!rc) {
        wifi_qr_finish(req, NULL, NULL, NULL, "Connection not found");
        return;
    }
    if (!ncs_nm_backend_conn_is_wifi(backend, uuid)) {
        wifi_qr_finish(req, NULL, NULL, NULL, "Not a Wi-Fi connection");
        return;
    }

    NMSettingWirelessSecurity *sec =
        nm_connection_get_setting_wireless_security(NM_CONNECTION(rc));
    if (!sec) {
        /* Open network / no security setting — do not wait on secret agent. */
        wifi_qr_from_connection(req, NM_CONNECTION(rc), NULL);
        return;
    }

    /* Prefer sync secrets: async can hang forever waiting for a secret-agent UI. */
    GError *error = NULL;
    GVariant *secrets = nm_remote_connection_get_secrets(
        rc, NM_SETTING_WIRELESS_SECURITY_SETTING_NAME, NULL, &error);
    if (error) {
        g_clear_error(&error);
        secrets = NULL;
    }
    wifi_qr_from_connection(req, NM_CONNECTION(rc), secrets);
    if (secrets) {
        g_variant_unref(secrets);
    }
}
