/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef STOCK_ICONS_H
#define STOCK_ICONS_H

#include <glib.h>
#include <gtk/gtk.h>

/* Tabler Icons: bundled subset under PKGDATADIR/tabler-icons/outline, plus
 * optional system package (meson -Dtabler_icons_prefix=, Recommends). */

#define NCS_TABLER_PREFIX "tabler:"

/* Curated short list (NULL-terminated). */
const char *const *ncs_stock_icon_names(void);

/* All outline basenames (lazy-scanned). Do not free; owned by module. */
const GPtrArray *ncs_stock_icon_catalog(void);

/* Filter catalog by keyword (case-insensitive substring on name).
 * Caller owns the returned GPtrArray of const char* (names borrowed). */
GPtrArray *ncs_stock_icon_search(const char *keyword, guint limit);

/* Absolute path to outline SVG, or NULL if missing. Caller does not free. */
const char *ncs_stock_icon_path(const char *name);

/* True if name is a tabler:… stock reference or known outline basename. */
gboolean ncs_stock_icon_is_ref(const char *icon_name);

/* Resolve theme name / tabler:ref / path into a GtkImage. */
void ncs_stock_icon_apply(GtkImage *image, const char *icon_name, const char *icon_path,
                          const char *fallback);

/* GIcon for menus: prefers outline SVG FileIcon, else themed. Caller unrefs. */
GIcon *ncs_stock_gicon(const char *icon_name, const char *icon_path);

/* Strip optional "tabler:" prefix; returns pointer into icon_name or "". */
const char *ncs_stock_icon_basename(const char *icon_name);

#endif /* STOCK_ICONS_H */
