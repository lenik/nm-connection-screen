/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Aclas LPBCCFN / LPB3X-class linerless label printers speak ESC/POS over USB.
 * Jobs go through CUPS (raw). Layout: ~8 mm margins, centered QR + large text.
 */

#include "label_print.h"

#include <bas/locale/i18n.h>

#include <cups/cups.h>
#include <errno.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <qrencode.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define NCS_LABEL_DPI 203
#define NCS_LABEL_DEFAULT_WIDTH_MM 60
#define NCS_LABEL_MARGIN_MM 8

static int mm_to_dots(int mm) {
    /* 203 dpi → dots = mm * 203 / 25.4 */
    return (mm * NCS_LABEL_DPI * 10 + 127) / 254;
}

static char *encode_printer_text(const char *utf8) {
    if (!utf8) {
        return g_strdup("");
    }
    gsize read = 0;
    gsize written = 0;
    GError *err = NULL;
    char *out = g_convert(utf8, -1, "GB18030", "UTF-8", &read, &written, &err);
    if (out) {
        return out;
    }
    g_clear_error(&err);
    GString *s = g_string_new(NULL);
    for (const char *p = utf8; *p; p++) {
        g_string_append_c(s, (guchar)*p < 0x80 ? *p : '?');
    }
    return g_string_free(s, FALSE);
}

/* Extract P: field from WIFI:… payload (handles backslash escapes). */
static char *wifi_payload_password(const char *payload) {
    if (!payload) {
        return NULL;
    }
    const char *p = strstr(payload, ";P:");
    if (!p) {
        return NULL;
    }
    p += 3;
    GString *out = g_string_new(NULL);
    for (const char *s = p; *s; s++) {
        if (*s == '\\' && s[1]) {
            g_string_append_c(out, s[1]);
            s++;
            continue;
        }
        if (*s == ';') {
            break;
        }
        g_string_append_c(out, *s);
    }
    if (out->len == 0) {
        g_string_free(out, TRUE);
        return NULL;
    }
    return g_string_free(out, FALSE);
}

gboolean ncs_label_print_cups_available(void) {
    char *lpstat = g_find_program_in_path("lpstat");
    if (lpstat) {
        g_free(lpstat);
        return TRUE;
    }
    char *lp = g_find_program_in_path("lp");
    if (lp) {
        g_free(lp);
        return TRUE;
    }
    return FALSE;
}

char *ncs_label_printer_find(void) {
    cups_dest_t *dests = NULL;
    int n = cupsGetDests(&dests);
    char *found = NULL;
    for (int i = 0; i < n; i++) {
        const char *name = dests[i].name ? dests[i].name : "";
        const char *info = cupsGetOption("printer-info", dests[i].num_options, dests[i].options);
        const char *uri = cupsGetOption("device-uri", dests[i].num_options, dests[i].options);
        const char *make = cupsGetOption("printer-make-and-model", dests[i].num_options,
                                         dests[i].options);
        gboolean match = FALSE;
        if (g_ascii_strcasecmp(name, "ACLAS_LPBCCFN") == 0 || g_str_has_prefix(name, "ACLAS")) {
            match = TRUE;
        }
        if (!match && uri && (strstr(uri, "ACLAS") || strstr(uri, "0483"))) {
            match = TRUE;
        }
        if (!match && info && strstr(info, "ACLAS")) {
            match = TRUE;
        }
        if (!match && make && strstr(make, "ACLAS")) {
            match = TRUE;
        }
        if (match) {
            found = g_strdup(name);
            break;
        }
    }
    cupsFreeDests(n, dests);
    return found;
}

static int open_usblp_rw(void) {
    for (int i = 0; i < 8; i++) {
        char path[64];
        g_snprintf(path, sizeof(path), "/dev/usb/lp%d", i);
        int fd = open(path, O_RDWR | O_NONBLOCK);
        if (fd >= 0) {
            return fd;
        }
    }
    return -1;
}

