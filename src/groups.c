/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "groups.h"
#include "commons.h"

#include <ctype.h>
#include <json-glib/json-glib.h>
#include <string.h>

static void ncs_group_free(gpointer p) {
    NcsGroup *group = p;
    if (!group) {
        return;
    }
    g_free(group->id);
    g_free(group->name);
    g_free(group->color);
    g_free(group->icon_name);
    g_free(group->icon_path);
    if (group->members) {
        g_ptr_array_free(group->members, TRUE);
    }
    g_free(group);
}

char *ncs_group_normalize_color(const char *color) {
    if (!color || !*color) {
        return NULL;
    }
    const char *p = color;
    if (*p == '#') {
        p++;
    }
    size_t n = strlen(p);
    if (n != 6 && n != 3) {
        return NULL;
    }
    for (size_t i = 0; i < n; i++) {
        if (!isxdigit((unsigned char)p[i])) {
            return NULL;
        }
    }
    if (n == 3) {
        char a = (char)toupper((unsigned char)p[0]);
        char b = (char)toupper((unsigned char)p[1]);
        char c = (char)toupper((unsigned char)p[2]);
        return g_strdup_printf("#%c%c%c%c%c%c", a, a, b, b, c, c);
    }
    return g_strdup_printf("#%c%c%c%c%c%c", toupper((unsigned char)p[0]),
                           toupper((unsigned char)p[1]), toupper((unsigned char)p[2]),
                           toupper((unsigned char)p[3]), toupper((unsigned char)p[4]),
                           toupper((unsigned char)p[5]));
}

void ncs_groups_init(NcsGroups *g) {
    g->groups = g_ptr_array_new_with_free_func(ncs_group_free);
}

void ncs_groups_clear(NcsGroups *g) {
    if (g->groups) {
        g_ptr_array_free(g->groups, TRUE);
        g->groups = NULL;
    }
}

NcsGroup *ncs_groups_find(NcsGroups *g, const char *id) {
    if (!g || !g->groups || !id) {
        return NULL;
    }
    for (guint i = 0; i < g->groups->len; i++) {
        NcsGroup *group = g_ptr_array_index(g->groups, i);
        if (strcmp(group->id, id) == 0) {
            return group;
        }
    }
    return NULL;
}

NcsGroup *ncs_groups_add(NcsGroups *g, const char *name) {
    NcsGroup *group = g_new0(NcsGroup, 1);
    group->id = g_uuid_string_random();
    group->name = g_strdup(name ? name : "Group");
    group->order = 5; /* 0 stars (order 0–5; lower order = higher priority) */
    group->members = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(g->groups, group);
    return group;
}

gboolean ncs_groups_rename(NcsGroups *g, const char *id, const char *name) {
    NcsGroup *group = ncs_groups_find(g, id);
    if (!group || !name) {
        return FALSE;
    }
    g_free(group->name);
    group->name = g_strdup(name);
    return TRUE;
}

gboolean ncs_groups_remove(NcsGroups *g, const char *id) {
    for (guint i = 0; i < g->groups->len; i++) {
        NcsGroup *group = g_ptr_array_index(g->groups, i);
        if (strcmp(group->id, id) == 0) {
            g_ptr_array_remove_index(g->groups, i);
            return TRUE;
        }
    }
    return FALSE;
}

void ncs_group_add_member(NcsGroup *group, const char *uuid) {
    if (!group || !uuid || ncs_group_has_member(group, uuid)) {
        return;
    }
    g_ptr_array_add(group->members, g_strdup(uuid));
}

void ncs_group_remove_member(NcsGroup *group, const char *uuid) {
    if (!group || !uuid) {
        return;
    }
    for (guint i = 0; i < group->members->len; i++) {
        const char *m = g_ptr_array_index(group->members, i);
        if (strcmp(m, uuid) == 0) {
            g_ptr_array_remove_index(group->members, i);
            return;
        }
    }
}

