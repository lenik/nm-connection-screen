/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "history.h"

#include <stdio.h>

static int failures;

static void expect_eq_uint(const char *name, guint got, guint want) {
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %u want %u\n", name, got, want);
        failures++;
    }
}

static void expect_true(const char *name, int cond) {
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", name);
        failures++;
    }
}

int main(void) {
    NcsHistory h;
    ncs_history_init(&h);

    guint64 now = 1700000000ULL;
    ncs_history_record(&h, "aaa", now - 86400);
    ncs_history_record(&h, "aaa", now - 3600);
    ncs_history_record(&h, "aaa", now - 10);
    ncs_history_record(&h, "bbb", now - 10);
    ncs_history_record(&h, "aaa", now - 20 * 86400ULL);

    expect_eq_uint("count 7d aaa", ncs_history_count_since(&h, "aaa", 7, now), 3);
    expect_eq_uint("count 7d bbb", ncs_history_count_since(&h, "bbb", 7, now), 1);
    expect_true("frequent aaa", ncs_history_is_frequent(&h, "aaa", 7, 3, now));
    expect_true("not frequent bbb", !ncs_history_is_frequent(&h, "bbb", 7, 3, now));
    expect_true("last aaa", ncs_history_last_used(&h, "aaa") == now - 10);
    expect_true("last none", ncs_history_last_used(&h, "zzz") == 0);

    GHashTable *counts = ncs_history_counts_since(&h, 7, now);
    expect_eq_uint("ht aaa", GPOINTER_TO_UINT(g_hash_table_lookup(counts, "aaa")), 3);
    expect_eq_uint("ht bbb", GPOINTER_TO_UINT(g_hash_table_lookup(counts, "bbb")), 1);
    g_hash_table_unref(counts);

    ncs_history_clear(&h);
    return failures == 0 ? 0 : 1;
}