int ncs_label_printer_paper_width_mm(int fallback_mm) {
    if (fallback_mm <= 0) {
        fallback_mm = NCS_LABEL_DEFAULT_WIDTH_MM;
    }

    static int cached_mm = 0;
    if (cached_mm >= 40 && cached_mm <= 90) {
        return cached_mm;
    }

    int fd = open_usblp_rw();
    if (fd < 0) {
        return fallback_mm;
    }

    unsigned char drain[128];
    while (read(fd, drain, sizeof(drain)) > 0) {
    }

    const unsigned char init[] = {0x1b, 0x40};
    const unsigned char cmd[] = {0x1d, 0x28, 0x45, 0x02, 0x00, 0x06, 0x03};
    if (write(fd, init, sizeof(init)) < 0 || write(fd, cmd, sizeof(cmd)) < 0) {
        close(fd);
        return fallback_mm;
    }

    unsigned char buf[64];
    ssize_t n = 0;
    for (int attempt = 0; attempt < 10; attempt++) {
        usleep(50000);
        n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            break;
        }
    }
    while (read(fd, drain, sizeof(drain)) > 0) {
    }
    close(fd);

    if (n < 3) {
        return fallback_mm;
    }

    int start = -1;
    for (ssize_t i = 0; i < n; i++) {
        if (buf[i] == 0x1f) {
            start = (int)i + 1;
            break;
        }
    }
    if (start < 0) {
        start = 0;
        while (start < n && (buf[start] < '0' || buf[start] > '9')) {
            start++;
        }
    }
    if (start < 0 || start >= n) {
        return fallback_mm;
    }

    char num[16];
    int j = 0;
    for (ssize_t i = start; i < n && j < (int)sizeof(num) - 1; i++) {
        if (buf[i] < '0' || buf[i] > '9') {
            break;
        }
        num[j++] = (char)buf[i];
    }
    num[j] = 0;
    if (j == 0) {
        return fallback_mm;
    }
    int mm = atoi(num);
    if (mm >= 200 && mm <= 1200) {
        mm = (mm + 5) / 10;
    }
    if (mm < 40 || mm > 90) {
        return fallback_mm;
    }
    cached_mm = mm;
    return mm;
}

static int qr_module_count(const char *payload) {
    if (!payload || !*payload) {
        return 33;
    }
    QRcode *qr = QRcode_encodeString8bit(payload, 0, QR_ECLEVEL_M);
    if (!qr) {
        return 33;
    }
    int w = qr->width;
    QRcode_free(qr);
    return w > 0 ? w : 33;
}

static void append_centered_line(GByteArray *out, const char *utf8) {
    char *enc = encode_printer_text(utf8);
    g_byte_array_append(out, (const guint8 *)enc, (guint)strlen(enc));
    g_byte_array_append(out, (const guint8 *)"\n", 1);
    g_free(enc);
}

