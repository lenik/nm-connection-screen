/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "history.h"
#include "commons.h"

#include <json-glib/json-glib.h>
#include <string.h>

#define NCS_HISTORY_MAX_EVENTS 2000

static void clear_event(gpointer data) {
    NcsHistoryEvent *ev = data;
    g_free(ev->uuid);
}

void ncs_history_init(NcsHistory *h) {
    h->events = g_array_new(FALSE, FALSE, sizeof(NcsHistoryEvent));
    g_array_set_clear_func(h->events, clear_event);
}

void ncs_history_clear(NcsHistory *h) {
    if (h->events) {
        g_array_free(h->events, TRUE);
        h->events = NULL;
    }
}

void ncs_history_record(NcsHistory *h, const char *uuid, guint64 ts) {
    if (!h || !uuid) {
        return;
    }
    NcsHistoryEvent ev = {.uuid = g_strdup(uuid), .ts = ts};
    g_array_append_val(h->events, ev);
    if (h->events->len > NCS_HISTORY_MAX_EVENTS) {
        g_array_remove_range(h->events, 0, h->events->len - NCS_HISTORY_MAX_EVENTS);
    }
}

guint ncs_history_count_since(const NcsHistory *h, const char *uuid, guint days, guint64 now) {
    if (!h || !uuid) {
        return 0;
    }
    guint64 cutoff = now > (guint64)days * 86400ULL ? now - (guint64)days * 86400ULL : 0;
    guint count = 0;
    for (guint i = 0; i < h->events->len; i++) {
        NcsHistoryEvent *ev = &g_array_index(h->events, NcsHistoryEvent, i);
        if (ev->ts >= cutoff && strcmp(ev->uuid, uuid) == 0) {
            count++;
        }
    }
    return count;
}

guint64 ncs_history_last_used(const NcsHistory *h, const char *uuid) {
    if (!h || !uuid) {
        return 0;
    }
    guint64 last = 0;
    for (guint i = 0; i < h->events->len; i++) {
        NcsHistoryEvent *ev = &g_array_index(h->events, NcsHistoryEvent, i);
        if (strcmp(ev->uuid, uuid) == 0 && ev->ts > last) {
            last = ev->ts;
        }
    }
    return last;
}

gboolean ncs_history_is_frequent(const NcsHistory *h, const char *uuid, guint days,
                                 guint min_count, guint64 now) {
    return ncs_history_count_since(h, uuid, days, now) >= min_count;
}

GHashTable *ncs_history_counts_since(const NcsHistory *h, guint days, guint64 now) {
    GHashTable *ht = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    if (!h) {
        return ht;
    }
    guint64 cutoff = now > (guint64)days * 86400ULL ? now - (guint64)days * 86400ULL : 0;
    for (guint i = 0; i < h->events->len; i++) {
        NcsHistoryEvent *ev = &g_array_index(h->events, NcsHistoryEvent, i);
        if (ev->ts < cutoff) {
            continue;
        }
        guint count = GPOINTER_TO_UINT(g_hash_table_lookup(ht, ev->uuid)) + 1;
        g_hash_table_insert(ht, g_strdup(ev->uuid), GUINT_TO_POINTER(count));
    }
    return ht;
}

gboolean ncs_history_load(NcsHistory *h, GError **error) {
    char *path = ncs_config_path("history.json");
    JsonParser *parser = json_parser_new();
    gboolean ok = FALSE;

    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        g_free(path);
        g_object_unref(parser);
        return TRUE;
    }

    if (!json_parser_load_from_file(parser, path, error)) {
        goto out;
    }

    JsonNode *root = json_parser_get_root(parser);
    if (!JSON_NODE_HOLDS_OBJECT(root)) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "history.json: root not object");
        goto out;
    }

    JsonObject *obj = json_node_get_object(root);
    JsonArray *arr = json_object_get_array_member(obj, "events");
    if (!arr) {
        ok = TRUE;
        goto out;
    }

    for (guint i = 0; i < json_array_get_length(arr); i++) {
        JsonObject *eo = json_array_get_object_element(arr, i);
        NcsHistoryEvent ev = {
            .uuid = g_strdup(json_object_get_string_member(eo, "uuid")),
            .ts = (guint64)json_object_get_int_member(eo, "ts"),
        };
        g_array_append_val(h->events, ev);
    }
    ok = TRUE;

out:
    g_free(path);
    g_object_unref(parser);
    return ok;
}

gboolean ncs_history_save(const NcsHistory *h, GError **error) {
    char *dir = ncs_config_dir();
    if (!ncs_ensure_dir(dir, error)) {
        g_free(dir);
        return FALSE;
    }
    g_free(dir);

    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "events");
    json_builder_begin_array(b);
    for (guint i = 0; i < h->events->len; i++) {
        NcsHistoryEvent *ev = &g_array_index(h->events, NcsHistoryEvent, i);
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "uuid");
        json_builder_add_string_value(b, ev->uuid);
        json_builder_set_member_name(b, "ts");
        json_builder_add_int_value(b, (gint64)ev->ts);
        json_builder_end_object(b);
    }
    json_builder_end_array(b);
    json_builder_end_object(b);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(b);
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);

    char *path = ncs_config_path("history.json");
    gboolean ok = json_generator_to_file(gen, path, error);
    g_free(path);
    json_node_unref(root);
    g_object_unref(gen);
    g_object_unref(b);
    return ok;
}
