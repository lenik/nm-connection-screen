/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_conn_card.h"
#include "ui_connections_private.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

typedef struct {
    AppState *app;
    char *uuid;
    char *id;
    char *type;
    NcsConnState state;
    gboolean available;
    GtkWidget *popover;
} CtxMenuState;

/* Explicit icon+label rows — GMenu/PopoverMenu often paints no icons for FileIcon SVGs. */
GtkWidget *ui_ctx_menu_row(const char *label, const char *icon_name, const char *icon_path,
                           const char *action_name, GVariant *target) {
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, "ncs-ctx-item");
    gtk_widget_set_halign(btn, GTK_ALIGN_FILL);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), 18);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, icon_path, "image-missing");
    gtk_box_append(GTK_BOX(row), img);

    GtkWidget *lab = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(lab), 0);
    gtk_widget_set_hexpand(lab, TRUE);
    gtk_box_append(GTK_BOX(row), lab);
    gtk_button_set_child(GTK_BUTTON(btn), row);

    if (action_name && *action_name) {
        gtk_actionable_set_action_name(GTK_ACTIONABLE(btn), action_name);
        if (target) {
            gtk_actionable_set_action_target_value(GTK_ACTIONABLE(btn), target);
        }
    }
    return btn;
}

GtkWidget *ui_ctx_menu_separator(void) {
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_margin_top(sep, 4);
    gtk_widget_set_margin_bottom(sep, 4);
    return sep;
}

static void ctx_menu_state_free(gpointer p) {
    CtxMenuState *st = p;
    if (!st) {
        return;
    }
    g_free(st->uuid);
    g_free(st->id);
    g_free(st->type);
    g_free(st);
}

static void popdown_ctx_popover(CtxMenuState *st) {
    if (st && st->popover) {
        gtk_popover_popdown(GTK_POPOVER(st->popover));
    }
}

static void on_btn_destroy_unparent_popover(GtkWidget *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *pop = user_data;
    if (GTK_IS_WIDGET(pop) && gtk_widget_get_parent(pop)) {
        gtk_widget_unparent(pop);
    }
}

static void on_ctx_action_connect(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    CardCtx tmp = {
        .app = st->app,
        .uuid = st->uuid,
        .id = st->id,
        .type = st->type,
        .state = st->state,
    };
    ui_card_activate(&tmp);
    popdown_ctx_popover(st);
}

static void on_ctx_action_details(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    NcsConnInfo info = {
        .uuid = st->uuid,
        .id = st->id,
        .type = st->type,
        .state = st->state,
    };
    AppState *app = st->app;
    popdown_ctx_popover(st);
    ui_connection_detail_open(app, &info);
}

static void on_ctx_action_show_qr(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    ui_wifi_qr_schedule(st->app, st->uuid, st->id);
    popdown_ctx_popover(st);
}

static void on_ctx_action_toggle_group(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    CtxMenuState *st = user_data;
    const char *gid = g_variant_get_string(param, NULL);
    AppState *app = st->app;
    NcsGroup *group = ncs_groups_find(&app->groups, gid);
    if (!group) {
        popdown_ctx_popover(st);
        return;
    }
    if (ncs_group_has_member(group, st->uuid)) {
        ncs_group_remove_member(group, st->uuid);
        app_show_status(app, _("Removed from group"));
    } else {
        ncs_group_add_member(group, st->uuid);
        app_show_status(app, _("Added to group"));
    }
    app_persist_all(app);
    popdown_ctx_popover(st);
    ui_sidebar_reload(app);
    ui_connections_reload(app);
}

static void on_ctx_action_set_icon(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    char *uuid = g_strdup(st->uuid);
    popdown_ctx_popover(st);
    ui_conn_pick_icon(app, uuid);
    g_free(uuid);
}

static void on_ctx_action_clear_icon(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    ncs_icons_clear_uuid(&app->icons, st->uuid);
    app_persist_all(app);
    popdown_ctx_popover(st);
    ui_connections_reload(app);
    app_show_status(app, _("Icon reset"));
}

