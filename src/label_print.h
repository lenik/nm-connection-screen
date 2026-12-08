/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef LABEL_PRINT_H
#define LABEL_PRINT_H

#include <glib.h>

/* True when cups-client tools (lp/lpstat) are on PATH. */
gboolean ncs_label_print_cups_available(void);

/* Prefer ACLAS ESC/POS label printer via CUPS; returns newly-allocated queue name. */
char *ncs_label_printer_find(void);

/* Query paper width in millimeters when the USB device allows bidirectional I/O.
 * Falls back to fallback_mm (typically 60). */
int ncs_label_printer_paper_width_mm(int fallback_mm);

/* Print a Wi-Fi QR sticker (ESC/POS + cutter).
 * large=TRUE: big QR + larger text; large=FALSE: small QR + default text. */
gboolean ncs_label_print_wifi_qr(const char *ssid, const char *security_label, const char *payload,
                                 gboolean large, GError **error);

#endif /* LABEL_PRINT_H */
