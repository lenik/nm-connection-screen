/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "commons.h"
#include "config.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

static void add_provider(GtkCssProvider *provider, guint priority) {
    gtk_style_context_add_provider_for_display(gdk_display_get_default(),
                                               GTK_STYLE_PROVIDER(provider), priority);
}

static GtkWidget *icon_only_button(const char *icon_name, const char *tooltip) {
    /* Resolve tabler:… via stock SVG; theme names still work as fallback. */
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), 16);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "image-missing-symbolic");
    GtkWidget *btn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(btn), img);
    gtk_widget_add_css_class(btn, "ncs-view-btn");
    gtk_widget_add_css_class(btn, "flat");
    if (tooltip && *tooltip) {
        gtk_widget_set_tooltip_text(btn, tooltip);
    }
    return btn;
}

static GtkWidget *footer_icon_button(const char *icon_name, const char *tooltip, int pixel) {
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), pixel);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "image-missing-symbolic");
    GtkWidget *btn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(btn), img);
    gtk_widget_add_css_class(btn, "ncs-footer-btn");
    gtk_widget_add_css_class(btn, "flat");
    g_object_set_data(G_OBJECT(btn), "img", img);
    if (tooltip && *tooltip) {
        gtk_widget_set_tooltip_text(btn, tooltip);
    }
    return btn;
}

static void footer_btn_set_pixel(GtkWidget *btn, int px) {
    if (!btn) {
        return;
    }
    GtkWidget *img = g_object_get_data(G_OBJECT(btn), "img");
    if (!img) {
        return;
    }
    gtk_image_set_pixel_size(GTK_IMAGE(img), px);
}

static void sidebar_footer_apply(AppState *app) {
    if (!app->sidebar_footer) {
        return;
    }
    int px = app->sidebar_compact ? 28 : 24;
    footer_btn_set_pixel(app->footer_style_btn, px);
    footer_btn_set_pixel(app->footer_keys_btn, px);
    if (app->sidebar_compact) {
        gtk_orientable_set_orientation(GTK_ORIENTABLE(app->sidebar_footer),
                                       GTK_ORIENTATION_VERTICAL);
        gtk_widget_set_halign(app->sidebar_footer, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(app->sidebar_footer, GTK_ALIGN_END);
    } else {
        gtk_orientable_set_orientation(GTK_ORIENTABLE(app->sidebar_footer),
                                       GTK_ORIENTATION_HORIZONTAL);
        gtk_widget_set_halign(app->sidebar_footer, GTK_ALIGN_START);
        gtk_widget_set_valign(app->sidebar_footer, GTK_ALIGN_CENTER);
    }
}

void app_toggle_menu_labels(AppState *app) {
    if (!app || !app->paned) {
        return;
    }
    gboolean want_compact = !app->sidebar_compact;
    int pos = want_compact ? 72 : 220;
    app->prefs.sidebar_width = pos;
    gtk_paned_set_position(GTK_PANED(app->paned), pos);
    app_sidebar_apply_mode(app);
    app_persist_all(app);
}

void app_sidebar_apply_mode(AppState *app) {
    if (!app || !app->sidebar) {
        return;
    }
    /* Compact when sash is narrow enough; enable shrink so this is reachable. */
    gboolean compact = app->prefs.sidebar_width > 0 && app->prefs.sidebar_width < 120;
    app->sidebar_compact = compact;
    if (compact) {
        gtk_widget_add_css_class(app->sidebar, "ncs-sidebar-compact");
        gtk_widget_remove_css_class(app->sidebar, "ncs-sidebar-expanded");
    } else {
        gtk_widget_add_css_class(app->sidebar, "ncs-sidebar-expanded");
        gtk_widget_remove_css_class(app->sidebar, "ncs-sidebar-compact");
    }
    if (app->sidebar_brand_label) {
        gtk_widget_set_visible(app->sidebar_brand_label, !compact);
    }
    sidebar_footer_apply(app);
    ui_sidebar_reload(app);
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
        NULL,
    };
    for (int i = 0; candidates[i]; i++) {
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

static void update_show_all_btn(AppState *app) {
    if (!app->show_all_btn) {
        return;
    }
    if (app->show_all_unused) {
        gtk_widget_add_css_class(app->show_all_btn, "ncs-nav-active");
        gtk_widget_set_tooltip_text(app->show_all_btn, _("Hide unused connections (Ctrl+U)"));
    } else {
        gtk_widget_remove_css_class(app->show_all_btn, "ncs-nav-active");
        gtk_widget_set_tooltip_text(app->show_all_btn, _("Show unused connections (Ctrl+U)"));
    }
}

static void update_grouping_btn(AppState *app) {
    if (!app->grouping_btn) {
        return;
    }
    if (app->prefs.grouping) {
        gtk_widget_add_css_class(app->grouping_btn, "ncs-nav-active");
        gtk_widget_set_tooltip_text(app->grouping_btn,
                                    _("Grouping on — hide grouped from types (Ctrl+G)"));
    } else {
        gtk_widget_remove_css_class(app->grouping_btn, "ncs-nav-active");
        gtk_widget_set_tooltip_text(app->grouping_btn, _("Grouping off (Ctrl+G)"));
    }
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
    app_log_line(app, _("Connected"));
}

static void on_nm_error(NcsNmBackend *backend, const char *message, gpointer user_data) {
    (void)backend;
    AppState *app = user_data;
    app_refresh_connections(app);
    if (message && *message) {
        char *msg = g_strdup_printf(_("Connection failed: %s"), message);
        app_show_status(app, msg);
        app_log_line(app, msg);
        g_free(msg);
    } else {
        app_show_status(app, _("Connection failed"));
        app_log_line(app, _("Connection failed"));
    }
}

void app_log_line(AppState *app, const char *msg) {
    if (!app || !app->right_log_view || !msg) {
        return;
    }
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->right_log_view));
    GDateTime *now = g_date_time_new_now_local();
    char *ts = g_date_time_format(now, "%H:%M:%S");
    g_date_time_unref(now);
    char *valid = g_utf8_make_valid(msg, -1);
    char *line = g_strdup_printf("%s  %s\n", ts ? ts : "--:--:--", valid);
    g_free(ts);
    g_free(valid);

    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_insert(buf, &end, line, -1);
    g_free(line);

    /* Keep view scrolled to the newest line. */
    gtk_text_buffer_get_end_iter(buf, &end);
    GtkTextMark *mark = gtk_text_buffer_create_mark(buf, NULL, &end, FALSE);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(app->right_log_view), mark);
    gtk_text_buffer_delete_mark(buf, mark);
}

