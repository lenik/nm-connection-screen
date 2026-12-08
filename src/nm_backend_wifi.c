/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "nm_backend_private.h"

#include <string.h>

char *ncs_nm_ssid_from_bytes(GBytes *bytes) {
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

void ncs_ap_info_list_free(GPtrArray *list) {
    if (list) {
        g_ptr_array_free(list, TRUE);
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
    ncs_nm_emit_changed(backend);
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
    char *s = ncs_nm_ssid_from_bytes(bytes);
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

    char *ssid = ncs_nm_ssid_from_bytes(nm_setting_wireless_get_ssid(sw));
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
