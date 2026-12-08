/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "nm_backend_private.h"

#include <string.h>

static void clear_watched_ac(NcsNmBackend *backend) {
    if (backend->watched_ac) {
        if (backend->watched_ac_sig) {
            g_signal_handler_disconnect(backend->watched_ac, backend->watched_ac_sig);
            backend->watched_ac_sig = 0;
        }
        g_clear_object(&backend->watched_ac);
    }
}

void ncs_nm_emit_changed(NcsNmBackend *backend) {
    if (backend->changed_cb) {
        backend->changed_cb(backend, backend->changed_data);
    }
}

static void on_nm_notify(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)obj;
    (void)pspec;
    ncs_nm_emit_changed(user_data);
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

static void finish_pending_success(NcsNmBackend *backend, const char *uuid) {
    clear_watched_ac(backend);
    char *u = g_strdup(uuid);
    gboolean was_deactivate = backend->pending_is_deactivate;
    g_clear_pointer(&backend->pending_uuid, g_free);
    backend->pending_is_deactivate = FALSE;
    ncs_nm_emit_changed(backend);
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
    ncs_nm_emit_changed(backend);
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
            ncs_nm_emit_changed(backend);
        } else {
            finish_pending_error(backend, "Activation failed");
        }
        return;
    }
    ncs_nm_emit_changed(backend);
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
    ncs_nm_emit_changed(backend);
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
            char *label = ncs_nm_ssid_from_bytes(nm_access_point_get_ssid(ap));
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
    ncs_nm_emit_changed(backend);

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
    ncs_nm_emit_changed(backend); /* optimistic ACTIVATING in the UI */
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
            ncs_nm_emit_changed(backend);
            nm_client_deactivate_connection_async(backend->client, ac, NULL, deactivate_cb,
                                                  backend);
            return;
        }
    }
}
