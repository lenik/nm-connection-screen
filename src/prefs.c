/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "prefs.h"
#include "paths.h"

#include <json-glib/json-glib.h>
#include <string.h>

void ncs_prefs_init(NcsPrefs *p) {
    p->frequent_days = 7;
    p->frequent_min_count = 3;
    p->auto_rescan = TRUE;
    p->default_page = g_strdup("connections");
    p->view_mode = g_strdup("icons");
    p->theme = g_strdup("morandi");
    p->sidebar_width = 256; /* ~16em; raised at runtime via app_expanded_sidebar_width */
    p->right_pane_visible = FALSE;
    p->right_pane_width = 360;
    p->grouping = FALSE;
    p->icon_zoom = 1.0;
    p->icon_zoom_user = FALSE;
    p->large_icons = FALSE;
    p->large_icons_user = FALSE;
    p->window_width = 1220;
    p->window_height = 780;
    p->window_width_compact = 1000;
    p->window_height_compact = 700;
    p->favorites = g_ptr_array_new_with_free_func(g_free);
    p->hidden = g_ptr_array_new_with_free_func(g_free);
}

void ncs_prefs_clear(NcsPrefs *p) {
    g_clear_pointer(&p->default_page, g_free);
    g_clear_pointer(&p->view_mode, g_free);
    g_clear_pointer(&p->theme, g_free);
    if (p->favorites) {
        g_ptr_array_free(p->favorites, TRUE);
        p->favorites = NULL;
    }
    if (p->hidden) {
        g_ptr_array_free(p->hidden, TRUE);
        p->hidden = NULL;
    }
}

