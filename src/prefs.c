/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "prefs.h"
#include "commons.h"

#include <json-glib/json-glib.h>

void ncs_prefs_init(NcsPrefs *p) {
    p->frequent_days = 7;
    p->frequent_min_count = 3;
    p->auto_rescan = TRUE;
    p->default_page = g_strdup("connections");
    p->view_mode = g_strdup("icons");
    p->theme = g_strdup("morandi");
    p->sidebar_width = 220;
    p->right_pane_visible = FALSE;
    p->right_pane_width = 300;
}

void ncs_prefs_clear(NcsPrefs *p) {
    g_clear_pointer(&p->default_page, g_free);
    g_clear_pointer(&p->view_mode, g_free);
    g_clear_pointer(&p->theme, g_free);
}

gboolean ncs_prefs_load(NcsPrefs *p, GError **error) {
    char *path = ncs_config_path("prefs.json");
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
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "prefs.json: root not object");
        goto out;
    }

    JsonObject *obj = json_node_get_object(root);
    if (json_object_has_member(obj, "frequent_days")) {
        p->frequent_days = (guint)json_object_get_int_member(obj, "frequent_days");
    }
    if (json_object_has_member(obj, "frequent_min_count")) {
        p->frequent_min_count = (guint)json_object_get_int_member(obj, "frequent_min_count");
    }
    if (json_object_has_member(obj, "auto_rescan")) {
        p->auto_rescan = json_object_get_boolean_member(obj, "auto_rescan");
    }
    if (json_object_has_member(obj, "default_page")) {
        g_free(p->default_page);
        p->default_page = g_strdup(json_object_get_string_member(obj, "default_page"));
    }
    if (json_object_has_member(obj, "view_mode")) {
        g_free(p->view_mode);
        p->view_mode = g_strdup(json_object_get_string_member(obj, "view_mode"));
    }
    if (json_object_has_member(obj, "theme")) {
        g_free(p->theme);
        p->theme = g_strdup(json_object_get_string_member(obj, "theme"));
    }
    if (json_object_has_member(obj, "sidebar_width")) {
        p->sidebar_width = (gint)json_object_get_int_member(obj, "sidebar_width");
        if (p->sidebar_width < 56) {
            p->sidebar_width = 56;
        }
        if (p->sidebar_width > 280) {
            p->sidebar_width = 280;
        }
    }
    if (json_object_has_member(obj, "right_pane_visible")) {
        p->right_pane_visible = json_object_get_boolean_member(obj, "right_pane_visible");
    }
    if (json_object_has_member(obj, "right_pane_width")) {
        p->right_pane_width = (gint)json_object_get_int_member(obj, "right_pane_width");
        if (p->right_pane_width < 180) {
            p->right_pane_width = 180;
        }
        if (p->right_pane_width > 520) {
            p->right_pane_width = 520;
        }
    }
    ok = TRUE;

out:
    g_free(path);
    g_object_unref(parser);
    return ok;
}

gboolean ncs_prefs_save(const NcsPrefs *p, GError **error) {
    char *dir = ncs_config_dir();
    if (!ncs_ensure_dir(dir, error)) {
        g_free(dir);
        return FALSE;
    }
    g_free(dir);

    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "frequent_days");
    json_builder_add_int_value(b, p->frequent_days);
    json_builder_set_member_name(b, "frequent_min_count");
    json_builder_add_int_value(b, p->frequent_min_count);
    json_builder_set_member_name(b, "auto_rescan");
    json_builder_add_boolean_value(b, p->auto_rescan);
    json_builder_set_member_name(b, "default_page");
    json_builder_add_string_value(b, p->default_page ? p->default_page : "connections");
    json_builder_set_member_name(b, "view_mode");
    json_builder_add_string_value(b, p->view_mode ? p->view_mode : "icons");
    json_builder_set_member_name(b, "theme");
    json_builder_add_string_value(b, p->theme ? p->theme : "light");
    json_builder_set_member_name(b, "sidebar_width");
    json_builder_add_int_value(b, p->sidebar_width > 0 ? p->sidebar_width : 220);
    json_builder_set_member_name(b, "right_pane_visible");
    json_builder_add_boolean_value(b, p->right_pane_visible);
    json_builder_set_member_name(b, "right_pane_width");
    json_builder_add_int_value(b, p->right_pane_width > 0 ? p->right_pane_width : 300);
    json_builder_end_object(b);

    JsonGenerator *gen = json_generator_new();
    JsonNode *root = json_builder_get_root(b);
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);

    char *path = ncs_config_path("prefs.json");
    gboolean ok = json_generator_to_file(gen, path, error);
    g_free(path);
    json_node_unref(root);
    g_object_unref(gen);
    g_object_unref(b);
    return ok;
}