static int right_pane_want_width(AppState *app) {
    int want = app && app->prefs.right_pane_width > 0 ? app->prefs.right_pane_width : 360;
    if (want < 280) {
        want = 360;
    }
    return want;
}

static void apply_right_pane_sash(AppState *app) {
    if (!app || !app->content_paned || !app->right_pane) {
        return;
    }
    if (!app->prefs.right_pane_visible || !gtk_widget_get_visible(app->right_pane)) {
        return;
    }
    int total = gtk_widget_get_width(app->content_paned);
    int want = right_pane_want_width(app);
    if (total > want + 120) {
        gtk_paned_set_position(GTK_PANED(app->content_paned), total - want);
    }
}

static gboolean apply_right_pane_sash_idle(gpointer user_data) {
    apply_right_pane_sash(user_data);
    return G_SOURCE_REMOVE;
}

static void on_content_paned_map(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    g_idle_add(apply_right_pane_sash_idle, user_data);
}

void app_set_right_pane_visible(AppState *app, gboolean visible) {
    if (!app || !app->right_pane) {
        return;
    }
    app->prefs.right_pane_visible = visible;
    gtk_widget_set_visible(app->right_pane, visible);
    if (app->right_pane_btn) {
        if (visible) {
            gtk_widget_add_css_class(app->right_pane_btn, "ncs-nav-active");
        } else {
            gtk_widget_remove_css_class(app->right_pane_btn, "ncs-nav-active");
        }
    }
    if (visible) {
        apply_right_pane_sash(app);
        /* Width is often still 0 before first allocate. */
        g_idle_add(apply_right_pane_sash_idle, app);
    }
    app_persist_all(app);
}

static void on_toggle_right_pane(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    app_set_right_pane_visible(app, !app->prefs.right_pane_visible);
}

static void on_content_paned_position(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    AppState *app = user_data;
    if (!app->prefs.right_pane_visible || !app->right_pane || !gtk_widget_get_visible(app->right_pane)) {
        return;
    }
    int total = gtk_widget_get_width(GTK_WIDGET(obj));
    int pos = gtk_paned_get_position(GTK_PANED(obj));
    if (total > pos) {
        int width = total - pos;
        /* Ignore transient tiny sash values so prefs cannot collapse to ~220. */
        if (width < 280) {
            return;
        }
        app->prefs.right_pane_width = width;
        app_persist_all(app);
    }
}

