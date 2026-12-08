/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_keys.h"
#include "app_window.h"
#include "theme.h"
#include "ui_connections_private.h"

#include <bas/locale/i18n.h>

#include <string.h>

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

static void app_cycle_theme(AppState *app, int dir) {
    if (!app) {
        return;
    }
    guint n = 0;
    const NcsTheme *all = ncs_themes(&n);
    if (!all || n == 0) {
        return;
    }
    const NcsTheme *cur = ncs_theme_find(app->prefs.theme);
    guint idx = 0;
    for (guint i = 0; i < n; i++) {
        if (cur && strcmp(all[i].id, cur->id) == 0) {
            idx = i;
            break;
        }
    }
    int next = (int)idx + dir;
    while (next < 0) {
        next += (int)n;
    }
    next %= (int)n;
    app_apply_theme(app, all[next].id);
    app_persist_all(app);
    if (all[next].label && *all[next].label) {
        char *msg = g_strdup_printf(_("Theme: %s"), all[next].label);
        app_show_status(app, msg);
        g_free(msg);
    }
}

static gboolean on_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
                               GdkModifierType state, gpointer user_data) {
    (void)controller;
    (void)keycode;
    AppState *app = user_data;
    GdkModifierType mask = gtk_accelerator_get_default_mod_mask();
    GdkModifierType mods = state & mask;
    gboolean ctrl = (mods & GDK_CONTROL_MASK) != 0;
    gboolean shift = (mods & GDK_SHIFT_MASK) != 0;
    guint key = gdk_keyval_to_lower(keyval);

    if (ctrl && (key == GDK_KEY_q)) {
        app_quit(app);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_r)) {
        app_window_refresh(app);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_1)) {
        app_set_view_mode(app, NCS_VIEW_ICONS);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_2)) {
        app_set_view_mode(app, NCS_VIEW_LIST);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_comma)) {
        ui_style_settings_open(app);
        return TRUE;
    }
    if (key == GDK_KEY_F1) {
        app_toggle_menu_labels(app);
        return TRUE;
    }
    if (key == GDK_KEY_F2) {
        app_set_right_pane_visible(app, !app->prefs.right_pane_visible);
        return TRUE;
    }
    if (key == GDK_KEY_F3) {
        app_show_page(app, "about");
        return TRUE;
    }
    if (key == GDK_KEY_F4) {
        app_set_large_icons(app, !app->prefs.large_icons, TRUE);
        return TRUE;
    }
    /* CAPTURE + full mod mask: scrolled panes / focus otherwise eat PageUp/Dn. */
    if (ctrl && shift &&
        (key == GDK_KEY_Page_Up || key == GDK_KEY_KP_Page_Up || key == GDK_KEY_Prior)) {
        app_cycle_theme(app, -1);
        return TRUE;
    }
    if (ctrl && shift &&
        (key == GDK_KEY_Page_Down || key == GDK_KEY_KP_Page_Down || key == GDK_KEY_Next)) {
        app_cycle_theme(app, 1);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_slash || key == GDK_KEY_question)) {
        ui_shortcuts_open(app);
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_a) {
        select_nav_group(app, "all");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_w) {
        select_nav_group(app, "wireless");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_e) {
        select_nav_group(app, "wired");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_v) {
        select_nav_group(app, "vpn");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_b) {
        select_nav_group(app, "bridge");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_t) {
        select_nav_group(app, "bluetooth");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_o) {
        select_nav_group(app, "other");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_y) {
        select_nav_group(app, "favorites");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_f) {
        select_nav_group(app, "frequent");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_h) {
        select_nav_group(app, "history");
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_u) {
        app_window_toggle_unused(app);
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_g) {
        app_window_toggle_grouping(app);
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_s) {
        app_show_page(app, "scanner");
        return TRUE;
    }
    if (key == GDK_KEY_F5) {
        app_window_refresh(app);
        return TRUE;
    }
    if (key == GDK_KEY_F11) {
        app_window_toggle_fullscreen(app);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_plus || key == GDK_KEY_equal || key == GDK_KEY_KP_Add)) {
        app_icon_zoom_step(app, 1);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_minus || key == GDK_KEY_KP_Subtract)) {
        app_icon_zoom_step(app, -1);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_0 || key == GDK_KEY_KP_0)) {
        app_icon_zoom_step(app, 0);
        return TRUE;
    }
    /* Plain keys: ignore Shift/Ctrl/Alt/Super (Shift alone may be set with caps). */
    GdkModifierType chord = mods & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK | GDK_SHIFT_MASK);
    if (chord == 0 &&
        (key == GDK_KEY_Return || key == GDK_KEY_KP_Enter || key == GDK_KEY_space)) {
        /* Don't steal Space/Enter from focused entries or buttons. */
        GtkWidget *focus = gtk_window_get_focus(app->window);
        if (focus && (GTK_IS_EDITABLE(focus) || GTK_IS_TEXT(focus) || GTK_IS_TEXT_VIEW(focus) ||
                      GTK_IS_ENTRY(focus))) {
            return FALSE;
        }
        activate_selected_connection(app);
        return TRUE;
    }
    if (chord == 0 && key == GDK_KEY_Escape) {
        if (app->selected_uuid) {
            g_clear_pointer(&app->selected_uuid, g_free);
            ui_connections_reload(app);
            ui_inspector_update(app, NULL);
            app_show_conn_log(app, NULL);
            return TRUE;
        }
        return FALSE;
    }
    if (chord == 0 && (key == GDK_KEY_Delete || key == GDK_KEY_KP_Delete)) {
        GtkWidget *focus = gtk_window_get_focus(app->window);
        if (focus && (GTK_IS_EDITABLE(focus) || GTK_IS_TEXT(focus) || GTK_IS_TEXT_VIEW(focus) ||
                      GTK_IS_ENTRY(focus))) {
            return FALSE;
        }
        if (app->selected_uuid && *app->selected_uuid) {
            char *uuid = g_strdup(app->selected_uuid);
            ui_conn_toggle_hidden(app, uuid);
            g_free(uuid);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

void app_keys_install(AppState *app) {
    if (!app || !app->window) {
        return;
    }
    GtkEventController *keys = gtk_event_controller_key_new();
    /* Capture before scrolled windows / selectable log labels eat PageUp/Dn. */
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_key_pressed), app);
    gtk_widget_add_controller(GTK_WIDGET(app->window), keys);
}
