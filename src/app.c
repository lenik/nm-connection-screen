/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_window.h"
#include "commons.h"
#include "config.h"
#include "ui_connections_private.h"

#include <bas/locale/i18n.h>

#include <string.h>

static void add_provider(GtkCssProvider *provider, guint priority) {
    gtk_style_context_add_provider_for_display(gdk_display_get_default(),
                                               GTK_STYLE_PROVIDER(provider), priority);
}

void app_load_css(AppState *app) {
    if (!app->base_css) {
        app->base_css = gtk_css_provider_new();
    }
    /* Prefer CSS next to the running binary / source tree so a packaged
     * /usr/share copy cannot override in-tree edits during development. */
    char *exe_css = NULL;
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe) {
        char *dir = g_path_get_dirname(exe);
        /* build/nm-connection-screen → ../data/style.css */
        exe_css = g_build_filename(dir, "..", "data", "style.css", NULL);
        g_free(dir);
        g_free(exe);
    }
    char *src_css = NULL;
    const char *srcdir = g_getenv("MESON_SOURCE_ROOT");
    if (!srcdir) {
        srcdir = g_getenv("NCS_SOURCE_ROOT");
    }
    if (srcdir) {
        src_css = g_build_filename(srcdir, "data", "style.css", NULL);
    }

    const char *candidates[] = {
        exe_css,
        src_css,
        "data/style.css",
        "../data/style.css",
        "../../data/style.css",
        PKGDATADIR "/style.css",
    };
    for (guint i = 0; i < G_N_ELEMENTS(candidates); i++) {
        if (candidates[i] && g_file_test(candidates[i], G_FILE_TEST_IS_REGULAR)) {
            gtk_css_provider_load_from_path(app->base_css, candidates[i]);
            break;
        }
    }
    add_provider(app->base_css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_free(exe_css);
    g_free(src_css);
}

void app_apply_theme(AppState *app, const char *theme_id) {
    const NcsTheme *theme = ncs_theme_find(theme_id);
    g_free(app->prefs.theme);
    app->prefs.theme = g_strdup(theme->id);

    if (!app->theme_css) {
        app->theme_css = gtk_css_provider_new();
        add_provider(app->theme_css, GTK_STYLE_PROVIDER_PRIORITY_USER);
    }
    char *css = ncs_theme_css(theme);
    gtk_css_provider_load_from_string(app->theme_css, css);
    g_free(css);
    ui_group_colors_retheme(app);
}

void app_quit(AppState *app) {
    if (app && app->gtk_app) {
        g_application_quit(G_APPLICATION(app->gtk_app));
    }
}

void app_persist_all(AppState *app) {
    GError *error = NULL;
    if (!ncs_groups_save(&app->groups, &error)) {
        g_warning("save groups: %s", error->message);
        g_clear_error(&error);
    }
    if (!ncs_history_save(&app->history, &error)) {
        g_warning("save history: %s", error->message);
        g_clear_error(&error);
    }
    if (!ncs_icons_save(&app->icons, &error)) {
        g_warning("save icons: %s", error->message);
        g_clear_error(&error);
    }
    if (!ncs_prefs_save(&app->prefs, &error)) {
        g_warning("save prefs: %s", error->message);
        g_clear_error(&error);
    }
}

void app_set_busy(AppState *app, gboolean busy) {
    if (!app || !app->status_work) {
        return;
    }
    if (busy) {
        gtk_spinner_start(GTK_SPINNER(app->status_work));
        gtk_widget_set_visible(app->status_work, TRUE);
        gtk_widget_set_tooltip_text(app->status_work, _("Working..."));
    } else {
        gtk_spinner_stop(GTK_SPINNER(app->status_work));
        gtk_widget_set_visible(app->status_work, FALSE);
        gtk_widget_set_tooltip_text(app->status_work, NULL);
    }
}

void app_show_status(AppState *app, const char *msg) {
    if (app->status_label && msg) {
        char *valid = g_utf8_make_valid(msg, -1);
        gtk_label_set_text(GTK_LABEL(app->status_label), valid);
        g_free(valid);
    }
    if (app && app->nm) {
        app_set_busy(app, ncs_nm_backend_pending_uuid(app->nm) != NULL);
    }
}

