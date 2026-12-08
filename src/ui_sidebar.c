/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_connections_private.h"
#include "app_sidebar.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

static void cancel_draft_new_group(AppState *app) {
    if (!app) {
        return;
    }
    app->draft_new_group = FALSE;
    g_clear_pointer(&app->draft_new_group_member_uuid, g_free);
}

static void commit_draft_new_group(AppState *app, const char *name) {
    if (!app || !name) {
        return;
    }
    char *trimmed = g_strdup(name);
    g_strstrip(trimmed);
    if (!*trimmed) {
        g_free(trimmed);
        return;
    }
    char *member = g_strdup(app->draft_new_group_member_uuid);
    cancel_draft_new_group(app);
    NcsGroup *g = ncs_groups_add(&app->groups, trimmed);
    g_free(trimmed);
    if (member && *member) {
        ncs_group_add_member(g, member);
    }
    g_free(member);
    app_persist_all(app);
    g_free(app->selected_group_id);
    app->selected_group_id = g_strdup(g->id);
    app->groups_nav_expanded = TRUE;
    ui_sidebar_reload(app);
    ui_connections_reload(app);
    app_show_status(app, _("Group created"));
}

void ui_sidebar_begin_group(AppState *app, const char *uuid) {
    if (!app) {
        return;
    }
    app->groups_nav_expanded = TRUE;
    app->draft_new_group = TRUE;
    g_free(app->draft_new_group_member_uuid);
    app->draft_new_group_member_uuid = (uuid && *uuid) ? g_strdup(uuid) : NULL;
    ui_sidebar_reload(app);
    GtkWidget *entry = g_object_get_data(G_OBJECT(app->sidebar_box), "draft-group-entry");
    if (entry) {
        gtk_widget_grab_focus(entry);
    }
}

static void on_draft_group_activate(GtkEntry *entry, gpointer user_data) {
    commit_draft_new_group(user_data, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static gboolean on_draft_group_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                   GdkModifierType state, gpointer user_data) {
    (void)controller;
    (void)keycode;
    (void)state;
    AppState *app = user_data;
    if (keyval == GDK_KEY_Escape) {
        cancel_draft_new_group(app);
        ui_sidebar_reload(app);
        return TRUE;
    }
    return FALSE;
}

static gboolean focus_draft_group_entry_idle(gpointer user_data) {
    GtkWidget *entry = user_data;
    if (GTK_IS_WIDGET(entry)) {
        gtk_widget_grab_focus(entry);
    }
    return G_SOURCE_REMOVE;
}

static void on_sidebar_item(GtkButton *btn, gpointer user_data) {
    AppState *app = user_data;
    const char *id = g_object_get_data(G_OBJECT(btn), "nav-id");
    const char *page = g_object_get_data(G_OBJECT(btn), "nav-page");
    if (page && strcmp(page, "scanner") == 0) {
        app_show_page(app, "scanner");
        return;
    }
    if (page && strcmp(page, "about") == 0) {
        app_show_page(app, "about");
        return;
    }
    if (id) {
        g_free(app->selected_group_id);
        app->selected_group_id = g_strdup(id);
    }
    app_show_page(app, "connections");
}

static void on_sidebar_new_group(GtkButton *btn, gpointer user_data) {
    (void)btn;
    ui_sidebar_begin_group(user_data, NULL);
}

static const char *nav_icon_for(const char *id, const char *page) {
    if (page && strcmp(page, "scanner") == 0) {
        return "network-wireless-symbolic";
    }
    if (page && strcmp(page, "about") == 0) {
        return "help-about-symbolic";
    }
    if (!id) {
        return "network-workgroup-symbolic";
    }
    if (strcmp(id, "all") == 0) {
        return "view-grid-symbolic";
    }
    if (strcmp(id, "wireless") == 0) {
        return "network-wireless-symbolic";
    }
    if (strcmp(id, "wired") == 0) {
        return "tabler:plug";
    }
    if (strcmp(id, "vpn") == 0) {
        return "network-vpn-symbolic";
    }
    if (strcmp(id, "bridge") == 0) {
        return "network-workgroup-symbolic";
    }
    if (strcmp(id, "bluetooth") == 0) {
        return "tabler:bluetooth";
    }
    if (strcmp(id, "other") == 0) {
        return "applications-system-symbolic";
    }
    if (strcmp(id, "favorites") == 0) {
        return "starred-symbolic";
    }
    if (strcmp(id, "frequent") == 0) {
        /* Ranked by reuse — distinct from Favorites' star. */
        return "view-sort-descending-symbolic";
    }
    if (strcmp(id, "history") == 0) {
        return "document-open-recent-symbolic";
    }
    if (strcmp(id, "ungrouped") == 0) {
        return "folder-symbolic";
    }
    return "folder-symbolic";
}

static int nav_icon_px(AppState *app) {
    return app_chrome_icon_size(app, app->sidebar_compact ? 26 : 18);
}

static void set_nav_image(GtkWidget *img, AppState *app, const char *icon_name,
                          const char *icon_path) {
    gtk_image_set_pixel_size(GTK_IMAGE(img), nav_icon_px(app));
    if (icon_path && *icon_path && g_file_test(icon_path, G_FILE_TEST_IS_REGULAR)) {
        ncs_stock_icon_apply(GTK_IMAGE(img), NULL, icon_path, "folder-symbolic");
        return;
    }
    if (icon_name && g_str_has_prefix(icon_name, "tabler:")) {
        ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "folder-symbolic");
        return;
    }
    gtk_image_set_from_icon_name(GTK_IMAGE(img),
                                 icon_name && *icon_name ? icon_name : "folder-symbolic");
}

