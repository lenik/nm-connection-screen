/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_window.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

#include "window_geom.h"
#include "app_sidebar.h"

static GtkWidget *icon_only_button(AppState *app, const char *icon_name, const char *tooltip) {
    /* Resolve tabler:… via stock SVG; theme names still work as fallback. */
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), app_chrome_icon_size(app, 16));
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "image-missing-symbolic");
    GtkWidget *btn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(btn), img);
    gtk_widget_add_css_class(btn, "ncs-view-btn");
    gtk_widget_add_css_class(btn, "flat");
    g_object_set_data(G_OBJECT(btn), "img", img);
    g_object_set_data_full(G_OBJECT(btn), "icon-name", g_strdup(icon_name), g_free);
    if (tooltip && *tooltip) {
        gtk_widget_set_tooltip_text(btn, tooltip);
    }
    return btn;
}

static GtkWidget *toolbar_separator(void) {
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_VERTICAL);
    gtk_widget_add_css_class(sep, "ncs-tool-sep");
    gtk_widget_set_valign(sep, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(sep, 1, 18);
    return sep;
}


void app_window_toggle_fullscreen(AppState *app) {
    if (!app || !app->window) {
        return;
    }
    if (gtk_window_is_fullscreen(app->window)) {
        gtk_window_unfullscreen(app->window);
    } else {
        gtk_window_fullscreen(app->window);
    }
}

static void on_zoom_out(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_icon_zoom_step(user_data, -1);
}

static void on_zoom_reset(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_icon_zoom_step(user_data, 0);
}

static void on_zoom_in(GtkButton *btn, gpointer user_data) {
    (void)btn;
    app_icon_zoom_step(user_data, 1);
}