void app_refresh_connections(AppState *app) {
    ui_connections_reload(app);
}

void app_refresh_scanner(AppState *app) {
    ui_scanner_reload(app);
}

void app_set_view_mode(AppState *app, NcsViewMode mode) {
    app->view_mode = mode;
    g_free(app->prefs.view_mode);
    app->prefs.view_mode = g_strdup(mode == NCS_VIEW_LIST ? "list" : "icons");
    if (app->view_icons_btn && app->view_list_btn) {
        if (mode == NCS_VIEW_ICONS) {
            gtk_widget_add_css_class(app->view_icons_btn, "ncs-nav-active");
            gtk_widget_remove_css_class(app->view_list_btn, "ncs-nav-active");
        } else {
            gtk_widget_add_css_class(app->view_list_btn, "ncs-nav-active");
            gtk_widget_remove_css_class(app->view_icons_btn, "ncs-nav-active");
        }
    }
    app_persist_all(app);
    ui_connections_reload(app);
}

void app_show_page(AppState *app, const char *page) {
    gtk_stack_set_visible_child_name(app->stack, page);
    gboolean on_conn = strcmp(page, "connections") == 0;
    gboolean on_scanner = strcmp(page, "scanner") == 0;
    gboolean on_about = strcmp(page, "about") == 0;
    if (app->view_icons_btn) {
        gtk_widget_set_visible(app->view_icons_btn, on_conn);
        gtk_widget_set_visible(app->view_list_btn, on_conn);
    }
    if (app->show_all_btn) {
        gtk_widget_set_visible(app->show_all_btn, on_conn);
    }
    if (app->grouping_btn) {
        gtk_widget_set_visible(app->grouping_btn, on_conn);
    }
    if (on_conn) {
        ncs_nm_backend_request_wifi_scan(app->nm);
        app_refresh_connections(app);
    } else if (on_scanner) {
        app_refresh_scanner(app);
        ui_scanner_sample(app);
    } else if (on_about) {
        ui_about_reload(app);
    }
    ui_sidebar_reload(app);
}

static void on_nm_changed(NcsNmBackend *backend, gpointer user_data) {
    (void)backend;
    AppState *app = user_data;
    const char *visible = gtk_stack_get_visible_child_name(app->stack);
    if (visible && strcmp(visible, "scanner") == 0) {
        app_refresh_scanner(app);
    } else {
        app_refresh_connections(app);
    }
}

static void on_nm_activated(NcsNmBackend *backend, const char *uuid, gpointer user_data) {
    (void)backend;
    AppState *app = user_data;
    ncs_history_record(&app->history, uuid, ncs_now_unix());
    app_persist_all(app);
    app_refresh_connections(app);
    app_show_status(app, _("Connected"));
    app_log_line_for(app, uuid, _("Connected"));
}

static void on_nm_error(NcsNmBackend *backend, const char *message, gpointer user_data) {
    AppState *app = user_data;
    const char *uuid = ncs_nm_backend_pending_uuid(backend);
    app_refresh_connections(app);
    if (message && *message) {
        char *msg = g_strdup_printf(_("Connection failed: %s"), message);
        app_show_status(app, msg);
        if (uuid) {
            app_log_line_for(app, uuid, msg);
        } else {
            app_log_line(app, msg);
        }
        g_free(msg);
    } else {
        app_show_status(app, _("Connection failed"));
        if (uuid) {
            app_log_line_for(app, uuid, _("Connection failed"));
        } else {
            app_log_line(app, _("Connection failed"));
        }
    }
}

static void free_log_string(gpointer p) {
    g_string_free(p, TRUE);
}

static void ensure_conn_logs(AppState *app) {
    if (!app->conn_logs) {
        app->conn_logs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_log_string);
    }
}