gboolean ncs_prefs_is_favorite(const NcsPrefs *p, const char *uuid) {
    if (!p || !p->favorites || !uuid || !*uuid) {
        return FALSE;
    }
    for (guint i = 0; i < p->favorites->len; i++) {
        if (strcmp(g_ptr_array_index(p->favorites, i), uuid) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

void ncs_prefs_set_favorite(NcsPrefs *p, const char *uuid, gboolean favorite) {
    if (!p || !uuid || !*uuid) {
        return;
    }
    if (!p->favorites) {
        p->favorites = g_ptr_array_new_with_free_func(g_free);
    }
    for (guint i = 0; i < p->favorites->len; i++) {
        if (strcmp(g_ptr_array_index(p->favorites, i), uuid) == 0) {
            if (!favorite) {
                g_ptr_array_remove_index(p->favorites, i);
            }
            return;
        }
    }
    if (favorite) {
        g_ptr_array_add(p->favorites, g_strdup(uuid));
    }
}

gboolean ncs_prefs_is_hidden(const NcsPrefs *p, const char *uuid) {
    if (!p || !p->hidden || !uuid || !*uuid) {
        return FALSE;
    }
    for (guint i = 0; i < p->hidden->len; i++) {
        if (strcmp(g_ptr_array_index(p->hidden, i), uuid) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

void ncs_prefs_set_hidden(NcsPrefs *p, const char *uuid, gboolean hidden) {
    if (!p || !uuid || !*uuid) {
        return;
    }
    if (!p->hidden) {
        p->hidden = g_ptr_array_new_with_free_func(g_free);
    }
    for (guint i = 0; i < p->hidden->len; i++) {
        if (strcmp(g_ptr_array_index(p->hidden, i), uuid) == 0) {
            if (!hidden) {
                g_ptr_array_remove_index(p->hidden, i);
            }
            return;
        }
    }
    if (hidden) {
        g_ptr_array_add(p->hidden, g_strdup(uuid));
    }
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
        /* Soft ceiling; runtime sash clamp is ~20em via app_sidebar_max_width(). */
        if (p->sidebar_width > 480) {
            p->sidebar_width = 480;
        }
    }
    if (json_object_has_member(obj, "right_pane_visible")) {
        p->right_pane_visible = json_object_get_boolean_member(obj, "right_pane_visible");
    }
    if (json_object_has_member(obj, "right_pane_width")) {
        p->right_pane_width = (gint)json_object_get_int_member(obj, "right_pane_width");
        /* Stale collapses from sash notify used to land near ~220; lift them. */
        if (p->right_pane_width < 280) {
            p->right_pane_width = 360;
        }
        if (p->right_pane_width > 520) {
            p->right_pane_width = 520;
        }
    }
    if (json_object_has_member(obj, "grouping")) {
        p->grouping = json_object_get_boolean_member(obj, "grouping");
    }
    if (json_object_has_member(obj, "icon_zoom")) {
        p->icon_zoom = json_object_get_double_member(obj, "icon_zoom");
        if (p->icon_zoom < 0.5) {
            p->icon_zoom = 0.5;
        }
        if (p->icon_zoom > 3.0) {
            p->icon_zoom = 3.0;
        }
    }
    if (json_object_has_member(obj, "icon_zoom_user")) {
        p->icon_zoom_user = json_object_get_boolean_member(obj, "icon_zoom_user");
    }
    if (json_object_has_member(obj, "large_icons")) {
        p->large_icons = json_object_get_boolean_member(obj, "large_icons");
    }
    if (json_object_has_member(obj, "large_icons_user")) {
        p->large_icons_user = json_object_get_boolean_member(obj, "large_icons_user");
    }
    if (json_object_has_member(obj, "window_width")) {
        p->window_width = (gint)json_object_get_int_member(obj, "window_width");
        if (p->window_width < 200) {
            p->window_width = 200;
        }
    }
    if (json_object_has_member(obj, "window_height")) {
        p->window_height = (gint)json_object_get_int_member(obj, "window_height");
        if (p->window_height < 100) {
            p->window_height = 100;
        }
    }
    if (json_object_has_member(obj, "window_width_compact")) {
        p->window_width_compact = (gint)json_object_get_int_member(obj, "window_width_compact");
    } else {
        p->window_width_compact = p->window_width > 0 ? p->window_width : 1000;
    }
    if (p->window_width_compact < 200) {
        p->window_width_compact = 200;
    }
    if (json_object_has_member(obj, "window_height_compact")) {
        p->window_height_compact = (gint)json_object_get_int_member(obj, "window_height_compact");
    } else {
        p->window_height_compact = p->window_height > 0 ? p->window_height : 700;
    }
    if (p->window_height_compact < 100) {
        p->window_height_compact = 100;
    }
    if (json_object_has_member(obj, "favorites")) {
        JsonArray *arr = json_object_get_array_member(obj, "favorites");
        if (arr) {
            if (!p->favorites) {
                p->favorites = g_ptr_array_new_with_free_func(g_free);
            } else {
                g_ptr_array_set_size(p->favorites, 0);
            }
            guint n = json_array_get_length(arr);
            for (guint i = 0; i < n; i++) {
                const char *uuid = json_array_get_string_element(arr, i);
                if (uuid && *uuid) {
                    g_ptr_array_add(p->favorites, g_strdup(uuid));
                }
            }
        }
    }
    if (json_object_has_member(obj, "hidden")) {
        JsonArray *arr = json_object_get_array_member(obj, "hidden");
        if (arr) {
            if (!p->hidden) {
                p->hidden = g_ptr_array_new_with_free_func(g_free);
            } else {
                g_ptr_array_set_size(p->hidden, 0);
            }
            guint n = json_array_get_length(arr);
            for (guint i = 0; i < n; i++) {
                const char *uuid = json_array_get_string_element(arr, i);
                if (uuid && *uuid) {
                    g_ptr_array_add(p->hidden, g_strdup(uuid));
                }
            }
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
    json_builder_add_int_value(b, p->right_pane_width > 0 ? p->right_pane_width : 360);
    json_builder_set_member_name(b, "grouping");
    json_builder_add_boolean_value(b, p->grouping);
    json_builder_set_member_name(b, "icon_zoom");
    json_builder_add_double_value(b, p->icon_zoom > 0.0 ? p->icon_zoom : 1.0);
    json_builder_set_member_name(b, "icon_zoom_user");
    json_builder_add_boolean_value(b, p->icon_zoom_user);
    json_builder_set_member_name(b, "large_icons");
    json_builder_add_boolean_value(b, p->large_icons);
    json_builder_set_member_name(b, "large_icons_user");
    json_builder_add_boolean_value(b, p->large_icons_user);
    json_builder_set_member_name(b, "window_width");
    json_builder_add_int_value(b, p->window_width > 0 ? p->window_width : 1220);
    json_builder_set_member_name(b, "window_height");
    json_builder_add_int_value(b, p->window_height > 0 ? p->window_height : 780);
    json_builder_set_member_name(b, "window_width_compact");
    json_builder_add_int_value(b, p->window_width_compact > 0 ? p->window_width_compact : 1000);
    json_builder_set_member_name(b, "window_height_compact");
    json_builder_add_int_value(b, p->window_height_compact > 0 ? p->window_height_compact : 700);
    json_builder_set_member_name(b, "favorites");
    json_builder_begin_array(b);
    if (p->favorites) {
        for (guint i = 0; i < p->favorites->len; i++) {
            json_builder_add_string_value(b, g_ptr_array_index(p->favorites, i));
        }
    }
    json_builder_end_array(b);
    json_builder_set_member_name(b, "hidden");
    json_builder_begin_array(b);
    if (p->hidden) {
        for (guint i = 0; i < p->hidden->len; i++) {
            json_builder_add_string_value(b, g_ptr_array_index(p->hidden, i));
        }
    }
    json_builder_end_array(b);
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