static void update_show_all_btn(AppState *app) {
    if (!app->show_all_btn) {
        return;
    }
    if (app->show_all_unused) {
        gtk_widget_add_css_class(app->show_all_btn, "ncs-nav-active");
        gtk_widget_set_tooltip_text(app->show_all_btn,
                                    _("Hide unused / user-hidden connections (Ctrl+U)"));
    } else {
        gtk_widget_remove_css_class(app->show_all_btn, "ncs-nav-active");
        gtk_widget_set_tooltip_text(app->show_all_btn,
                                    _("Show unused / user-hidden connections (Ctrl+U)"));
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

void app_window_refresh(AppState *app) {
    const char *visible = gtk_stack_get_visible_child_name(app->stack);
    if (visible && strcmp(visible, "scanner") == 0) {
        app_show_status(app, _("Scanning Wi-Fi..."));
        ncs_nm_backend_request_wifi_scan(app->nm);
        app_refresh_scanner(app);
    } else {
        ncs_nm_backend_request_wifi_scan(app->nm);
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

void app_window_toggle_unused(AppState *app) {
    app->show_all_unused = !app->show_all_unused;
    update_show_all_btn(app);
    ui_connections_reload(app);
}

void app_window_toggle_grouping(AppState *app) {
    app->prefs.grouping = !app->prefs.grouping;
    update_grouping_btn(app);
    app_persist_all(app);
    ui_connections_reload(app);
}

static int font_em_px(GtkWidget *widget) {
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
    return px;
}

static int main_col_min_px(GtkWidget *widget) {
    /* Icon/list view floor — ~20em so the properties sash can travel farther. */
    return 20 * font_em_px(widget);
}

static void on_paned_position(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    AppState *app = user_data;
    gint pos = gtk_paned_get_position(GTK_PANED(obj));
    gint max_w = app_sidebar_max_width(app);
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
        ncs_window_geom_on_mode_change(app, was_compact, compact);
        app_sidebar_apply_mode(app);
    } else {
        /* Stay in compact: keep rail width == sash so icons stay centered. */
        app_sidebar_sync_rail_width(app);
    }
    app_persist_all(app);
}

void app_window_build(AppState *app) {
    GtkWidget *window = gtk_application_window_new(app->gtk_app);
    app->window = GTK_WINDOW(window);
    gtk_window_set_title(app->window, _("NM Connection Screen"));
    {
        gboolean start_compact =
            app->prefs.sidebar_width > 0 && app->prefs.sidebar_width < 120;
        int dw = start_compact ? app->prefs.window_width_compact : app->prefs.window_width;
        int dh = start_compact ? app->prefs.window_height_compact : app->prefs.window_height;
        if (dw <= 0) {
            dw = start_compact ? 1000 : 1220;
        }
        if (dh <= 0) {
            dh = start_compact ? 700 : 780;
        }
        if (dw < 200) {
            dw = 200;
        }
        if (dh < 100) {
            dh = 100;
        }
        gtk_window_set_default_size(app->window, dw, dh);
        /* Soft floor — keep below content so the window can shrink with scroll. */
        gtk_widget_set_size_request(window, 200, 100);
    }
    gtk_widget_add_css_class(window, "ncs-window");
    ncs_window_geom_connect(app);
    if (app->fullscreen) {
        gtk_window_fullscreen(app->window);
    }

    app_sidebar_build(app);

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

    app->zoom_out_btn = icon_only_button(app, "tabler:zoom-out", _("Zoom out (Ctrl+-)"));
    app->zoom_reset_btn = icon_only_button(app, "tabler:zoom-reset", _("Reset zoom (Ctrl+0)"));
    app->zoom_in_btn = icon_only_button(app, "tabler:zoom-in", _("Zoom in (Ctrl++)"));
    g_signal_connect(app->zoom_out_btn, "clicked", G_CALLBACK(on_zoom_out), app);
    g_signal_connect(app->zoom_reset_btn, "clicked", G_CALLBACK(on_zoom_reset), app);
    g_signal_connect(app->zoom_in_btn, "clicked", G_CALLBACK(on_zoom_in), app);
    gtk_box_append(GTK_BOX(view_box), app->zoom_out_btn);
    gtk_box_append(GTK_BOX(view_box), app->zoom_reset_btn);
    gtk_box_append(GTK_BOX(view_box), app->zoom_in_btn);

    gtk_box_append(GTK_BOX(view_box), toolbar_separator());

    app->right_pane_btn = icon_only_button(app, "tabler:list-details", _("Properties pane (F2)"));
    g_signal_connect(app->right_pane_btn, "clicked", G_CALLBACK(on_toggle_right_pane), app);
    gtk_box_append(GTK_BOX(view_box), app->right_pane_btn);
    app->show_all_btn = icon_only_button(app, "tabler:eye", _("Show unused connections"));
    g_signal_connect_swapped(app->show_all_btn, "clicked", G_CALLBACK(app_window_toggle_unused), app);
    gtk_box_append(GTK_BOX(view_box), app->show_all_btn);
    update_show_all_btn(app);
    app->grouping_btn = icon_only_button(app, "tabler:arrows-split", _("Grouping off"));
    g_signal_connect_swapped(app->grouping_btn, "clicked", G_CALLBACK(app_window_toggle_grouping), app);
    gtk_box_append(GTK_BOX(view_box), app->grouping_btn);
    update_grouping_btn(app);

    gtk_box_append(GTK_BOX(view_box), toolbar_separator());

    app->view_icons_btn = icon_only_button(app, "tabler:layout-grid", _("Icons (Ctrl+1)"));
    app->view_list_btn = icon_only_button(app, "tabler:list", _("List (Ctrl+2)"));
    g_signal_connect(app->view_icons_btn, "clicked", G_CALLBACK(on_view_icons), app);
    g_signal_connect(app->view_list_btn, "clicked", G_CALLBACK(on_view_list), app);
    gtk_box_append(GTK_BOX(view_box), app->view_icons_btn);
    gtk_box_append(GTK_BOX(view_box), app->view_list_btn);

    gtk_box_append(GTK_BOX(view_box), toolbar_separator());

    app->refresh_btn = icon_only_button(app, "tabler:refresh", _("Refresh (F5)"));
    g_signal_connect_swapped(app->refresh_btn, "clicked", G_CALLBACK(app_window_refresh), app);
    gtk_box_append(GTK_BOX(view_box), app->refresh_btn);
    gtk_box_append(GTK_BOX(header), view_box);
    gtk_box_append(GTK_BOX(main_col), header);

    app->menu_btn = NULL;

    app->stack = GTK_STACK(gtk_stack_new());
    /* Homogeneous (GTK default) sizes to the tallest page (scanner charts),
     * which floors the window min-height even on Connections. */
    gtk_stack_set_vhomogeneous(app->stack, FALSE);
    gtk_stack_set_hhomogeneous(app->stack, FALSE);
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
    gtk_widget_set_size_request(main_col, main_col_min_px(GTK_WIDGET(app->window)), -1);
    gtk_widget_set_size_request(app->right_pane, 320, -1);
    gtk_paned_set_start_child(GTK_PANED(app->content_paned), main_col);
    gtk_paned_set_end_child(GTK_PANED(app->content_paned), app->right_pane);
    gtk_paned_set_resize_start_child(GTK_PANED(app->content_paned), TRUE);
    /* Allow both panes to shrink so window height is not floored by content mins. */
    gtk_paned_set_shrink_start_child(GTK_PANED(app->content_paned), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->content_paned), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(app->content_paned), TRUE);
    gtk_paned_set_wide_handle(GTK_PANED(app->content_paned), TRUE);
    g_signal_connect(app->content_paned, "notify::position", G_CALLBACK(on_content_paned_position),
                     app);
    g_signal_connect(app->content_paned, "map", G_CALLBACK(on_content_paned_map), app);

    app->paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_start_child(GTK_PANED(app->paned), app->sidebar);
    gtk_paned_set_end_child(GTK_PANED(app->paned), app->content_paned);
    gtk_paned_set_resize_start_child(GTK_PANED(app->paned), FALSE);
    /* Allow dragging below the sidebar's natural text width so compact mode can engage. */
    gtk_paned_set_shrink_start_child(GTK_PANED(app->paned), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->paned), TRUE);
    gtk_paned_set_shrink_end_child(GTK_PANED(app->paned), TRUE);
    gtk_paned_set_wide_handle(GTK_PANED(app->paned), TRUE);
    gint side_w = app->prefs.sidebar_width > 0 ? app->prefs.sidebar_width
                                               : app_expanded_sidebar_width(app);
    if (side_w >= 120 && side_w < app_expanded_sidebar_width(app)) {
        side_w = app_expanded_sidebar_width(app);
    }
    gtk_paned_set_position(GTK_PANED(app->paned), side_w);

    app->window_overlay = gtk_overlay_new();
    app->ctx_dismiss = NULL;
    gtk_overlay_set_child(GTK_OVERLAY(app->window_overlay), app->paned);
    gtk_window_set_child(app->window, app->window_overlay);

    /* Always start with the inspector hidden; F2 / toolbar toggles for the session. */
    app_set_right_pane_visible(app, FALSE);

    g_signal_connect(app->paned, "notify::position", G_CALLBACK(on_paned_position), app);
}