static void on_ctx_action_toggle_favorite(GSimpleAction *action, GVariant *param,
                                         gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    gboolean on = !ncs_prefs_is_favorite(&app->prefs, st->uuid);
    ncs_prefs_set_favorite(&app->prefs, st->uuid, on);
    app_persist_all(app);
    popdown_ctx_popover(st);
    ui_connections_reload(app);
    app_show_status(app, on ? _("Added to favorites") : _("Removed from favorites"));
}

static void on_ctx_action_new_group(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    char *uuid = g_strdup(st->uuid);
    popdown_ctx_popover(st);
    ui_sidebar_begin_group(app, uuid);
    g_free(uuid);
}

static gboolean ctx_popover_unparent_idle(gpointer data) {
    GtkWidget *popover = data;
    if (!GTK_IS_WIDGET(popover)) {
        return G_SOURCE_REMOVE;
    }
    /* Drop actions only after activate has run (closed can fire first). */
    gtk_widget_insert_action_group(popover, "ctx", NULL);
    if (gtk_widget_get_parent(popover)) {
        gtk_widget_unparent(popover);
    }
    return G_SOURCE_REMOVE;
}

static void ctx_remove_outside_dismiss(GtkWidget *popover) {
    if (!GTK_IS_WIDGET(popover)) {
        return;
    }
    GtkEventController *outside = g_object_get_data(G_OBJECT(popover), "ncs-outside-dismiss");
    GtkWidget *host = g_object_get_data(G_OBJECT(popover), "ncs-outside-host");
    if (outside && host && GTK_IS_WIDGET(host)) {
        gtk_widget_remove_controller(host, outside);
    }
    g_object_set_data(G_OBJECT(popover), "ncs-outside-dismiss", NULL);
    g_object_set_data(G_OBJECT(popover), "ncs-outside-host", NULL);
}

/* GtkPopover autohide often misses finger taps outside (emulated pointer /
 * scrolled children eat the event). Capture on the window and pop down. */
static void on_ctx_outside_pressed(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                                   gpointer user_data) {
    (void)n_press;
    GtkWidget *popover = user_data;
    if (!GTK_IS_POPOVER(popover) || !gtk_widget_get_visible(popover)) {
        return;
    }
    GtkWidget *host = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    if (!host) {
        return;
    }
    GtkWidget *pick = gtk_widget_pick(host, x, y, GTK_PICK_DEFAULT);
    for (GtkWidget *w = pick; w; w = gtk_widget_get_parent(w)) {
        if (GTK_IS_POPOVER(w)) {
            return; /* press landed in this menu or a nested submenu */
        }
    }
    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    gtk_popover_popdown(GTK_POPOVER(popover));
}

static void ctx_install_outside_dismiss(GtkWidget *popover, GtkWidget *host) {
    if (!popover || !host) {
        return;
    }
    ctx_remove_outside_dismiss(popover);
    GtkGesture *outside = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(outside), 0); /* any button / touch */
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(outside), GTK_PHASE_CAPTURE);
    g_signal_connect(outside, "pressed", G_CALLBACK(on_ctx_outside_pressed), popover);
    gtk_widget_add_controller(host, GTK_EVENT_CONTROLLER(outside));
    g_object_set_data(G_OBJECT(popover), "ncs-outside-dismiss", outside);
    g_object_set_data(G_OBJECT(popover), "ncs-outside-host", host);
}

static void on_ctx_popover_closed(GtkPopover *popover, gpointer user_data) {
    (void)user_data;
    /* Do not clear "ctx" here — Show QR / Connect would become no-ops. */
    ctx_remove_outside_dismiss(GTK_WIDGET(popover));
    g_idle_add(ctx_popover_unparent_idle, GTK_WIDGET(popover));
}

