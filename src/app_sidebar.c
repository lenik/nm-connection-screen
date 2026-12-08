/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_sidebar.h"
#include "stock_icons.h"
#include "window_geom.h"

#include <bas/locale/i18n.h>

static GtkWidget *footer_icon_button(const char *icon_name, const char *tooltip, int pixel) {
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), pixel);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "image-missing-symbolic");
    GtkWidget *btn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(btn), img);
    gtk_widget_add_css_class(btn, "ncs-footer-btn");
    gtk_widget_add_css_class(btn, "flat");
    g_object_set_data(G_OBJECT(btn), "img", img);
    g_object_set_data_full(G_OBJECT(btn), "icon-name", g_strdup(icon_name), g_free);
    if (tooltip && *tooltip) {
        gtk_widget_set_tooltip_text(btn, tooltip);
    }
    return btn;
}

/* Re-rasterize Tabler SVG at the new pixel size (set_pixel_size alone blurs). */
static void chrome_image_set_pixel(GtkWidget *img, const char *icon_name, int px) {
    if (!img) {
        return;
    }
    gtk_image_set_pixel_size(GTK_IMAGE(img), px);
    if (icon_name && *icon_name) {
        ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "image-missing-symbolic");
    }
}

static void footer_btn_set_pixel(GtkWidget *btn, int px) {
    if (!btn) {
        return;
    }
    chrome_image_set_pixel(g_object_get_data(G_OBJECT(btn), "img"),
                           g_object_get_data(G_OBJECT(btn), "icon-name"), px);
}

static void toolbar_btn_set_pixel(GtkWidget *btn, int px) {
    if (!btn) {
        return;
    }
    chrome_image_set_pixel(g_object_get_data(G_OBJECT(btn), "img"),
                           g_object_get_data(G_OBJECT(btn), "icon-name"), px);
}

