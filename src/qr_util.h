/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef QR_UTIL_H
#define QR_UTIL_H

#include <gdk/gdk.h>

/* Render text as a QR GdkTexture (caller unrefs). scale = pixels per module. */
GdkTexture *ncs_qr_texture_new(const char *text, int scale, GError **error);

#endif /* QR_UTIL_H */
