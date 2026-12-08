/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "conn_props.h"
#include "bridge_util.h"

#include <bas/locale/i18n.h>

#include <string.h>

static void prop_rows_free_row(gpointer p) {
    NcsPropRow *r = p;
    if (!r) {
        return;
    }
    g_free(r->key);
    g_free(r->value);
    g_free(r);
}

void ncs_prop_rows_free(GPtrArray *rows) {
    if (rows) {
        g_ptr_array_free(rows, TRUE);
    }
}

static void add_row(GPtrArray *rows, const char *key, const char *value) {
    if (!rows || !key || !value || !*value) {
        return;
    }
    NcsPropRow *r = g_new0(NcsPropRow, 1);
    r->key = g_strdup(key);
    r->value = g_strdup(value);
    g_ptr_array_add(rows, r);
}

static void add_row_take(GPtrArray *rows, const char *key, char *value) {
    if (!value || !*value) {
        g_free(value);
        return;
    }
    add_row(rows, key, value);
    g_free(value);
}

static char *join_strv(char **items, const char *sep) {
    if (!items || !items[0]) {
        return NULL;
    }
    return g_strjoinv(sep ? sep : ", ", items);
}

static void add_ip_config(GPtrArray *rows, NMIPConfig *cfg, const char *family) {
    if (!cfg) {
        return;
    }
    const GPtrArray *addrs = nm_ip_config_get_addresses(cfg);
    if (addrs && addrs->len > 0) {
        GString *s = g_string_new(NULL);
        for (guint i = 0; i < addrs->len; i++) {
            NMIPAddress *a = g_ptr_array_index(addrs, i);
            if (i) {
                g_string_append(s, ", ");
            }
            g_string_append_printf(s, "%s/%u", nm_ip_address_get_address(a),
                                   nm_ip_address_get_prefix(a));
        }
        char *label = g_strdup_printf(_("%s address"), family);
        add_row_take(rows, label, g_string_free(s, FALSE));
        g_free(label);
    }
    const char *gw = nm_ip_config_get_gateway(cfg);
    if (gw && *gw) {
        char *label = g_strdup_printf(_("%s gateway"), family);
        add_row(rows, label, gw);
        g_free(label);
    }
    const char *const *dns = nm_ip_config_get_nameservers(cfg);
    if (dns && dns[0]) {
        char *joined = join_strv((char **)dns, ", ");
        char *label = g_strdup_printf(_("%s DNS"), family);
        add_row_take(rows, label, joined);
        g_free(label);
    }
    const char *const *domains = nm_ip_config_get_domains(cfg);
    if (domains && domains[0]) {
        char *joined = join_strv((char **)domains, ", ");
        char *label = g_strdup_printf(_("%s domains"), family);
        add_row_take(rows, label, joined);
        g_free(label);
    }
}

static void add_setting_ip(GPtrArray *rows, NMSettingIPConfig *sic, const char *family) {
    if (!sic) {
        return;
    }
    const char *method = nm_setting_ip_config_get_method(sic);
    if (method && *method) {
        char *label = g_strdup_printf(_("%s method"), family);
        add_row(rows, label, method);
        g_free(label);
    }
    guint n = nm_setting_ip_config_get_num_addresses(sic);
    if (n > 0) {
        GString *s = g_string_new(NULL);
        for (guint i = 0; i < n; i++) {
            NMIPAddress *a = nm_setting_ip_config_get_address(sic, i);
            if (i) {
                g_string_append(s, ", ");
            }
            g_string_append_printf(s, "%s/%u", nm_ip_address_get_address(a),
                                   nm_ip_address_get_prefix(a));
        }
        char *label = g_strdup_printf(_("%s static"), family);
        add_row_take(rows, label, g_string_free(s, FALSE));
        g_free(label);
    }
    const char *gw = nm_setting_ip_config_get_gateway(sic);
    if (gw && *gw) {
        char *label = g_strdup_printf(_("%s gateway"), family);
        add_row(rows, label, gw);
        g_free(label);
    }
    guint ndns = nm_setting_ip_config_get_num_dns(sic);
    if (ndns > 0) {
        GString *s = g_string_new(NULL);
        for (guint i = 0; i < ndns; i++) {
            if (i) {
                g_string_append(s, ", ");
            }
            g_string_append(s, nm_setting_ip_config_get_dns(sic, i));
        }
        char *label = g_strdup_printf(_("%s DNS"), family);
        add_row_take(rows, label, g_string_free(s, FALSE));
        g_free(label);
    }
}

static void add_bridge_sys_props(GPtrArray *rows, const char *iface, gboolean include_stp_timing) {
    if (!iface || !*iface) {
        return;
    }
    GPtrArray *extra = ncs_bridge_prop_rows(iface, include_stp_timing);
    if (!extra) {
        return;
    }
    for (guint i = 0; i < extra->len; i++) {
        NcsPropRow *r = g_ptr_array_index(extra, i);
        add_row(rows, r->key, r->value);
    }
    ncs_prop_rows_free(extra);
}