static GtkWidget *make_nav_btn_ex(AppState *app, const char *id, const char *label, const char *page,
                                  gboolean active, gboolean indent, const char *icon_name,
                                  const char *icon_path, const char *color) {
    GtkWidget *btn = gtk_button_new();
    const char *iname = icon_name ? icon_name : nav_icon_for(id, page);
    GtkWidget *img;
    /* Match tmp: themed icons via from_icon_name. Tabler/file only when that item
     * explicitly has a custom icon (group picker), not for the whole sidebar. */
    if ((icon_path && *icon_path && g_file_test(icon_path, G_FILE_TEST_IS_REGULAR)) ||
        (iname && g_str_has_prefix(iname, "tabler:"))) {
        img = gtk_image_new();
        set_nav_image(img, app, iname, icon_path);
    } else {
        img = gtk_image_new_from_icon_name(iname && *iname ? iname : "folder-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(img), nav_icon_px(app));
    }
    if (!app->sidebar_compact) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_box_append(GTK_BOX(row), img);
        GtkWidget *lab = gtk_label_new(label);
        gtk_label_set_xalign(GTK_LABEL(lab), 0);
        gtk_label_set_ellipsize(GTK_LABEL(lab), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(lab, TRUE);
        gtk_box_append(GTK_BOX(row), lab);
        gtk_widget_set_halign(row, GTK_ALIGN_FILL);
        gtk_button_set_child(GTK_BUTTON(btn), row);
    } else {
        /* Icon-only: image is the button child so GTK centers it in the allocation. */
        gtk_widget_set_halign(img, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(img, GTK_ALIGN_CENTER);
        gtk_button_set_child(GTK_BUTTON(btn), img);
    }
    gtk_widget_set_tooltip_text(btn, label);
    gtk_widget_add_css_class(btn, "flat");

    gtk_widget_add_css_class(btn, "ncs-nav-item");
    if (indent && !app->sidebar_compact) {
        gtk_widget_add_css_class(btn, "ncs-nav-indent");
    }
    if (active) {
        gtk_widget_add_css_class(btn, "ncs-nav-item-active");
    }
    if (color && *color) {
        ui_apply_group_color_class(btn, color);
    }
    if (id) {
        g_object_set_data_full(G_OBJECT(btn), "nav-id", g_strdup(id), g_free);
    }
    if (page) {
        g_object_set_data_full(G_OBJECT(btn), "nav-page", g_strdup(page), g_free);
    }
    gtk_widget_set_halign(btn, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(btn, TRUE);
    g_signal_connect(btn, "clicked", G_CALLBACK(on_sidebar_item), app);
    return btn;
}

static GtkWidget *make_nav_btn(AppState *app, const char *id, const char *label, const char *page,
                               gboolean active, gboolean indent) {
    return make_nav_btn_ex(app, id, label, page, active, indent, NULL, NULL, NULL);
}

static GtkWidget *make_nav_section(AppState *app, const char *title, const char *section_id) {
    if (app->sidebar_compact) {
        /* First section sits under the (hidden) logo — skip that separator. */
        if (app->sidebar_skip_leading_sep) {
            app->sidebar_skip_leading_sep = FALSE;
            GtkWidget *empty = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
            gtk_widget_set_size_request(empty, -1, 0);
            app_sidebar_tag_fit(empty, NULL, 0, 0, "section", section_id);
            return empty;
        }
        GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
        gtk_widget_set_margin_top(sep, 6);
        gtk_widget_set_margin_bottom(sep, 6);
        app_sidebar_tag_fit(sep, NULL, 0, 0, "section", section_id);
        return sep;
    }
    GtkWidget *l = gtk_label_new(title);
    gtk_widget_add_css_class(l, "ncs-nav-section");
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    app_sidebar_tag_fit(l, NULL, 0, 0, "section", section_id);
    return l;
}

static void tag_nav_item(GtkWidget *btn, const char *key, int prio, int sub, const char *section) {
    app_sidebar_tag_fit(btn, key, prio, sub, "item", section);
}

static void on_groups_section_toggle(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    app->groups_nav_expanded = !app->groups_nav_expanded;
    ui_sidebar_reload(app);
}

static GtkWidget *make_groups_section_header(AppState *app) {
    if (app->sidebar_compact) {
        GtkWidget *btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "ncs-nav-item");
        gtk_widget_add_css_class(btn, "flat");
        GtkWidget *img = gtk_image_new_from_icon_name(
            app->groups_nav_expanded ? "pan-down-symbolic" : "pan-end-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(img), nav_icon_px(app));
        gtk_widget_set_halign(img, GTK_ALIGN_CENTER);
        gtk_widget_set_hexpand(img, TRUE);
        gtk_button_set_child(GTK_BUTTON(btn), img);
        gtk_widget_set_halign(btn, GTK_ALIGN_FILL);
        gtk_widget_set_hexpand(btn, TRUE);
        gtk_widget_set_tooltip_text(btn, _("Groups"));
        g_signal_connect(btn, "clicked", G_CALLBACK(on_groups_section_toggle), app);
        tag_nav_item(btn, "groups", NCS_FIT_GROUPS, 0, "groups");
        return btn;
    }
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "ncs-nav-section-btn");
    gtk_widget_add_css_class(btn, "flat");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *chev = gtk_label_new(app->groups_nav_expanded ? "▾" : "▸");
    gtk_widget_add_css_class(chev, "ncs-nav-section");
    GtkWidget *l = gtk_label_new(_("GROUPS"));
    gtk_widget_add_css_class(l, "ncs-nav-section");
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_hexpand(l, TRUE);
    gtk_box_append(GTK_BOX(row), chev);
    gtk_box_append(GTK_BOX(row), l);
    gtk_button_set_child(GTK_BUTTON(btn), row);
    gtk_widget_set_tooltip_text(btn, app->groups_nav_expanded ? _("Collapse groups")
                                                              : _("Expand groups"));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_groups_section_toggle), app);
    tag_nav_item(btn, "groups", NCS_FIT_GROUPS, 0, "groups");
    return btn;
}