static GString *conn_log_buf(AppState *app, const char *uuid) {
    if (!app || !uuid || !*uuid) {
        return NULL;
    }
    ensure_conn_logs(app);
    GString *s = g_hash_table_lookup(app->conn_logs, uuid);
    if (!s) {
        s = g_string_new(NULL);
        g_hash_table_insert(app->conn_logs, g_strdup(uuid), s);
    }
    return s;
}

void app_show_conn_log(AppState *app, const char *uuid) {
    if (!app || !app->right_log_view) {
        return;
    }
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->right_log_view));
    gtk_text_buffer_set_text(buf, "", -1);
    if (!uuid || !*uuid) {
        return;
    }
    GString *s = conn_log_buf(app, uuid);
    if (s && s->len > 0) {
        gtk_text_buffer_set_text(buf, s->str, (int)s->len);
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(buf, &end);
        GtkTextMark *mark = gtk_text_buffer_create_mark(buf, NULL, &end, FALSE);
        gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(app->right_log_view), mark);
        gtk_text_buffer_delete_mark(buf, mark);
    }
}

void app_log_line_for(AppState *app, const char *uuid, const char *msg) {
    if (!app || !msg || !uuid || !*uuid) {
        return;
    }
    GDateTime *now = g_date_time_new_now_local();
    char *ts = g_date_time_format(now, "%H:%M:%S");
    g_date_time_unref(now);
    char *valid = g_utf8_make_valid(msg, -1);
    char *line = g_strdup_printf("%s  %s\n", ts ? ts : "--:--:--", valid);
    g_free(ts);
    g_free(valid);

    GString *s = conn_log_buf(app, uuid);
    if (s) {
        g_string_append(s, line);
    }

    /* Mirror into the view only when this connection is selected. */
    if (app->right_log_view && app->selected_uuid && strcmp(app->selected_uuid, uuid) == 0) {
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->right_log_view));
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(buf, &end);
        gtk_text_buffer_insert(buf, &end, line, -1);
        gtk_text_buffer_get_end_iter(buf, &end);
        GtkTextMark *mark = gtk_text_buffer_create_mark(buf, NULL, &end, FALSE);
        gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(app->right_log_view), mark);
        gtk_text_buffer_delete_mark(buf, mark);
    }
    g_free(line);
}

void app_log_line(AppState *app, const char *msg) {
    if (!app || !msg) {
        return;
    }
    if (app->selected_uuid && *app->selected_uuid) {
        app_log_line_for(app, app->selected_uuid, msg);
    }
}

static gboolean on_sample_tick(gpointer user_data) {
    AppState *app = user_data;
    const char *visible = gtk_stack_get_visible_child_name(app->stack);
    gboolean on_scanner = visible && strcmp(visible, "scanner") == 0;
    gboolean on_conn = visible && strcmp(visible, "connections") == 0;
    if (on_scanner) {
        ui_scanner_sample(app);
    }
    /* Keep nearby Wi-Fi current on scanner and the connections list. */
    if ((on_scanner || on_conn) && app->prefs.auto_rescan) {
        static guint ticks;
        ticks++;
        if (ticks % 10 == 0) {
            ncs_nm_backend_request_wifi_scan(app->nm);
        }
    }
    return G_SOURCE_CONTINUE;
}

static void select_nav_group(AppState *app, const char *group_id) {
    g_free(app->selected_group_id);
    app->selected_group_id = g_strdup(group_id);
    app_show_page(app, "connections");
}