void ui_conn_menu_popup(CardCtx *ctx, GtkWidget *anchor, gdouble x, gdouble y) {
    ui_card_select(ctx, anchor);

    CtxMenuState *st = g_new0(CtxMenuState, 1);
    st->app = ctx->app;
    st->uuid = g_strdup(ctx->uuid);
    st->id = g_strdup(ctx->id);
    st->type = g_strdup(ctx->type);
    st->state = ctx->state;
    st->available = ctx->available;

    GSimpleActionGroup *actions = g_simple_action_group_new();
    const GActionEntry entries[] = {
        {"connect", on_ctx_action_connect, NULL, NULL, NULL, {0}},
        {"details", on_ctx_action_details, NULL, NULL, NULL, {0}},
        {"show-qr", on_ctx_action_show_qr, NULL, NULL, NULL, {0}},
        {"toggle-favorite", on_ctx_action_toggle_favorite, NULL, NULL, NULL, {0}},
        {"set-icon", on_ctx_action_set_icon, NULL, NULL, NULL, {0}},
        {"clear-icon", on_ctx_action_clear_icon, NULL, NULL, NULL, {0}},
        {"toggle-group", on_ctx_action_toggle_group, "s", NULL, NULL, {0}},
        {"new-group", on_ctx_action_new_group, NULL, NULL, NULL, {0}},
        {"noop", NULL, NULL, NULL, NULL, {0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(actions), entries, G_N_ELEMENTS(entries), st);

    GSimpleAction *noop = G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(actions), "noop"));
    if (noop) {
        g_simple_action_set_enabled(noop, FALSE);
    }

    gboolean connected =
        ctx->state == NCS_CONN_STATE_ACTIVATED || ctx->state == NCS_CONN_STATE_ACTIVATING;
    gboolean is_fav = ncs_prefs_is_favorite(&ctx->app->prefs, ctx->uuid);
    const char *connect_label = _("Connect");
    if (connected) {
        connect_label = _("Disconnect");
    } else if (!ctx->available) {
        connect_label = _("Connect anyway");
    }

    AppState *app = ctx->app;
    ncs_groups_sort_by_order(&app->groups);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(box, "ncs-ctx-menu");
    gtk_box_append(GTK_BOX(box),
                   ui_ctx_menu_row(connect_label, connected ? "tabler:network-off" : "tabler:link",
                                NULL, "ctx.connect", NULL));
    gtk_box_append(GTK_BOX(box),
                   ui_ctx_menu_row(_("Details…"), "tabler:info-circle", NULL, "ctx.details", NULL));
    if (ncs_nm_backend_conn_is_wifi(ctx->app->nm, ctx->uuid) ||
        (ctx->type && (g_str_has_prefix(ctx->type, "802-11-wireless") ||
                       strcmp(ctx->type, "wifi") == 0))) {
        gtk_box_append(GTK_BOX(box),
                       ui_ctx_menu_row(_("Show QR code"), "tabler:qrcode", NULL, "ctx.show-qr", NULL));
    }
    gtk_box_append(GTK_BOX(box),
                   ui_ctx_menu_row(is_fav ? _("Remove from favorites") : _("Add to favorites"),
                                is_fav ? "tabler:star-off" : "tabler:star", NULL,
                                "ctx.toggle-favorite", NULL));
    gtk_box_append(GTK_BOX(box),
                   ui_ctx_menu_row(_("Set icon…"), "tabler:photo", NULL, "ctx.set-icon", NULL));
    gtk_box_append(GTK_BOX(box),
                   ui_ctx_menu_row(_("Reset icon"), "tabler:photo-off", NULL, "ctx.clear-icon", NULL));

    gtk_box_append(GTK_BOX(box), ui_ctx_menu_separator());

    /* Groups cascade as a nested popover (submenu). */
    GtkWidget *groups_btn = gtk_button_new();
    gtk_widget_add_css_class(groups_btn, "flat");
    gtk_widget_add_css_class(groups_btn, "ncs-ctx-item");
    GtkWidget *grow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *gimg = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(gimg), 18);
    ncs_stock_icon_apply(GTK_IMAGE(gimg), "tabler:folders", NULL, "folder-symbolic");
    gtk_box_append(GTK_BOX(grow), gimg);
    GtkWidget *glab = gtk_label_new(_("Groups"));
    gtk_label_set_xalign(GTK_LABEL(glab), 0);
    gtk_widget_set_hexpand(glab, TRUE);
    gtk_box_append(GTK_BOX(grow), glab);
    GtkWidget *gchev = gtk_label_new("›");
    gtk_widget_add_css_class(gchev, "ncs-muted");
    gtk_box_append(GTK_BOX(grow), gchev);
    gtk_button_set_child(GTK_BUTTON(groups_btn), grow);

    GtkWidget *sub_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(sub_box, "ncs-ctx-menu");
    if (app->groups.groups->len == 0) {
        GtkWidget *empty =
            ui_ctx_menu_row(_("No groups yet"), "tabler:folder", NULL, "ctx.noop", NULL);
        gtk_widget_set_sensitive(empty, FALSE);
        gtk_box_append(GTK_BOX(sub_box), empty);
    } else {
        for (guint i = 0; i < app->groups.groups->len; i++) {
            NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
            gboolean in = ncs_group_has_member(g, ctx->uuid);
            char *label = in ? g_strdup_printf("✓ %s", g->name) : g_strdup(g->name);
            GVariant *target = g_variant_new_string(g->id);
            gtk_box_append(GTK_BOX(sub_box),
                           ui_ctx_menu_row(label,
                                        g->icon_name && *g->icon_name ? g->icon_name : "folder",
                                        g->icon_path, "ctx.toggle-group", target));
            g_free(label);
        }
    }
    GtkWidget *sub = gtk_popover_new();
    gtk_widget_add_css_class(sub, "ncs-menu-popover");
    gtk_popover_set_child(GTK_POPOVER(sub), sub_box);
    gtk_popover_set_position(GTK_POPOVER(sub), GTK_POS_RIGHT);
    gtk_popover_set_has_arrow(GTK_POPOVER(sub), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(sub), TRUE);
    gtk_widget_set_parent(sub, groups_btn);
    gtk_widget_insert_action_group(sub, "ctx", G_ACTION_GROUP(actions));
    g_signal_connect(groups_btn, "destroy", G_CALLBACK(on_btn_destroy_unparent_popover), sub);
    g_signal_connect_swapped(groups_btn, "clicked", G_CALLBACK(gtk_popover_popup), sub);
    gtk_box_append(GTK_BOX(box), groups_btn);

    gtk_box_append(GTK_BOX(box), ui_ctx_menu_separator());
    gtk_box_append(GTK_BOX(box), ui_ctx_menu_row(_("Add to new group…"), "tabler:folder-plus", NULL,
                                              "ctx.new-group", NULL));

    GtkWidget *popover = gtk_popover_new();
    gtk_widget_add_css_class(popover, "ncs-menu-popover");
    gtk_popover_set_child(GTK_POPOVER(popover), box);
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "ctx-state", st, ctx_menu_state_free);
    g_object_set_data_full(G_OBJECT(popover), "ctx-actions", actions, g_object_unref);

    gtk_widget_insert_action_group(popover, "ctx", G_ACTION_GROUP(actions));
    /* Parent to the window — not the tile — so list/icon reload cannot
     * finalize the anchor while the popover is still a child (Gtk CRITICAL). */
    GtkWidget *root = GTK_WIDGET(app->window);
    gtk_widget_set_parent(popover, root ? root : anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
    gtk_popover_set_cascade_popdown(GTK_POPOVER(popover), TRUE);
    {
        graphene_point_t local = GRAPHENE_POINT_INIT((float)x, (float)y);
        graphene_point_t in_root;
        GdkRectangle rect = {(int)x, (int)y, 1, 1};
        if (root && gtk_widget_compute_point(anchor, root, &local, &in_root)) {
            rect.x = (int)in_root.x;
            rect.y = (int)in_root.y;
        }
        gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    }
    g_signal_connect(popover, "closed", G_CALLBACK(on_ctx_popover_closed), NULL);
    ctx_install_outside_dismiss(popover, root ? root : anchor);
    gtk_popover_popup(GTK_POPOVER(popover));
}