static gboolean on_sample_tick(gpointer user_data) {
    AppState *app = user_data;
    const char *visible = gtk_stack_get_visible_child_name(app->stack);
    if (visible && strcmp(visible, "scanner") == 0) {
        ui_scanner_sample(app);
        if (app->prefs.auto_rescan) {
            static guint ticks;
            ticks++;
            if (ticks % 10 == 0) {
                ncs_nm_backend_request_wifi_scan(app->nm);
            }
        }
    }
    return G_SOURCE_CONTINUE;
}

static void on_refresh(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    const char *visible = gtk_stack_get_visible_child_name(app->stack);
    if (visible && strcmp(visible, "scanner") == 0) {
        app_show_status(app, _("Scanning Wi-Fi..."));
        ncs_nm_backend_request_wifi_scan(app->nm);
        app_refresh_scanner(app);
    } else {
        app_refresh_connections(app);
        app_show_status(app, _("Connections refreshed"));
    }
}

static void on_view_icons(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_set_view_mode(user_data, NCS_VIEW_ICONS);
}

static void on_view_list(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_set_view_mode(user_data, NCS_VIEW_LIST);
}

static void on_toggle_show_all(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    app->show_all_unused = !app->show_all_unused;
    update_show_all_btn(app);
    ui_connections_reload(app);
}

static void on_toggle_grouping(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    app->prefs.grouping = !app->prefs.grouping;
    update_grouping_btn(app);
    app_persist_all(app);
    ui_connections_reload(app);
}

static int sidebar_max_px(GtkWidget *widget) {
    /* Cap expanded sidebar around 12em of the window font. */
    int px = 16;
    PangoContext *pc = gtk_widget_get_pango_context(widget);
    if (pc) {
        const PangoFontDescription *fd = pango_context_get_font_description(pc);
        if (fd) {
            int size = pango_font_description_get_size(fd);
            if (size > 0) {
                double pts = (double)size / PANGO_SCALE;
                if (!pango_font_description_get_size_is_absolute(fd)) {
                    px = (int)(pts * 96.0 / 72.0 + 0.5);
                } else {
                    px = (int)(pts + 0.5);
                }
            }
        }
    }
    if (px < 12) {
        px = 12;
    }
    return 12 * px;
}

static void on_paned_position(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    AppState *app = user_data;
    gint pos = gtk_paned_get_position(GTK_PANED(obj));
    gint max_w = sidebar_max_px(app->window ? GTK_WIDGET(app->window) : GTK_WIDGET(obj));
    gboolean clamped = FALSE;
    if (pos < 56) {
        pos = 56;
        clamped = TRUE;
    }
    if (pos > max_w) {
        pos = max_w;
        clamped = TRUE;
    }
    if (clamped) {
        gtk_paned_set_position(GTK_PANED(obj), pos);
    }
    gboolean was_compact = app->sidebar_compact;
    app->prefs.sidebar_width = pos;
    /* Compact (icon-only) follows sash position only — not window width. */
    gboolean compact = pos < 120;
    if (compact != was_compact) {
        app_sidebar_apply_mode(app);
    }
    app_persist_all(app);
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
        on_refresh(NULL, app);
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
        on_toggle_show_all(NULL, app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_g || keyval == GDK_KEY_G)) {
        on_toggle_grouping(NULL, app);
        return TRUE;
    }
    if (ctrl && (keyval == GDK_KEY_s || keyval == GDK_KEY_S)) {
        app_show_page(app, "scanner");
        return TRUE;
    }
    if (keyval == GDK_KEY_F5) {
        on_refresh(NULL, app);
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
    g_clear_pointer(&app->signal_series, g_hash_table_unref);
    g_clear_object(&app->base_css);
    g_clear_object(&app->theme_css);
}

