/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "qr_util.h"

#include <qrencode.h>
#include <string.h>

GdkTexture *ncs_qr_texture_new(const char *text, int scale, GError **error) {
    if (!text || !*text) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "empty QR payload");
        return NULL;
    }
    if (scale < 2) {
        scale = 2;
    }
    if (scale > 16) {
        scale = 16;
    }

    QRcode *qr = QRcode_encodeString8bit(text, 0, QR_ECLEVEL_M);
    if (!qr) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "QR encode failed");
        return NULL;
    }

    const int quiet = 4; /* modules of white border */
    const int modules = qr->width + quiet * 2;
    const int px = modules * scale;
    const gsize stride = (gsize)px * 4;
    guchar *pixels = g_malloc0(stride * (gsize)px);

    for (int y = 0; y < qr->width; y++) {
        for (int x = 0; x < qr->width; x++) {
            if (!(qr->data[y * qr->width + x] & 1)) {
                continue;
            }
            int ox = (x + quiet) * scale;
            int oy = (y + quiet) * scale;
            for (int dy = 0; dy < scale; dy++) {
                guchar *row = pixels + (gsize)(oy + dy) * stride;
                for (int dx = 0; dx < scale; dx++) {
                    guchar *p = row + (ox + dx) * 4;
                    p[0] = 0;
                    p[1] = 0;
                    p[2] = 0;
                    p[3] = 255;
                }
            }
        }
    }

    /* White background was zeroed alpha — fill opaque white for unset pixels. */
    for (gsize i = 0; i < stride * (gsize)px; i += 4) {
        if (pixels[i + 3] == 0) {
            pixels[i] = 255;
            pixels[i + 1] = 255;
            pixels[i + 2] = 255;
            pixels[i + 3] = 255;
        }
    }

    QRcode_free(qr);

    GBytes *bytes = g_bytes_new_take(pixels, stride * (gsize)px);
    GdkTexture *tex = gdk_memory_texture_new(px, px, GDK_MEMORY_R8G8B8A8, bytes, stride);
    g_bytes_unref(bytes);
    return tex;
}