static void footer_exit_apply(AppState *app, int px) {
    if (!app || !app->footer_exit_btn) {
        return;
    }
    GtkWidget *img = g_object_get_data(G_OBJECT(app->footer_exit_btn), "img");
    GtkWidget *lab = g_object_get_data(G_OBJECT(app->footer_exit_btn), "lab");
    GtkWidget *row = NULL;
    if (img) {
        GtkWidget *parent = gtk_widget_get_parent(img);
        if (parent && parent != app->footer_exit_btn) {
            row = parent;
        }
    }
    chrome_image_set_pixel(img, "tabler:logout", px);
    if (lab) {
        gtk_widget_set_visible(lab, !app->sidebar_compact);
    }
    if (img) {
        gtk_widget_set_halign(img, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(img, GTK_ALIGN_CENTER);
        gtk_widget_set_hexpand(img, TRUE);
    }
    if (row) {
        gtk_widget_set_halign(row, GTK_ALIGN_FILL);
        gtk_widget_set_hexpand(row, TRUE);
    }
    gtk_widget_set_halign(app->footer_exit_btn, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(app->footer_exit_btn, TRUE);
}

static void toolbar_chrome_apply(AppState *app) {
    int px = app_chrome_icon_size(app, 16);
    toolbar_btn_set_pixel(app->zoom_out_btn, px);
    toolbar_btn_set_pixel(app->zoom_reset_btn, px);
    toolbar_btn_set_pixel(app->zoom_in_btn, px);
    toolbar_btn_set_pixel(app->right_pane_btn, px);
    toolbar_btn_set_pixel(app->show_all_btn, px);
    toolbar_btn_set_pixel(app->grouping_btn, px);
    toolbar_btn_set_pixel(app->view_icons_btn, px);
    toolbar_btn_set_pixel(app->view_list_btn, px);
    toolbar_btn_set_pixel(app->refresh_btn, px);
}

static void sidebar_footer_apply(AppState *app) {
    if (!app->sidebar_footer) {
        return;
    }
    int tools_base = app->sidebar_compact ? 28 : 24;
    int tools_px = app_chrome_icon_size(app, tools_base);
    int exit_px = app_chrome_icon_size(app, app->sidebar_compact ? 26 : 18);
    footer_btn_set_pixel(app->footer_style_btn, tools_px);
    footer_btn_set_pixel(app->footer_keys_btn, tools_px);
    footer_exit_apply(app, exit_px);
    if (app->footer_tools) {
        if (app->sidebar_compact) {
            gtk_orientable_set_orientation(GTK_ORIENTABLE(app->footer_tools),
                                           GTK_ORIENTATION_VERTICAL);
            gtk_widget_set_halign(app->footer_tools, GTK_ALIGN_FILL);
            gtk_widget_set_hexpand(app->footer_tools, TRUE);
            if (app->footer_style_btn) {
                gtk_widget_set_halign(app->footer_style_btn, GTK_ALIGN_FILL);
                gtk_widget_set_hexpand(app->footer_style_btn, TRUE);
            }
            if (app->footer_keys_btn) {
                gtk_widget_set_halign(app->footer_keys_btn, GTK_ALIGN_FILL);
                gtk_widget_set_hexpand(app->footer_keys_btn, TRUE);
            }
        } else {
            gtk_orientable_set_orientation(GTK_ORIENTABLE(app->footer_tools),
                                           GTK_ORIENTATION_HORIZONTAL);
            gtk_widget_set_halign(app->footer_tools, GTK_ALIGN_START);
            gtk_widget_set_hexpand(app->footer_tools, TRUE);
        }
    }
    gtk_widget_set_halign(app->sidebar_footer, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(app->sidebar_footer, TRUE);
}

/* GTK paned pushes start-child left when measure-width > sash. EXTERNAL
 * scrolled host measures ≈0 min-width; keep hadj at 0 so the rail stays
 * left-aligned and the sash trims the right edge (not the icons). */
static void on_sidebar_clip_hadj(GtkAdjustment *adj, gpointer user_data) {
    (void)user_data;
    if (adj && gtk_adjustment_get_value(adj) != 0.0) {
        gtk_adjustment_set_value(adj, 0.0);
    }
}

void app_sidebar_clip_lock_hadj(AppState *app) {
    if (!app || !app->sidebar_scroll || !GTK_IS_SCROLLED_WINDOW(app->sidebar_scroll)) {
        return;
    }
    GtkAdjustment *hadj =
        gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(app->sidebar_scroll));
    if (!hadj) {
        return;
    }
    gtk_adjustment_set_value(hadj, 0.0);
    if (!g_object_get_data(G_OBJECT(hadj), "ncs-hadj-locked")) {
        g_object_set_data(G_OBJECT(hadj), "ncs-hadj-locked", GINT_TO_POINTER(1));
        g_signal_connect(hadj, "changed", G_CALLBACK(on_sidebar_clip_hadj), NULL);
        g_signal_connect(hadj, "value-changed", G_CALLBACK(on_sidebar_clip_hadj), NULL);
    }
}

void app_toggle_menu_labels(AppState *app) {
    if (!app || !app->paned) {
        return;
    }
    gboolean was_compact = app->sidebar_compact;
    gboolean want_compact = !was_compact;
    int pos = want_compact ? app_compact_sidebar_width(app) : app_expanded_sidebar_width(app);
    app->prefs.sidebar_width = pos;
    gtk_paned_set_position(GTK_PANED(app->paned), pos);
    ncs_window_geom_on_mode_change(app, was_compact, want_compact);
    app_sidebar_apply_mode(app);
    app_persist_all(app);
}

/* Compact: rail width == sash so icons center in the visible column.
 * Expanded: rail stays at label width; EXTERNAL host + hadj=0 clips on the right. */
void app_sidebar_sync_rail_width(AppState *app) {
    if (!app || !app->sidebar_rail) {
        return;
    }
    int rail_w;
    if (app->sidebar_compact) {
        rail_w = app->prefs.sidebar_width;
        if (rail_w <= 1) {
            rail_w = gtk_widget_get_width(app->sidebar);
        }
        int min_w = app_compact_sidebar_width(app);
        if (rail_w < min_w) {
            rail_w = min_w;
        }
    } else {
        rail_w = app_expanded_sidebar_width(app);
    }
    gtk_widget_set_size_request(app->sidebar_rail, rail_w, -1);
    gtk_widget_set_hexpand(app->sidebar_rail, FALSE);
    gtk_widget_set_halign(app->sidebar_rail, GTK_ALIGN_START);
    app_sidebar_clip_lock_hadj(app);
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
    app_sidebar_sync_rail_width(app);
    if (app->sidebar_brand_box) {
        gtk_widget_set_visible(app->sidebar_brand_box, !compact);
        GtkWidget *brand_icon = g_object_get_data(G_OBJECT(app->sidebar_brand_box), "brand-icon");
        if (brand_icon) {
            gtk_image_set_pixel_size(GTK_IMAGE(brand_icon), app_chrome_icon_size(app, 26));
        }
    } else if (app->sidebar_brand_label) {
        gtk_widget_set_visible(app->sidebar_brand_label, !compact);
    }
    sidebar_footer_apply(app);
    toolbar_chrome_apply(app);
    ui_sidebar_reload(app);
}


void app_sidebar_build(AppState *app) {
    /* Clip host must measure min-width ≈ 0 so GtkPaned does not left-shift it
     * when the sash is narrower than the rail. EXTERNAL + hadj locked at 0
     * keeps the left edge of the menu visible and clips on the right. Vertical
     * NEVER so height-fit (not scrolling) owns short windows. */
    GtkWidget *sidebar_clip = gtk_scrolled_window_new();
    gtk_widget_add_css_class(sidebar_clip, "ncs-sidebar");
    gtk_widget_add_css_class(sidebar_clip, "ncs-sidebar-clip");
    gtk_widget_set_vexpand(sidebar_clip, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sidebar_clip), GTK_POLICY_EXTERNAL,
                                   GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(sidebar_clip), FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(sidebar_clip), FALSE);
    app->sidebar = sidebar_clip;
    app->sidebar_scroll = sidebar_clip;

    app->sidebar_rail = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_halign(app->sidebar_rail, GTK_ALIGN_START);
    gtk_widget_set_valign(app->sidebar_rail, GTK_ALIGN_FILL);
    gtk_widget_set_vexpand(app->sidebar_rail, TRUE);
    gtk_widget_set_hexpand(app->sidebar_rail, FALSE);
    {
        int rail_w = (app->prefs.sidebar_width > 0 && app->prefs.sidebar_width < 120)
                         ? app_compact_sidebar_width(app)
                         : app_expanded_sidebar_width(app);
        gtk_widget_set_size_request(app->sidebar_rail, rail_w, -1);
    }

    app->sidebar_brand_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(app->sidebar_brand_box, "ncs-brand-box");
    gtk_widget_set_margin_start(app->sidebar_brand_box, 14);
    gtk_widget_set_margin_end(app->sidebar_brand_box, 14);
    gtk_widget_set_margin_top(app->sidebar_brand_box, 18);
    gtk_widget_set_margin_bottom(app->sidebar_brand_box, 8);
    GtkWidget *brand_icon = gtk_image_new_from_icon_name("network-workgroup-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(brand_icon), app_chrome_icon_size(app, 26));
    g_object_set_data(G_OBJECT(app->sidebar_brand_box), "brand-icon", brand_icon);
    gtk_box_append(GTK_BOX(app->sidebar_brand_box), brand_icon);
    app->sidebar_brand_label = gtk_label_new(_("NM Connection"));
    gtk_widget_add_css_class(app->sidebar_brand_label, "ncs-brand");
    gtk_label_set_xalign(GTK_LABEL(app->sidebar_brand_label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(app->sidebar_brand_label), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(app->sidebar_brand_box), app->sidebar_brand_label);
    gtk_box_append(GTK_BOX(app->sidebar_rail), app->sidebar_brand_box);

    app->sidebar_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(app->sidebar_box, "ncs-sidebar-inner");
    gtk_widget_set_halign(app->sidebar_box, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(app->sidebar_box, TRUE);
    gtk_widget_set_vexpand(app->sidebar_box, TRUE);
    gtk_widget_set_valign(app->sidebar_box, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(app->sidebar_rail), app->sidebar_box);

    /* Footer: Style+Shortcuts icon row, then Exit as its own menu entry. */
    app->sidebar_footer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(app->sidebar_footer, "ncs-sidebar-footer");
    gtk_widget_set_halign(app->sidebar_footer, GTK_ALIGN_FILL);
    gtk_widget_set_valign(app->sidebar_footer, GTK_ALIGN_END);
    gtk_widget_set_vexpand(app->sidebar_footer, FALSE);
    gtk_widget_set_margin_start(app->sidebar_footer, 10);
    gtk_widget_set_margin_end(app->sidebar_footer, 10);
    gtk_widget_set_margin_top(app->sidebar_footer, 4);
    gtk_widget_set_margin_bottom(app->sidebar_footer, 12);

    app->footer_tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_halign(app->footer_tools, GTK_ALIGN_START);
    app->footer_style_btn =
        footer_icon_button("tabler:palette", _("Style (Ctrl+,)"), app_chrome_icon_size(app, 24));
    app_sidebar_tag_fit(app->footer_style_btn, "theme", NCS_FIT_THEME, 0, "item", NULL);
    g_signal_connect_swapped(app->footer_style_btn, "clicked", G_CALLBACK(ui_style_settings_open),
                             app);
    app->footer_keys_btn =
        footer_icon_button("tabler:keyboard", _("Shortcuts (Ctrl+/)"), app_chrome_icon_size(app, 24));
    app_sidebar_tag_fit(app->footer_keys_btn, "locale", NCS_FIT_LOCALE, 0, "item", NULL);
    g_signal_connect_swapped(app->footer_keys_btn, "clicked", G_CALLBACK(ui_shortcuts_open), app);
    gtk_box_append(GTK_BOX(app->footer_tools), app->footer_style_btn);
    gtk_box_append(GTK_BOX(app->footer_tools), app->footer_keys_btn);
    gtk_box_append(GTK_BOX(app->sidebar_footer), app->footer_tools);

    {
        int exit_px = app_chrome_icon_size(app, 18);
        GtkWidget *exit_img = gtk_image_new();
        gtk_image_set_pixel_size(GTK_IMAGE(exit_img), exit_px);
        ncs_stock_icon_apply(GTK_IMAGE(exit_img), "tabler:logout", NULL, "application-exit-symbolic");
        GtkWidget *exit_lab = gtk_label_new(_("Exit"));
        gtk_label_set_xalign(GTK_LABEL(exit_lab), 0);
        gtk_widget_set_hexpand(exit_lab, TRUE);
        GtkWidget *exit_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_box_append(GTK_BOX(exit_row), exit_img);
        gtk_box_append(GTK_BOX(exit_row), exit_lab);
        app->footer_exit_btn = gtk_button_new();
        gtk_button_set_child(GTK_BUTTON(app->footer_exit_btn), exit_row);
        gtk_widget_add_css_class(app->footer_exit_btn, "ncs-nav-item");
        gtk_widget_add_css_class(app->footer_exit_btn, "ncs-exit-btn");
        gtk_widget_add_css_class(app->footer_exit_btn, "flat");
        gtk_widget_set_tooltip_text(app->footer_exit_btn, _("Exit (Ctrl+Q)"));
        gtk_widget_set_halign(app->footer_exit_btn, GTK_ALIGN_FILL);
        g_object_set_data(G_OBJECT(app->footer_exit_btn), "img", exit_img);
        g_object_set_data(G_OBJECT(app->footer_exit_btn), "lab", exit_lab);
        g_object_set_data_full(G_OBJECT(app->footer_exit_btn), "icon-name", g_strdup("tabler:logout"),
                               g_free);
        app_sidebar_tag_fit(app->footer_exit_btn, "exit", NCS_FIT_EXIT, 0, "item", NULL);
        g_signal_connect_swapped(app->footer_exit_btn, "clicked", G_CALLBACK(app_quit), app);
        gtk_box_append(GTK_BOX(app->sidebar_footer), app->footer_exit_btn);
    }
    gtk_box_append(GTK_BOX(app->sidebar_rail), app->sidebar_footer);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sidebar_clip), app->sidebar_rail);
    app_sidebar_clip_lock_hadj(app);
    app_sidebar_install_fit_watch(app);
}
