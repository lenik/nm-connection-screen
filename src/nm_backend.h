/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef NM_BACKEND_H
#define NM_BACKEND_H

#include <NetworkManager.h>
#include <glib.h>

typedef enum {
    NCS_CONN_STATE_UNKNOWN = 0,
    NCS_CONN_STATE_DISCONNECTED,
    NCS_CONN_STATE_ACTIVATING,
    NCS_CONN_STATE_ACTIVATED,
    NCS_CONN_STATE_DEACTIVATING,
} NcsConnState;

typedef struct {
    char *uuid;
    char *id;
    char *type; /* NM connection type string */
    char *ssid; /* wireless SSID if any */
    char *iface; /* bound interface name if known */
    char *detail; /* secondary label (e.g. bridge purpose) */
    char *scope; /* e.g. docker/cicc for container bridges; NULL otherwise */
    NcsConnState state;
    gboolean visible;
    /* FALSE for Wi-Fi whose SSID is not in the current scan (→ History). */
    gboolean available;
    gboolean autoconnect;
    /* NM profile last-success timestamp (unix seconds), 0 if never. */
    guint64 last_nm_ts;
    /* Current link rate in kbit/s when known (0 if idle/unknown). */
    guint32 rate_kbps;
    /* Best matching AP strength 0–100 for nearby Wi-Fi; 0 if unknown/unavailable. */
    guint8 strength;
    /* Highest observed PHY label, e.g. "802.11ac"; NULL if unknown/non-Wi-Fi. */
    char *wifi_std;
} NcsConnInfo;

typedef struct {
    char *ssid;
    char *bssid;
    guint32 frequency;
    guint32 channel;
    guint8 strength; /* 0-100 */
    gint8 strength_dbm; /* approximate */
    char *security; /* WPA2, Open, ... */
    char *band;     /* 2.4 / 5 / 6 */
    gboolean active;
} NcsApInfo;

typedef struct NcsNmBackend NcsNmBackend;

typedef void (*NcsNmChangedFn)(NcsNmBackend *backend, gpointer user_data);
typedef void (*NcsNmActivatedFn)(NcsNmBackend *backend, const char *uuid, gpointer user_data);
typedef void (*NcsNmErrorFn)(NcsNmBackend *backend, const char *message, gpointer user_data);

NcsNmBackend *ncs_nm_backend_new(GError **error);
void ncs_nm_backend_free(NcsNmBackend *backend);

void ncs_nm_backend_set_changed_cb(NcsNmBackend *backend, NcsNmChangedFn cb, gpointer user_data);
void ncs_nm_backend_set_activated_cb(NcsNmBackend *backend, NcsNmActivatedFn cb, gpointer user_data);
void ncs_nm_backend_set_error_cb(NcsNmBackend *backend, NcsNmErrorFn cb, gpointer user_data);

/* Caller frees with ncs_conn_info_list_free. */
GPtrArray *ncs_nm_backend_list_connections(NcsNmBackend *backend);
void ncs_conn_info_list_free(GPtrArray *list);

void ncs_nm_backend_activate(NcsNmBackend *backend, const char *uuid);
void ncs_nm_backend_deactivate(NcsNmBackend *backend, const char *uuid);

/* UUID currently activating/deactivating, or NULL. */
const char *ncs_nm_backend_pending_uuid(NcsNmBackend *backend);

gboolean ncs_nm_backend_has_wifi(NcsNmBackend *backend);
void ncs_nm_backend_request_wifi_scan(NcsNmBackend *backend);

/* Caller frees with ncs_ap_info_list_free. */
GPtrArray *ncs_nm_backend_list_access_points(NcsNmBackend *backend);
void ncs_ap_info_list_free(GPtrArray *list);

NMClient *ncs_nm_backend_client(NcsNmBackend *backend);

gboolean ncs_nm_backend_conn_is_wifi(NcsNmBackend *backend, const char *uuid);

/* Build a WIFI: QR payload for phones. Callback owns no args (copy if needed).
 * security_label is a short UI string (Open / WPA / WEP). error is set on failure. */
typedef void (*NcsNmWifiQrCb)(NcsNmBackend *backend, const char *payload, const char *ssid,
                              const char *security_label, const char *error, gpointer user_data);
void ncs_nm_backend_wifi_qr(NcsNmBackend *backend, const char *uuid, NcsNmWifiQrCb cb,
                            gpointer user_data);

#endif /* NM_BACKEND_H */