void ui_sidebar_reload(AppState *app) {
    if (!app->sidebar_box) {
        return;
    }
    ui_clear_box_children(app->sidebar_box);
    app->sidebar_skip_leading_sep = TRUE;

    const char *page = gtk_stack_get_visible_child_name(app->stack);
    gboolean on_conn = !page || strcmp(page, "connections") == 0;
    gboolean on_scanner = page && strcmp(page, "scanner") == 0;
    gboolean on_about = page && strcmp(page, "about") == 0;
    const char *sel = app->selected_group_id ? app->selected_group_id : "wireless";

    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("CONNECTIONS"), "connections"));
    {
        GtkWidget *b;
        b = make_nav_btn(app, "all", _("All"), "connections", on_conn && strcmp(sel, "all") == 0,
                         FALSE);
        tag_nav_item(b, "all", NCS_FIT_ALL, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "wireless", _("Wireless"), "connections",
                         on_conn && strcmp(sel, "wireless") == 0, TRUE);
        tag_nav_item(b, "wireless", NCS_FIT_WIRELESS, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "wired", _("Wired"), "connections",
                         on_conn && strcmp(sel, "wired") == 0, TRUE);
        tag_nav_item(b, "wired", NCS_FIT_WIRED, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "vpn", _("VPN"), "connections", on_conn && strcmp(sel, "vpn") == 0,
                         TRUE);
        tag_nav_item(b, "vpn", NCS_FIT_VPN, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "bridge", _("Bridge"), "connections",
                         on_conn && strcmp(sel, "bridge") == 0, TRUE);
        tag_nav_item(b, "bridge", NCS_FIT_BRIDGE, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "bluetooth", _("Bluetooth"), "connections",
                         on_conn && strcmp(sel, "bluetooth") == 0, TRUE);
        tag_nav_item(b, "bluetooth", NCS_FIT_BLUETOOTH, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "other", _("System"), "connections",
                         on_conn && strcmp(sel, "other") == 0, TRUE);
        tag_nav_item(b, "other", NCS_FIT_OTHER, 0, "connections");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
    }

    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("SMART"), "smart"));
    {
        GtkWidget *b;
        b = make_nav_btn(app, "favorites", _("Favorites"), "connections",
                         on_conn && strcmp(sel, "favorites") == 0, FALSE);
        tag_nav_item(b, "favorites", NCS_FIT_FAVORITES, 0, "smart");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "frequent", _("Frequent"), "connections",
                         on_conn && strcmp(sel, "frequent") == 0, FALSE);
        tag_nav_item(b, "frequent", NCS_FIT_FREQUENT, 0, "smart");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
        b = make_nav_btn(app, "history", _("History"), "connections",
                         on_conn && strcmp(sel, "history") == 0, FALSE);
        tag_nav_item(b, "history", NCS_FIT_HISTORY, 0, "smart");
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
    }

    gtk_box_append(GTK_BOX(app->sidebar_box), make_groups_section_header(app));
    if (app->groups_nav_expanded) {
        ncs_groups_sort_by_order(&app->groups);
        for (guint i = 0; i < app->groups.groups->len; i++) {
            NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
            GtkWidget *b = make_nav_btn_ex(app, g->id, g->name, "connections",
                                          on_conn && strcmp(sel, g->id) == 0, TRUE, g->icon_name,
                                          g->icon_path, g->color);
            /* Children hide before the Groups header (same prio, higher sub). */
            tag_nav_item(b, "group-child", NCS_FIT_GROUPS, 1 + (int)i, "groups");
            gtk_box_append(GTK_BOX(app->sidebar_box), b);
        }
        {
            GtkWidget *b = make_nav_btn(app, "ungrouped", _("Ungrouped"), "connections",
                                       on_conn && strcmp(sel, "ungrouped") == 0, TRUE);
            tag_nav_item(b, "ungrouped", NCS_FIT_GROUPS, 1000, "groups");
            gtk_box_append(GTK_BOX(app->sidebar_box), b);
        }
    }

    if (app->draft_new_group) {
        GtkWidget *draft = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_widget_add_css_class(draft, "ncs-nav-item");
        gtk_widget_set_margin_start(draft, app->sidebar_compact ? 0 : 12);
        GtkWidget *gimg = gtk_image_new_from_icon_name("folder-new-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(gimg), nav_icon_px(app));
        gtk_box_append(GTK_BOX(draft), gimg);
        GtkWidget *entry = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(entry), _("Group name"));
        gtk_widget_add_css_class(entry, "ncs-draft-group-entry");
        gtk_widget_set_hexpand(entry, TRUE);
        gtk_widget_set_tooltip_text(entry, _("Enter to create · Esc to cancel"));
        g_signal_connect(entry, "activate", G_CALLBACK(on_draft_group_activate), app);
        GtkEventController *keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(on_draft_group_key), app);
        gtk_widget_add_controller(entry, keys);
        gtk_box_append(GTK_BOX(draft), entry);
        g_object_set_data(G_OBJECT(app->sidebar_box), "draft-group-entry", entry);
        tag_nav_item(draft, "group-child", NCS_FIT_GROUPS, 1001, "groups");
        gtk_box_append(GTK_BOX(app->sidebar_box), draft);
        g_idle_add(focus_draft_group_entry_idle, entry);
    } else if (app->groups_nav_expanded) {
        g_object_set_data(G_OBJECT(app->sidebar_box), "draft-group-entry", NULL);
        GtkWidget *add_group = gtk_button_new();
        GtkWidget *agrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget *gimg = gtk_image_new_from_icon_name("folder-new-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(gimg), nav_icon_px(app));
        gtk_box_append(GTK_BOX(agrow), gimg);
        if (!app->sidebar_compact) {
            GtkWidget *glab = gtk_label_new(_("New group…"));
            gtk_label_set_xalign(GTK_LABEL(glab), 0);
            gtk_box_append(GTK_BOX(agrow), glab);
        } else {
            gtk_widget_set_halign(gimg, GTK_ALIGN_CENTER);
            gtk_widget_set_hexpand(gimg, TRUE);
            gtk_widget_set_halign(agrow, GTK_ALIGN_CENTER);
        }
        gtk_button_set_child(GTK_BUTTON(add_group), agrow);
        gtk_widget_set_tooltip_text(add_group, _("New group…"));
        gtk_widget_add_css_class(add_group, "ncs-nav-item");
        if (!app->sidebar_compact) {
            gtk_widget_add_css_class(add_group, "ncs-nav-indent");
        } else {
            gtk_widget_set_halign(add_group, GTK_ALIGN_CENTER);
            gtk_widget_set_hexpand(add_group, TRUE);
        }
        g_signal_connect(add_group, "clicked", G_CALLBACK(on_sidebar_new_group), app);
        tag_nav_item(add_group, "group-child", NCS_FIT_GROUPS, 1001, "groups");
        gtk_box_append(GTK_BOX(app->sidebar_box), add_group);
    } else {
        g_object_set_data(G_OBJECT(app->sidebar_box), "draft-group-entry", NULL);
    }

    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    app_sidebar_tag_fit(sep, NULL, 0, 0, "sep", NULL);
    gtk_box_append(GTK_BOX(app->sidebar_box), sep);
    {
        GtkWidget *b = make_nav_btn(app, NULL, _("Wi-Fi Scan"), "scanner", on_scanner, FALSE);
        tag_nav_item(b, "wifiscan", NCS_FIT_WIFISCAN, 0, NULL);
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
    }

    GtkWidget *sep2 = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    app_sidebar_tag_fit(sep2, NULL, 0, 0, "sep", NULL);
    gtk_box_append(GTK_BOX(app->sidebar_box), sep2);
    {
        GtkWidget *b = make_nav_btn(app, NULL, _("About"), "about", on_about, FALSE);
        tag_nav_item(b, "about", NCS_FIT_ABOUT, 0, NULL);
        gtk_box_append(GTK_BOX(app->sidebar_box), b);
    }

    app_sidebar_queue_fit(app);
}
