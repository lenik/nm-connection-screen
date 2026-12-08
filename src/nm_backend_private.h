/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef NM_BACKEND_PRIVATE_H
#define NM_BACKEND_PRIVATE_H

#include "nm_backend.h"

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

void ncs_nm_emit_changed(NcsNmBackend *backend);
char *ncs_nm_ssid_from_bytes(GBytes *bytes);

#endif /* NM_BACKEND_PRIVATE_H */
