/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_window.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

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

static int sidebar_max_px(GtkWidget *widget) {
    /* Cap expanded sidebar around 12em of the window font. */
    return 12 * font_em_px(widget);
}

static int main_col_min_px(GtkWidget *widget) {
    /* Icon/list view floor — ~20em so the properties sash can travel farther. */
    return 20 * font_em_px(widget);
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

void app_window_build(AppState *app) {
    GtkWidget *window = gtk_application_window_new(app->gtk_app);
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
    g_signal_connect_swapped(app->show_all_btn, "clicked", G_CALLBACK(app_window_toggle_unused), app);
    gtk_box_append(GTK_BOX(view_box), app->show_all_btn);
    update_show_all_btn(app);
    app->grouping_btn = icon_only_button("tabler:arrows-split", _("Grouping off"));
    g_signal_connect_swapped(app->grouping_btn, "clicked", G_CALLBACK(app_window_toggle_grouping), app);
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
    g_signal_connect_swapped(app->refresh_btn, "clicked", G_CALLBACK(app_window_refresh), app);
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
    gtk_widget_set_size_request(main_col, main_col_min_px(GTK_WIDGET(app->window)), -1);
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

    g_signal_connect(app->paned, "notify::position", G_CALLBACK(on_paned_position), app);
}