static void on_activate(GtkApplication *gtk_app, gpointer user_data) {
    AppState *app = user_data;
    app->gtk_app = gtk_app;

    app_load_css(app);
    app_apply_theme(app, app->prefs.theme);

    GtkWidget *window = gtk_application_window_new(gtk_app);
    app->window = GTK_WINDOW(window);
    gtk_window_set_title(app->window, _("NM Connection Screen"));
    gtk_window_set_default_size(app->window, 1220, 780);
    gtk_widget_add_css_class(window, "ncs-window");
    if (app->fullscreen) {
        gtk_window_fullscreen(app->window);
    }

    /* Left hierarchical menu */
    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(sidebar, "ncs-sidebar");
    GtkWidget *side_brand_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_margin_start(side_brand_box, 14);
    gtk_widget_set_margin_end(side_brand_box, 14);
    gtk_widget_set_margin_top(side_brand_box, 18);
    gtk_widget_set_margin_bottom(side_brand_box, 8);
    GtkWidget *brand_icon = gtk_image_new_from_icon_name("network-workgroup-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(brand_icon), 26);
    gtk_box_append(GTK_BOX(side_brand_box), brand_icon);
    app->sidebar_brand_label = gtk_label_new(_("NM Connection"));
    gtk_widget_add_css_class(app->sidebar_brand_label, "ncs-brand");
    gtk_label_set_xalign(GTK_LABEL(app->sidebar_brand_label), 0);
    gtk_box_append(GTK_BOX(side_brand_box), app->sidebar_brand_label);
    gtk_box_append(GTK_BOX(sidebar), side_brand_box);

    GtkWidget *side_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(side_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(side_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    app->sidebar_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(app->sidebar_box, "ncs-sidebar-inner");
    gtk_widget_set_margin_start(app->sidebar_box, 10);
    gtk_widget_set_margin_end(app->sidebar_box, 10);
    gtk_widget_set_margin_bottom(app->sidebar_box, 8);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(side_scroll), app->sidebar_box);
    gtk_box_append(GTK_BOX(sidebar), side_scroll);

    app->sidebar_footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(app->sidebar_footer, "ncs-sidebar-footer");
    gtk_widget_set_halign(app->sidebar_footer, GTK_ALIGN_START);
    gtk_widget_set_margin_start(app->sidebar_footer, 10);
    gtk_widget_set_margin_end(app->sidebar_footer, 10);
    gtk_widget_set_margin_top(app->sidebar_footer, 4);
    gtk_widget_set_margin_bottom(app->sidebar_footer, 12);
    /* Adwaita has preferences-desktop-appearance; preferences-color is often missing. */
    /* Breeze/MATE: applications-graphics is widely available; Adwaita "appearance" often missing. */
    app->footer_style_btn = footer_icon_button("tabler:palette", _("Style (Ctrl+,)"), 24);
    g_signal_connect_swapped(app->footer_style_btn, "clicked", G_CALLBACK(ui_style_settings_open),
                             app);
    app->footer_keys_btn = footer_icon_button("tabler:keyboard", _("Shortcuts (Ctrl+/)"), 24);
    g_signal_connect_swapped(app->footer_keys_btn, "clicked", G_CALLBACK(ui_shortcuts_open), app);
    gtk_box_append(GTK_BOX(app->sidebar_footer), app->footer_style_btn);
    gtk_box_append(GTK_BOX(app->sidebar_footer), app->footer_keys_btn);
    gtk_box_append(GTK_BOX(sidebar), app->sidebar_footer);
    app->sidebar = sidebar;

    /* Main column */
    GtkWidget *main_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(main_col, "ncs-main");
    gtk_widget_set_hexpand(main_col, TRUE);

    /* Top-right: view mode | refresh only — no bar background. */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(header, "ncs-header");
    gtk_widget_set_margin_top(header, 12);
    gtk_widget_set_margin_bottom(header, 4);
    gtk_widget_set_margin_start(header, 12);
    gtk_widget_set_margin_end(header, 8);

    GtkWidget *spacer = gtk_label_new("");
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(header), spacer);

    GtkWidget *view_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(view_box, "ncs-nav");
    app->right_pane_btn = icon_only_button("tabler:list-details", _("Properties pane (F2)"));
    g_signal_connect(app->right_pane_btn, "clicked", G_CALLBACK(on_toggle_right_pane), app);
    gtk_box_append(GTK_BOX(view_box), app->right_pane_btn);
    app->show_all_btn = icon_only_button("tabler:eye", _("Show unused connections"));
    g_signal_connect(app->show_all_btn, "clicked", G_CALLBACK(on_toggle_show_all), app);
    gtk_box_append(GTK_BOX(view_box), app->show_all_btn);
    update_show_all_btn(app);
    app->grouping_btn = icon_only_button("tabler:arrows-split", _("Grouping off"));
    g_signal_connect(app->grouping_btn, "clicked", G_CALLBACK(on_toggle_grouping), app);
    gtk_box_append(GTK_BOX(view_box), app->grouping_btn);
    update_grouping_btn(app);
    app->view_icons_btn = icon_only_button("tabler:layout-grid", _("Icons (Ctrl+1)"));
    app->view_list_btn = icon_only_button("tabler:list", _("List (Ctrl+2)"));
    g_signal_connect(app->view_icons_btn, "clicked", G_CALLBACK(on_view_icons), app);
    g_signal_connect(app->view_list_btn, "clicked", G_CALLBACK(on_view_list), app);
    gtk_box_append(GTK_BOX(view_box), app->view_icons_btn);
    gtk_box_append(GTK_BOX(view_box), app->view_list_btn);
    gtk_box_append(GTK_BOX(header), view_box);

    app->refresh_btn = icon_only_button("tabler:refresh", _("Refresh (F5)"));
    g_signal_connect(app->refresh_btn, "clicked", G_CALLBACK(on_refresh), app);
    gtk_box_append(GTK_BOX(header), app->refresh_btn);
    gtk_box_append(GTK_BOX(main_col), header);

    app->menu_btn = NULL;

    app->stack = GTK_STACK(gtk_stack_new());
    gtk_stack_set_transition_type(app->stack, GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_vexpand(GTK_WIDGET(app->stack), TRUE);
    gtk_widget_add_css_class(GTK_WIDGET(app->stack), "ncs-content");
    /* No end margin — vertical scrollbar sits on the window edge. */
    gtk_stack_add_named(app->stack, ui_connections_build(app), "connections");
    gtk_stack_add_named(app->stack, ui_scanner_build(app), "scanner");
    gtk_stack_add_named(app->stack, ui_about_build(app), "about");
    gtk_box_append(GTK_BOX(main_col), GTK_WIDGET(app->stack));

    app->status_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(app->status_bar, "ncs-status-bar");
    gtk_widget_set_margin_start(app->status_bar, 12);
    gtk_widget_set_margin_end(app->status_bar, 8);
    gtk_widget_set_margin_top(app->status_bar, 4);
    gtk_widget_set_margin_bottom(app->status_bar, 8);

    app->status_label = gtk_label_new("");
    gtk_widget_add_css_class(app->status_label, "ncs-status");
    gtk_label_set_xalign(GTK_LABEL(app->status_label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(app->status_label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(app->status_label, TRUE);
    gtk_box_append(GTK_BOX(app->status_bar), app->status_label);

    app->status_work = gtk_spinner_new();
    gtk_widget_add_css_class(app->status_work, "ncs-status-work");
    gtk_widget_set_halign(app->status_work, GTK_ALIGN_END);
    gtk_widget_set_valign(app->status_work, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(app->status_work, FALSE);
    gtk_box_append(GTK_BOX(app->status_bar), app->status_work);

    gtk_box_append(GTK_BOX(main_col), app->status_bar);

    app->right_pane = ui_inspector_build(app);
    app->content_paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_size_request(main_col, 280, -1);
    gtk_widget_set_size_request(app->right_pane, 320, -1);
    gtk_paned_set_start_child(GTK_PANED(app->content_paned), main_col);
    gtk_paned_set_end_child(GTK_PANED(app->content_paned), app->right_pane);
    gtk_paned_set_resize_start_child(GTK_PANED(app->content_paned), TRUE);
    gtk_paned_set_shrink_start_child(GTK_PANED(app->content_paned), FALSE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->content_paned), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(app->content_paned), FALSE);
    gtk_paned_set_wide_handle(GTK_PANED(app->content_paned), TRUE);
    g_signal_connect(app->content_paned, "notify::position", G_CALLBACK(on_content_paned_position),
                     app);
    g_signal_connect(app->content_paned, "map", G_CALLBACK(on_content_paned_map), app);

    app->paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_start_child(GTK_PANED(app->paned), sidebar);
    gtk_paned_set_end_child(GTK_PANED(app->paned), app->content_paned);
    gtk_paned_set_resize_start_child(GTK_PANED(app->paned), FALSE);
    /* Allow dragging below the sidebar's natural text width so compact mode can engage. */
    gtk_paned_set_shrink_start_child(GTK_PANED(app->paned), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->paned), TRUE);
    gtk_paned_set_shrink_end_child(GTK_PANED(app->paned), TRUE);
    gtk_paned_set_wide_handle(GTK_PANED(app->paned), TRUE);
    gint side_w = app->prefs.sidebar_width > 0 ? app->prefs.sidebar_width : 220;
    gtk_paned_set_position(GTK_PANED(app->paned), side_w);
    gtk_window_set_child(app->window, app->paned);

    app_set_right_pane_visible(app, app->prefs.right_pane_visible);

    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_key_pressed), app);
    gtk_widget_add_controller(GTK_WIDGET(app->window), keys);

    g_signal_connect(app->paned, "notify::position", G_CALLBACK(on_paned_position), app);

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
