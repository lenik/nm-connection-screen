/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "icons_meta.h"
#include "commons.h"

#include <json-glib/json-glib.h>
#include <string.h>

static void icon_entry_free(gpointer p) {
    NcsIconEntry *e = p;
    if (!e) {
        return;
    }
    g_free(e->path);
    g_free(e->icon_name);
    g_free(e);
}

void ncs_icons_init(NcsIcons *icons) {
    icons->by_uuid = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, icon_entry_free);
}

void ncs_icons_clear(NcsIcons *icons) {
    g_clear_pointer(&icons->by_uuid, g_hash_table_unref);
}

const char *ncs_default_icon_for_type(const char *connection_type) {
    if (!connection_type) {
        return "network-wired-symbolic";
    }
    if (g_str_has_prefix(connection_type, "802-11-wireless") ||
        strcmp(connection_type, "wifi") == 0) {
        return "network-wireless-symbolic";
    }
    if (g_str_has_prefix(connection_type, "802-3-ethernet") ||
        strcmp(connection_type, "ethernet") == 0) {
        return "network-wired-symbolic";
    }
    if (g_str_has_prefix(connection_type, "vpn") || g_str_has_prefix(connection_type, "wireguard") ||
        g_str_has_prefix(connection_type, "amneziawg")) {
        return "network-vpn-symbolic";
    }
    if (g_str_has_prefix(connection_type, "bluetooth")) {
        return "bluetooth-active-symbolic";
    }
    if (g_str_has_prefix(connection_type, "gsm") || g_str_has_prefix(connection_type, "cdma") ||
        strcmp(connection_type, "modem") == 0) {
        return "network-cellular-symbolic";
    }
    if (g_str_has_prefix(connection_type, "bridge") || g_str_has_prefix(connection_type, "bond") ||
        g_str_has_prefix(connection_type, "team") || g_str_has_prefix(connection_type, "vlan") ||
        g_str_has_prefix(connection_type, "tun") || g_str_has_prefix(connection_type, "veth") ||
        g_str_has_prefix(connection_type, "loopback") || g_str_has_prefix(connection_type, "ovs")) {
        return "network-workgroup-symbolic";
    }
    return "network-workgroup-symbolic";
}

const NcsIconEntry *ncs_icons_get(const NcsIcons *icons, const char *uuid) {
    if (!icons || !uuid) {
        return NULL;
    }
    return g_hash_table_lookup(icons->by_uuid, uuid);
}

void ncs_icons_set_path(NcsIcons *icons, const char *uuid, const char *path) {
    if (!icons || !uuid) {
        return;
    }
    NcsIconEntry *e = g_hash_table_lookup(icons->by_uuid, uuid);
    if (!e) {
        e = g_new0(NcsIconEntry, 1);
        g_hash_table_insert(icons->by_uuid, g_strdup(uuid), e);
    }
    g_free(e->path);
    e->path = ncs_strdup0(path);
    g_clear_pointer(&e->icon_name, g_free);
}

void ncs_icons_set_name(NcsIcons *icons, const char *uuid, const char *icon_name) {
    if (!icons || !uuid) {
        return;
    }
    NcsIconEntry *e = g_hash_table_lookup(icons->by_uuid, uuid);
    if (!e) {
        e = g_new0(NcsIconEntry, 1);
        g_hash_table_insert(icons->by_uuid, g_strdup(uuid), e);
    }
    g_free(e->icon_name);
    e->icon_name = ncs_strdup0(icon_name);
    g_clear_pointer(&e->path, g_free);
}

void ncs_icons_clear_uuid(NcsIcons *icons, const char *uuid) {
    if (!icons || !uuid) {
        return;
    }
    g_hash_table_remove(icons->by_uuid, uuid);
}

gboolean ncs_icons_load(NcsIcons *icons, GError **error) {
    char *path = ncs_config_path("icons.json");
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
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "icons.json: root not object");
        goto out;
    }

    JsonObject *obj = json_node_get_object(root);
    if (!json_object_has_member(obj, "icons")) {
        ok = TRUE;
        goto out;
    }

    JsonObject *map = json_object_get_object_member(obj, "icons");
    GList *keys = json_object_get_members(map);
    for (GList *l = keys; l; l = l->next) {
        const char *uuid = l->data;
        JsonObject *eo = json_object_get_object_member(map, uuid);
        NcsIconEntry *e = g_new0(NcsIconEntry, 1);
        if (json_object_has_member(eo, "path") &&
            JSON_NODE_HOLDS_VALUE(json_object_get_member(eo, "path")) &&
            json_node_get_value_type(json_object_get_member(eo, "path")) == G_TYPE_STRING) {
            e->path = g_strdup(json_object_get_string_member(eo, "path"));
        }
        if (json_object_has_member(eo, "icon_name") &&
            JSON_NODE_HOLDS_VALUE(json_object_get_member(eo, "icon_name")) &&
            json_node_get_value_type(json_object_get_member(eo, "icon_name")) == G_TYPE_STRING) {
            e->icon_name = g_strdup(json_object_get_string_member(eo, "icon_name"));
        }
        g_hash_table_insert(icons->by_uuid, g_strdup(uuid), e);
    }
    g_list_free(keys);
    ok = TRUE;

out:
    g_free(path);
    g_object_unref(parser);
    return ok;
}

gboolean ncs_icons_save(const NcsIcons *icons, GError **error) {
    char *dir = ncs_config_dir();
    if (!ncs_ensure_dir(dir, error)) {
        g_free(dir);
        return FALSE;
    }
    g_free(dir);

    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "icons");
    json_builder_begin_object(b);

    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, icons->by_uuid);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        const char *uuid = key;
        NcsIconEntry *e = value;
        json_builder_set_member_name(b, uuid);
        json_builder_begin_object(b);
        if (e->path) {
            json_builder_set_member_name(b, "path");
            json_builder_add_string_value(b, e->path);
        }
        if (e->icon_name) {
            json_builder_set_member_name(b, "icon_name");
            json_builder_add_string_value(b, e->icon_name);
        }
        json_builder_end_object(b);
    }

    json_builder_end_object(b);
    json_builder_end_object(b);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(b);
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);

    char *path = ncs_config_path("icons.json");
    gboolean ok = json_generator_to_file(gen, path, error);
    g_free(path);
    json_node_unref(root);
    g_object_unref(gen);
    g_object_unref(b);
    return ok;
}