gboolean ncs_group_has_member(const NcsGroup *group, const char *uuid) {
    if (!group || !uuid) {
        return FALSE;
    }
    for (guint i = 0; i < group->members->len; i++) {
        const char *m = g_ptr_array_index(group->members, i);
        if (strcmp(m, uuid) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

gboolean ncs_groups_is_assigned(const NcsGroups *g, const char *uuid) {
    return ncs_groups_primary_for_uuid(g, uuid) != NULL;
}

NcsGroup *ncs_groups_primary_for_uuid(const NcsGroups *g, const char *uuid) {
    if (!g || !g->groups || !uuid) {
        return NULL;
    }
    NcsGroup *best = NULL;
    for (guint i = 0; i < g->groups->len; i++) {
        NcsGroup *group = g_ptr_array_index(g->groups, i);
        if (!ncs_group_has_member(group, uuid)) {
            continue;
        }
        if (!best || group->order < best->order) {
            best = group;
        }
    }
    return best;
}

static gint cmp_group_order(gconstpointer a, gconstpointer b) {
    const NcsGroup *ga = *(const NcsGroup *const *)a;
    const NcsGroup *gb = *(const NcsGroup *const *)b;
    if (ga->order != gb->order) {
        return ga->order < gb->order ? -1 : 1;
    }
    return g_ascii_strcasecmp(ga->name ? ga->name : "", gb->name ? gb->name : "");
}

void ncs_groups_sort_by_order(NcsGroups *g) {
    if (!g || !g->groups) {
        return;
    }
    g_ptr_array_sort(g->groups, cmp_group_order);
}

gboolean ncs_groups_load(NcsGroups *g, GError **error) {
    char *path = ncs_config_path("groups.json");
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
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "groups.json: root not object");
        goto out;
    }

    JsonObject *obj = json_node_get_object(root);
    JsonArray *arr = json_object_get_array_member(obj, "groups");
    if (!arr) {
        ok = TRUE;
        goto out;
    }

    for (guint i = 0; i < json_array_get_length(arr); i++) {
        JsonObject *go = json_array_get_object_element(arr, i);
        NcsGroup *group = g_new0(NcsGroup, 1);
        group->id = g_strdup(json_object_get_string_member(go, "id"));
        group->name = g_strdup(json_object_get_string_member(go, "name"));
        group->order = (gint)json_object_get_int_member(go, "order");
        if (json_object_has_member(go, "color") &&
            JSON_NODE_HOLDS_VALUE(json_object_get_member(go, "color")) &&
            json_node_get_value_type(json_object_get_member(go, "color")) == G_TYPE_STRING) {
            const char *raw = json_object_get_string_member(go, "color");
            group->color = ncs_group_normalize_color(raw);
            /* Keep a usable fallback so a later save cannot drop the field. */
            if (!group->color && raw && *raw) {
                group->color = g_strdup(raw);
            }
        }
        if (json_object_has_member(go, "icon_name") &&
            JSON_NODE_HOLDS_VALUE(json_object_get_member(go, "icon_name")) &&
            json_node_get_value_type(json_object_get_member(go, "icon_name")) == G_TYPE_STRING) {
            group->icon_name = g_strdup(json_object_get_string_member(go, "icon_name"));
        } else if (json_object_has_member(go, "icon") &&
                   JSON_NODE_HOLDS_VALUE(json_object_get_member(go, "icon")) &&
                   json_node_get_value_type(json_object_get_member(go, "icon")) == G_TYPE_STRING) {
            /* Older / alternate key. */
            group->icon_name = g_strdup(json_object_get_string_member(go, "icon"));
        }
        if (json_object_has_member(go, "icon_path") &&
            JSON_NODE_HOLDS_VALUE(json_object_get_member(go, "icon_path")) &&
            json_node_get_value_type(json_object_get_member(go, "icon_path")) == G_TYPE_STRING) {
            group->icon_path = g_strdup(json_object_get_string_member(go, "icon_path"));
        }
        group->members = g_ptr_array_new_with_free_func(g_free);
        if (json_object_has_member(go, "members")) {
            JsonArray *mem = json_object_get_array_member(go, "members");
            for (guint j = 0; j < json_array_get_length(mem); j++) {
                g_ptr_array_add(group->members,
                                g_strdup(json_array_get_string_element(mem, j)));
            }
        }
        g_ptr_array_add(g->groups, group);
    }
    ncs_groups_sort_by_order(g);
    ok = TRUE;

out:
    g_free(path);
    g_object_unref(parser);
    return ok;
}

gboolean ncs_groups_save(const NcsGroups *g, GError **error) {
    char *dir = ncs_config_dir();
    if (!ncs_ensure_dir(dir, error)) {
        g_free(dir);
        return FALSE;
    }
    g_free(dir);

    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "groups");
    json_builder_begin_array(b);
    for (guint i = 0; i < g->groups->len; i++) {
        NcsGroup *group = g_ptr_array_index(g->groups, i);
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "id");
        json_builder_add_string_value(b, group->id);
        json_builder_set_member_name(b, "name");
        json_builder_add_string_value(b, group->name);
        json_builder_set_member_name(b, "order");
        json_builder_add_int_value(b, group->order);
        if (group->color && *group->color) {
            json_builder_set_member_name(b, "color");
            json_builder_add_string_value(b, group->color);
        }
        if (group->icon_name && *group->icon_name) {
            json_builder_set_member_name(b, "icon_name");
            json_builder_add_string_value(b, group->icon_name);
        }
        if (group->icon_path && *group->icon_path) {
            json_builder_set_member_name(b, "icon_path");
            json_builder_add_string_value(b, group->icon_path);
        }
        json_builder_set_member_name(b, "members");
        json_builder_begin_array(b);
        for (guint j = 0; j < group->members->len; j++) {
            json_builder_add_string_value(b, g_ptr_array_index(group->members, j));
        }
        json_builder_end_array(b);
        json_builder_end_object(b);
    }
    json_builder_end_array(b);
    json_builder_end_object(b);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(b);
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);

    char *path = ncs_config_path("groups.json");
    gboolean ok = json_generator_to_file(gen, path, error);
    g_free(path);
    json_node_unref(root);
    g_object_unref(gen);
    g_object_unref(b);
    return ok;
}
