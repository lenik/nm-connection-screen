/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_keys.h"
#include "app_window.h"
#include "paths.h"
#include "config.h"
#include "ui_connections_private.h"
#include "window_geom.h"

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
        /* Beat Adwaita :backdrop fg dimming on labels/buttons. */
        add_provider(app->theme_css, GTK_STYLE_PROVIDER_PRIORITY_USER + 50);
    }
    char *css = ncs_theme_css(theme);
    gtk_css_provider_load_from_string(app->theme_css, css);
    g_free(css);
    ui_group_colors_retheme(app);
}

void app_quit(AppState *app) {
    if (!app) {
        return;
    }
    /* Ctrl+Q skips close-request — capture size before tearing down. */
    ncs_window_geom_capture(app);
    app_persist_all(app);
    if (app->gtk_app) {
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

static void update_zoom_btn_visibility(AppState *app, gboolean on_conn) {
    gboolean show = on_conn && app->view_mode == NCS_VIEW_ICONS;
    if (app->zoom_out_btn) {
        gtk_widget_set_visible(app->zoom_out_btn, show);
    }
    if (app->zoom_reset_btn) {
        gtk_widget_set_visible(app->zoom_reset_btn, show);
    }
    if (app->zoom_in_btn) {
        gtk_widget_set_visible(app->zoom_in_btn, show);
    }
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
    const char *page = app->stack ? gtk_stack_get_visible_child_name(app->stack) : NULL;
    update_zoom_btn_visibility(app, page && strcmp(page, "connections") == 0);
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
    update_zoom_btn_visibility(app, on_conn);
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
    if (app->once) {
        app_quit(app);
    }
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
    /* Apply -l/--large chrome+font now that the window exists. */
    app_set_large_icons(app, app->prefs.large_icons, FALSE);

    app_keys_install(app);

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
    app.once = opts && opts->once;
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

    /* -l is per-run chrome sizing; do not keep a prior sticky prefs value. */
    if (opts && opts->large_icons) {
        app.prefs.large_icons = TRUE;
        app.prefs.large_icons_user = TRUE;
    } else {
        app.prefs.large_icons = FALSE;
        app.prefs.large_icons_user = FALSE;
    }
    if (opts && opts->compact) {
        app.prefs.sidebar_width = app_compact_sidebar_width(&app);
    } else if (app.prefs.sidebar_width > 0 && app.prefs.sidebar_width < 120) {
        /* Without -c/--compact, always open the full icon+label menu. */
        app.prefs.sidebar_width = app_expanded_sidebar_width(&app);
    } else if (app.prefs.sidebar_width > 0 &&
               app.prefs.sidebar_width < app_expanded_sidebar_width(&app) &&
               app.prefs.sidebar_width >= 120) {
        /* Lift stale widths capped by the old ~12em sash maximum. */
        app.prefs.sidebar_width = app_expanded_sidebar_width(&app);
    }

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

    ncs_window_geom_capture(&app);
    app_persist_all(&app);
    app_state_clear(&app);
    return status;
}
