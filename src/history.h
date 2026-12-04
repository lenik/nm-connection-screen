/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef HISTORY_H
#define HISTORY_H

#include <glib.h>

typedef struct {
    char *uuid;
    guint64 ts;
} NcsHistoryEvent;

typedef struct {
    GArray *events; /* NcsHistoryEvent */
} NcsHistory;

void ncs_history_init(NcsHistory *h);
void ncs_history_clear(NcsHistory *h);
gboolean ncs_history_load(NcsHistory *h, GError **error);
gboolean ncs_history_save(const NcsHistory *h, GError **error);

void ncs_history_record(NcsHistory *h, const char *uuid, guint64 ts);

/* Count activations of uuid since (now - days*86400). */
guint ncs_history_count_since(const NcsHistory *h, const char *uuid, guint days, guint64 now);

/* Most recent activation timestamp, or 0 if never. */
guint64 ncs_history_last_used(const NcsHistory *h, const char *uuid);

gboolean ncs_history_is_frequent(const NcsHistory *h, const char *uuid, guint days,
                                 guint min_count, guint64 now);

/* Caller frees with g_hash_table_unref. Keys are uuid strings, values are guint counts. */
GHashTable *ncs_history_counts_since(const NcsHistory *h, guint days, guint64 now);

#endif /* HISTORY_H */