static void activate_selected_connection(AppState *app) {
    if (!app || !app->selected_uuid || !*app->selected_uuid) {
        return;
    }
    GPtrArray *list = ncs_nm_backend_list_connections(app->nm);
    NcsConnInfo *hit = NULL;
    for (guint i = 0; i < list->len; i++) {
        NcsConnInfo *info = g_ptr_array_index(list, i);
        if (info->uuid && strcmp(info->uuid, app->selected_uuid) == 0) {
            hit = info;
            break;
        }
    }
    if (!hit) {
        ncs_conn_info_list_free(list);
        return;
    }
    char *name = g_utf8_make_valid(hit->id ? hit->id : _("connection"), -1);
    if (hit->state == NCS_CONN_STATE_ACTIVATED || hit->state == NCS_CONN_STATE_ACTIVATING) {
        char *msg = g_strdup_printf(_("Disconnecting %s..."), name);
        app_show_status(app, msg);
        app_log_line(app, msg);
        g_free(msg);
        ncs_nm_backend_deactivate(app->nm, hit->uuid);
    } else {
        char *msg = g_strdup_printf(_("Connecting to %s..."), name);
        app_show_status(app, msg);
        app_log_line(app, msg);
        g_free(msg);
        ncs_nm_backend_activate(app->nm, hit->uuid);
    }
    g_free(name);
    ncs_conn_info_list_free(list);
}

static gboolean on_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
                               GdkModifierType state, gpointer user_data) {
    (void)controller;
    (void)keycode;
    AppState *app = user_data;
    gboolean ctrl = (state & GDK_CONTROL_MASK) != 0;
    /* Ignore Shift/Alt alone so typing in entries still works; Ctrl chords stay. */
    GdkModifierType mods = state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK);

    if (ctrl && (keyval == GDK_KEY_q || keyval == GDK_KEY_Q)) {
        app_quit(app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_r || keyval == GDK_KEY_R)) {
        app_window_refresh(app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_1)) {
        app_set_view_mode(app, NCS_VIEW_ICONS);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_2)) {
        app_set_view_mode(app, NCS_VIEW_LIST);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_comma)) {
        ui_style_settings_open(app);
        return TRUE;
    }
    if (keyval == GDK_KEY_F1) {
        app_toggle_menu_labels(app);
        return TRUE;
    }
    if (keyval == GDK_KEY_F2) {
        app_set_right_pane_visible(app, !app->prefs.right_pane_visible);
        return TRUE;
    }
    if (keyval == GDK_KEY_F3) {
        app_show_page(app, "about");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_slash || keyval == GDK_KEY_question)) {
        ui_shortcuts_open(app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_a || keyval == GDK_KEY_A)) {
        select_nav_group(app, "all");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_w || keyval == GDK_KEY_W)) {
        select_nav_group(app, "wireless");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_e || keyval == GDK_KEY_E)) {
        select_nav_group(app, "wired");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_v || keyval == GDK_KEY_V)) {
        select_nav_group(app, "vpn");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_b || keyval == GDK_KEY_B)) {
        select_nav_group(app, "bridge");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_t || keyval == GDK_KEY_T)) {
        select_nav_group(app, "bluetooth");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_o || keyval == GDK_KEY_O)) {
        select_nav_group(app, "other");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_y || keyval == GDK_KEY_Y)) {
        select_nav_group(app, "favorites");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_f || keyval == GDK_KEY_F)) {
        select_nav_group(app, "frequent");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_h || keyval == GDK_KEY_H)) {
        select_nav_group(app, "history");
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_u || keyval == GDK_KEY_U)) {
        app_window_toggle_unused(app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_g || keyval == GDK_KEY_G)) {
        app_window_toggle_grouping(app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_s || keyval == GDK_KEY_S)) {
        app_show_page(app, "scanner");
        return TRUE;
    }
    if (keyval == GDK_KEY_F5) {
        app_window_refresh(app);
        return TRUE;
    }
    if (mods == 0 && (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter ||
                      keyval == GDK_KEY_space)) {
        /* Don't steal Space/Enter from focused entries or buttons. */
        GtkWidget *focus = gtk_window_get_focus(app->window);
        if (focus && (GTK_IS_EDITABLE(focus) || GTK_IS_TEXT(focus) || GTK_IS_TEXT_VIEW(focus) ||
                      GTK_IS_ENTRY(focus))) {
            return FALSE;
        }
        activate_selected_connection(app);
        return TRUE;
    }
    if (mods == 0 && keyval == GDK_KEY_Escape) {
        if (app->selected_uuid) {
            g_clear_pointer(&app->selected_uuid, g_free);
            ui_connections_reload(app);
            ui_inspector_update(app, NULL);
            app_show_conn_log(app, NULL);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

static void app_state_clear(AppState *app) {
    if (app->sample_timer) {
        g_source_remove(app->sample_timer);
        app->sample_timer = 0;
    }
    ncs_nm_backend_free(app->nm);
    ncs_groups_clear(&app->groups);
    ncs_history_clear(&app->history);
    ncs_icons_clear(&app->icons);
    ncs_prefs_clear(&app->prefs);
    g_clear_pointer(&app->cli_group, g_free);
    g_clear_pointer(&app->selected_group_id, g_free);
    g_clear_pointer(&app->selected_uuid, g_free);
    g_clear_pointer(&app->selected_bssid, g_free);
    g_clear_pointer(&app->draft_new_group_member_uuid, g_free);
    g_clear_pointer(&app->conn_logs, g_hash_table_unref);
    g_clear_pointer(&app->signal_series, g_hash_table_unref);
    g_clear_object(&app->base_css);
    g_clear_object(&app->theme_css);
}

static void on_activate(GtkApplication *gtk_app, gpointer user_data) {
    AppState *app = user_data;
    app->gtk_app = gtk_app;

    app_load_css(app);
    app_apply_theme(app, app->prefs.theme);

    app_window_build(app);

    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_key_pressed), app);
    gtk_widget_add_controller(GTK_WIDGET(app->window), keys);

    ncs_nm_backend_set_changed_cb(app->nm, on_nm_changed, app);
    ncs_nm_backend_set_activated_cb(app->nm, on_nm_activated, app);
    ncs_nm_backend_set_error_cb(app->nm, on_nm_error, app);
    app->sample_timer = g_timeout_add_seconds(1, on_sample_tick, app);

    app_sidebar_apply_mode(app);

    NcsViewMode mode = NCS_VIEW_ICONS;
    if (app->prefs.view_mode && strcmp(app->prefs.view_mode, "list") == 0) {
        mode = NCS_VIEW_LIST;
    }
    app_set_view_mode(app, mode);

    const char *page =
        (app->prefs.default_page && strcmp(app->prefs.default_page, "scanner") == 0)
            ? "scanner"
            : "connections";
    if (app->cli_group && strcmp(app->cli_group, "all") != 0) {
        page = "connections";
    }
    app_show_page(app, page);
    gtk_window_present(app->window);
}