static GByteArray *build_wifi_qr_job(const char *ssid, const char *security_label,
                                     const char *password, const char *payload,
                                     int paper_width_mm, gboolean large) {
    if (paper_width_mm < 40) {
        paper_width_mm = NCS_LABEL_DEFAULT_WIDTH_MM;
    }
    if (paper_width_mm > 90) {
        paper_width_mm = 90;
    }

    int margin_dots = mm_to_dots(NCS_LABEL_MARGIN_MM);
    int paper_dots = mm_to_dots(paper_width_mm);
    int max_qr_dots = paper_dots - 2 * margin_dots;
    if (max_qr_dots < 120) {
        max_qr_dots = paper_dots * 3 / 4;
    }

    /* Equal gap between title↔QR and QR↔footer text (~3.5 mm). */
    int gap_dots = mm_to_dots(4);
    if (gap_dots < 16) {
        gap_dots = 16;
    }
    if (gap_dots > 255) {
        gap_dots = 255;
    }

    int modules = qr_module_count(payload);
    int module_size;
    guint8 text_mag;
    if (large) {
        module_size = max_qr_dots / modules;
        if (module_size < 2) {
            module_size = 2;
        }
        if (module_size > 8) {
            module_size = 8;
        }
        while (module_size > 2 && module_size * modules > max_qr_dots) {
            module_size--;
        }
        text_mag = paper_width_mm >= 70 ? 0x22 : 0x11; /* 2x / 3x with large QR */
    } else {
        module_size = 3;
        while (module_size > 2 && module_size * modules > max_qr_dots) {
            module_size--;
        }
        text_mag = 0x00; /* original 1x font with small QR */
    }

    GByteArray *out = g_byte_array_new();
    const unsigned char init[] = {0x1b, 0x40};
    g_byte_array_append(out, init, sizeof(init));

    /* Motion unit = 1/203 inch so ESC J / cut feeds are in dots. */
    guint8 gs_p[] = {0x1d, 0x50, (guint8)NCS_LABEL_DPI, (guint8)NCS_LABEL_DPI};
    g_byte_array_append(out, gs_p, sizeof(gs_p));

    /* Center everything on the full paper width (QR and text share the same axis). */
    const unsigned char center[] = {0x1b, 0x61, 0x01};
    g_byte_array_append(out, center, sizeof(center));

    /* Top margin ≈ side margin. */
    guint8 feed_top[] = {0x1b, 0x4a, (guint8)(margin_dots > 255 ? 255 : margin_dots)};
    g_byte_array_append(out, feed_top, sizeof(feed_top));

    guint8 gs_bang[] = {0x1d, 0x21, text_mag};
    g_byte_array_append(out, gs_bang, sizeof(gs_bang));

    append_centered_line(out, ssid && *ssid ? ssid : "Wi-Fi");

    /* Title → QR gap (same as QR → footer). */
    guint8 gap_cmd[] = {0x1b, 0x4a, (guint8)gap_dots};
    g_byte_array_append(out, gap_cmd, sizeof(gap_cmd));

    /* GS ( k — QR Code model 2, ECC M. */
    const unsigned char qr_model[] = {0x1d, 0x28, 0x6b, 0x04, 0x00, 0x31, 0x41, 0x32, 0x00};
    guint8 qr_size[] = {0x1d, 0x28, 0x6b, 0x03, 0x00, 0x31, 0x43, (guint8)module_size};
    const unsigned char qr_ecc[] = {0x1d, 0x28, 0x6b, 0x03, 0x00, 0x31, 0x45, 0x31};
    g_byte_array_append(out, qr_model, sizeof(qr_model));
    g_byte_array_append(out, qr_size, sizeof(qr_size));
    g_byte_array_append(out, qr_ecc, sizeof(qr_ecc));

    gsize plen = payload ? strlen(payload) : 0;
    guint store_len = (guint)(3 + plen);
    guint8 hdr[5] = {0x1d, 0x28, 0x6b, (guint8)(store_len & 0xff),
                     (guint8)((store_len >> 8) & 0xff)};
    g_byte_array_append(out, hdr, sizeof(hdr));
    const guint8 store_fn[] = {0x31, 0x50, 0x30};
    g_byte_array_append(out, store_fn, sizeof(store_fn));
    if (payload && plen) {
        g_byte_array_append(out, (const guint8 *)payload, (guint)plen);
    }
    const unsigned char qr_print[] = {0x1d, 0x28, 0x6b, 0x03, 0x00, 0x31, 0x51, 0x30};
    g_byte_array_append(out, qr_print, sizeof(qr_print));

    /* QR → footer gap (matches title → QR). */
    g_byte_array_append(out, gap_cmd, sizeof(gap_cmd));

    g_byte_array_append(out, gs_bang, sizeof(gs_bang));
    g_byte_array_append(out, center, sizeof(center));

    if (ssid && *ssid) {
        char *line = g_strdup_printf(_("SSID: %s"), ssid);
        append_centered_line(out, line);
        g_free(line);
    }
    {
        char *pwd = password && *password ? g_strdup(password) : wifi_payload_password(payload);
        if (pwd && *pwd) {
            char *line = g_strdup_printf(_("Password: %s"), pwd);
            append_centered_line(out, line);
            g_free(line);
        }
        g_free(pwd);
    }
    (void)security_label; /* Do not print WPA/security on the sticker. */

    /* Bottom margin ≈ top margin, then cut. */
    int bottom = margin_dots;
    if (bottom > 255) {
        bottom = 255;
    }
    guint8 cut[] = {0x1d, 0x56, 0x41, (guint8)bottom};
    g_byte_array_append(out, cut, sizeof(cut));

    return out;
}

gboolean ncs_label_print_wifi_qr(const char *ssid, const char *security_label, const char *payload,
                                 gboolean large, GError **error) {
    if (!payload || !*payload) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "missing QR payload");
        return FALSE;
    }

    char *printer = ncs_label_printer_find();
    if (!printer) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                    "No ACLAS label printer found in CUPS (expected ACLAS_LPBCCFN)");
        return FALSE;
    }

    int width_mm = ncs_label_printer_paper_width_mm(NCS_LABEL_DEFAULT_WIDTH_MM);
    char *password = wifi_payload_password(payload);
    GByteArray *job =
        build_wifi_qr_job(ssid, security_label, password, payload, width_mm, large);
    g_free(password);

    char *path = g_build_filename(g_get_tmp_dir(), "ncs-wifi-qr-XXXXXX.bin", NULL);
    int fd = g_mkstemp(path);
    if (fd < 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "temp file: %s", g_strerror(errno));
        g_byte_array_unref(job);
        g_free(path);
        g_free(printer);
        return FALSE;
    }
    if (write(fd, job->data, job->len) != (ssize_t)job->len) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "write temp: %s", g_strerror(errno));
        close(fd);
        unlink(path);
        g_byte_array_unref(job);
        g_free(path);
        g_free(printer);
        return FALSE;
    }
    close(fd);
    g_byte_array_unref(job);

    cups_option_t *options = NULL;
    int num_options = cupsAddOption("document-format", "application/vnd.cups-raw", 0, &options);

    int job_id = cupsPrintFile(printer, path, "Wi-Fi QR label", num_options, options);
    cupsFreeOptions(num_options, options);
    unlink(path);
    g_free(path);

    if (job_id <= 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "CUPS print failed on %s: %s", printer,
                    cupsLastErrorString());
        g_free(printer);
        return FALSE;
    }
    g_free(printer);
    return TRUE;
}