static NMDevice *find_device_for_info(NMClient *client, const NcsConnInfo *info) {
    if (!client || !info) {
        return NULL;
    }
    if (info->iface && *info->iface) {
        return nm_client_get_device_by_iface(client, info->iface);
    }
    if (!info->uuid) {
        return NULL;
    }
    const GPtrArray *actives = nm_client_get_active_connections(client);
    for (guint i = 0; i < actives->len; i++) {
        NMActiveConnection *ac = g_ptr_array_index(actives, i);
        const char *au = nm_active_connection_get_uuid(ac);
        if (au && strcmp(au, info->uuid) == 0) {
            const GPtrArray *devs = nm_active_connection_get_devices(ac);
            if (devs && devs->len > 0) {
                return g_ptr_array_index(devs, 0);
            }
        }
    }
    return NULL;
}

GPtrArray *ncs_conn_props_collect(NcsNmBackend *backend, const NcsConnInfo *info) {
    GPtrArray *rows = g_ptr_array_new_with_free_func(prop_rows_free_row);
    if (!backend || !info) {
        return rows;
    }
    NMClient *client = ncs_nm_backend_client(backend);
    if (!client) {
        return rows;
    }

    NMRemoteConnection *rc = NULL;
    if (info->uuid && !g_str_has_prefix(info->uuid, "device:")) {
        rc = nm_client_get_connection_by_uuid(client, info->uuid);
    }
    NMConnection *conn = rc ? NM_CONNECTION(rc) : NULL;
    gboolean had_nm_bridge = FALSE;

    if (conn) {
        NMSettingConnection *sc = nm_connection_get_setting_connection(conn);
        if (sc) {
            const char *zone = nm_setting_connection_get_zone(sc);
            if (zone && *zone) {
                add_row(rows, _("Firewall zone"), zone);
            }
            gint met = nm_setting_connection_get_metered(sc);
            if (met == NM_METERED_YES) {
                add_row(rows, _("Metered"), _("Yes"));
            } else if (met == NM_METERED_NO) {
                add_row(rows, _("Metered"), _("No"));
            }
            const char *controller = nm_setting_connection_get_controller(sc);
            if (controller && *controller) {
                add_row(rows, _("Controller"), controller);
            }
            const char *port_type = nm_setting_connection_get_port_type(sc);
            if (port_type && *port_type) {
                add_row(rows, _("Port type"), port_type);
            }
        }

        NMSettingWired *wired = nm_connection_get_setting_wired(conn);
        if (wired) {
            const char *mac = nm_setting_wired_get_mac_address(wired);
            if (mac && *mac) {
                add_row(rows, _("MAC"), mac);
            }
            guint mtu = nm_setting_wired_get_mtu(wired);
            if (mtu > 0) {
                add_row_take(rows, _("MTU"), g_strdup_printf("%u", mtu));
            }
        }

        NMSettingWireless *wifi = nm_connection_get_setting_wireless(conn);
        if (wifi) {
            const char *mode = nm_setting_wireless_get_mode(wifi);
            if (mode && *mode) {
                add_row(rows, _("Wi-Fi mode"), mode);
            }
            const char *bssid = nm_setting_wireless_get_bssid(wifi);
            if (bssid && *bssid) {
                add_row(rows, _("BSSID"), bssid);
            }
            const char *band = nm_setting_wireless_get_band(wifi);
            if (band && *band) {
                add_row(rows, _("Band"), band);
            }
            guint mtu = nm_setting_wireless_get_mtu(wifi);
            if (mtu > 0) {
                add_row_take(rows, _("MTU"), g_strdup_printf("%u", mtu));
            }
            const char *mac = nm_setting_wireless_get_mac_address(wifi);
            if (mac && *mac) {
                add_row(rows, _("MAC"), mac);
            }
        }

        NMSettingWirelessSecurity *wsec = nm_connection_get_setting_wireless_security(conn);
        if (wsec) {
            const char *key_mgmt = nm_setting_wireless_security_get_key_mgmt(wsec);
            if (key_mgmt && *key_mgmt) {
                add_row(rows, _("Security"), key_mgmt);
            }
        }

        NMSettingVpn *vpn = nm_connection_get_setting_vpn(conn);
        if (vpn) {
            const char *svc = nm_setting_vpn_get_service_type(vpn);
            if (svc && *svc) {
                add_row(rows, _("VPN service"), svc);
            }
            const char *user = nm_setting_vpn_get_user_name(vpn);
            if (user && *user) {
                add_row(rows, _("VPN user"), user);
            }
        }

        NMSettingIPTunnel *tun = nm_connection_get_setting_ip_tunnel(conn);
        if (tun) {
            static const char *const tunnel_modes[] = {
                "unknown", "ipip",   "gre",    "sit",     "isatap", "vti",
                "ip6ip6",  "ipip6",  "ip6gre", "vti6",    "gretap", "ip6gretap",
            };
            NMIPTunnelMode mode = nm_setting_ip_tunnel_get_mode(tun);
            if (mode > 0 && (guint)mode < G_N_ELEMENTS(tunnel_modes)) {
                add_row(rows, _("Tunnel mode"), tunnel_modes[mode]);
            }
            const char *local = nm_setting_ip_tunnel_get_local(tun);
            if (local && *local) {
                add_row(rows, _("Tunnel local"), local);
            }
            const char *remote = nm_setting_ip_tunnel_get_remote(tun);
            if (remote && *remote) {
                add_row(rows, _("Tunnel remote"), remote);
            }
        }

        NMSettingBridge *br = nm_connection_get_setting_bridge(conn);
        if (br) {
            had_nm_bridge = TRUE;
            add_row(rows, _("STP"), nm_setting_bridge_get_stp(br) ? _("Yes") : _("No"));
            add_row_take(rows, _("Forward delay"),
                         g_strdup_printf("%u s", nm_setting_bridge_get_forward_delay(br)));
            add_row_take(rows, _("Hello time"),
                         g_strdup_printf("%u s", nm_setting_bridge_get_hello_time(br)));
            add_row_take(rows, _("Max age"),
                         g_strdup_printf("%u s", nm_setting_bridge_get_max_age(br)));
            add_row_take(rows, _("Priority"),
                         g_strdup_printf("%u", nm_setting_bridge_get_priority(br)));
        }

        NMSettingBond *bond = nm_connection_get_setting_bond(conn);
        if (bond) {
            const char *mode = nm_setting_bond_get_option_by_name(bond, "mode");
            if (mode && *mode) {
                add_row(rows, _("Bond mode"), mode);
            }
        }

        NMSettingVlan *vlan = nm_connection_get_setting_vlan(conn);
        if (vlan) {
            add_row_take(rows, _("VLAN id"), g_strdup_printf("%u", nm_setting_vlan_get_id(vlan)));
            const char *parent = nm_setting_vlan_get_parent(vlan);
            if (parent && *parent) {
                add_row(rows, _("VLAN parent"), parent);
            }
        }

        NMSettingWireGuard *wg =
            NM_SETTING_WIREGUARD(nm_connection_get_setting(conn, NM_TYPE_SETTING_WIREGUARD));
        if (wg) {
            add_row_take(rows, _("WireGuard peers"),
                         g_strdup_printf("%u", nm_setting_wireguard_get_peers_len(wg)));
            guint32 listen = nm_setting_wireguard_get_listen_port(wg);
            if (listen > 0) {
                add_row_take(rows, _("Listen port"), g_strdup_printf("%u", listen));
            }
        }
    }

    NMDevice *dev = find_device_for_info(client, info);
    gboolean have_live_ip = FALSE;
    if (dev) {
        const char *driver = nm_device_get_driver(dev);
        if (driver && *driver) {
            add_row(rows, _("Driver"), driver);
        }
        const char *hw = nm_device_get_hw_address(dev);
        if (hw && *hw) {
            add_row(rows, _("Hardware"), hw);
        }
        guint mtu = nm_device_get_mtu(dev);
        if (mtu > 0) {
            add_row_take(rows, _("Device MTU"), g_strdup_printf("%u", mtu));
        }
        if (NM_IS_DEVICE_WIFI(dev)) {
            NMAccessPoint *ap = nm_device_wifi_get_active_access_point(NM_DEVICE_WIFI(dev));
            if (ap) {
                char *bssid = g_strdup(nm_access_point_get_bssid(ap));
                add_row_take(rows, _("Active BSSID"), bssid);
                guint32 freq = nm_access_point_get_frequency(ap);
                if (freq) {
                    add_row_take(rows, _("Frequency"), g_strdup_printf("%u MHz", freq));
                }
                add_row_take(rows, _("Signal"),
                             g_strdup_printf("%u%%", nm_access_point_get_strength(ap)));
            }
        }
        if (NM_IS_DEVICE_ETHERNET(dev)) {
            guint32 speed = nm_device_ethernet_get_speed(NM_DEVICE_ETHERNET(dev));
            if (speed) {
                add_row_take(rows, _("Link speed"), g_strdup_printf("%u Mb/s", speed));
            }
        }
        NMIPConfig *ip4 = nm_device_get_ip4_config(dev);
        NMIPConfig *ip6 = nm_device_get_ip6_config(dev);
        if (ip4 || ip6) {
            have_live_ip = TRUE;
            add_ip_config(rows, ip4, "IPv4");
            add_ip_config(rows, ip6, "IPv6");
        }
    }

    if (!have_live_ip && conn) {
        add_setting_ip(rows, NM_SETTING_IP_CONFIG(nm_connection_get_setting_ip4_config(conn)),
                       "IPv4");
        add_setting_ip(rows, NM_SETTING_IP_CONFIG(nm_connection_get_setting_ip6_config(conn)),
                       "IPv6");
    }

    if (info->iface &&
        (ncs_conn_type_is_bridge(info->type) || ncs_iface_looks_like_bridge(info->iface))) {
        add_bridge_sys_props(rows, info->iface, !had_nm_bridge);
    } else if (info->id && ncs_iface_looks_like_bridge(info->id)) {
        add_bridge_sys_props(rows, info->id, !had_nm_bridge);
    }

    return rows;
}