int app_run(int argc, char **argv, const AppRunOpts *opts) {
    AppState app = {0};
    app.fullscreen = opts && opts->fullscreen;
    app.sort_column = NCS_SORT_RECENT;
    app.sort_asc = FALSE; /* newest first */
    app.view_mode = NCS_VIEW_ICONS;

    ncs_prefs_init(&app.prefs);
    ncs_groups_init(&app.groups);
    ncs_history_init(&app.history);
    ncs_icons_init(&app.icons);

    GError *error = NULL;
    ncs_prefs_load(&app.prefs, &error);
    g_clear_error(&error);
    ncs_groups_load(&app.groups, &error);
    g_clear_error(&error);
    ncs_history_load(&app.history, &error);
    g_clear_error(&error);
    ncs_icons_load(&app.icons, &error);
    g_clear_error(&error);

    if (opts && opts->group && *opts->group) {
        app.cli_group = ncs_normalize_group_token(opts->group);
        app.selected_group_id = g_strdup(app.cli_group);
    } else {
        app.selected_group_id = g_strdup("wireless");
    }

    app.nm = ncs_nm_backend_new(&error);
    if (!app.nm) {
        g_printerr("Failed to connect to NetworkManager: %s\n",
                   error ? error->message : "unknown");
        g_clear_error(&error);
        app_state_clear(&app);
        return 1;
    }

    GtkApplication *gtk_app =
        gtk_application_new("net.bodz.nm-connection-screen", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(gtk_app, "activate", G_CALLBACK(on_activate), &app);
    int status = g_application_run(G_APPLICATION(gtk_app), argc, argv);
    g_object_unref(gtk_app);

    app_persist_all(&app);
    app_state_clear(&app);
    return status;
}
