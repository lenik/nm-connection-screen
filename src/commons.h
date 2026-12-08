/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef COMMONS_H
#define COMMONS_H

#include <glib.h>

char *ncs_config_dir(void);
char *ncs_config_path(const char *filename);
char *ncs_cache_dir(void);
char *ncs_cache_path(const char *filename);
gboolean ncs_ensure_dir(const char *path, GError **error);
char *ncs_strdup0(const char *s);
guint64 ncs_now_unix(void);

#endif /* COMMONS_H */
