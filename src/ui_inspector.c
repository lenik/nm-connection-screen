/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_connections_private.h"
#include "bridge_util.h"
#include "paths.h"
#include "conn_props.h"

#include <bas/locale/i18n.h>

typedef struct {
    AppState *app;
    char *uuid;
} IconPickCtx;

static void icon_pick_ctx_free(IconPickCtx *ctx) {
    if (!ctx) {
        return;
    }
    g_free(ctx->uuid);
    g_free(ctx);
}

static void on_icon_file_chosen(GObject *source, GAsyncResult *res, gpointer user_data) {
    IconPickCtx *ctx = user_data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
            app_show_status(ctx->app, error->message);
        }
        g_error_free(error);
        icon_pick_ctx_free(ctx);
        return;
    }
    if (file) {
        char *path = g_file_get_path(file);
        ncs_icons_set_path(&ctx->app->icons, ctx->uuid, path);
        g_free(path);
        g_object_unref(file);
        app_persist_all(ctx->app);
        ui_connections_reload(ctx->app);
        app_show_status(ctx->app, _("Icon updated"));
    }
    icon_pick_ctx_free(ctx);
}

void ui_conn_pick_icon(AppState *app, const char *uuid) {
    IconPickCtx *ctx = g_new0(IconPickCtx, 1);
    ctx->app = app;
    ctx->uuid = g_strdup(uuid);
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Choose connection icon"));
    gtk_file_dialog_open(dialog, app->window, NULL, on_icon_file_chosen, ctx);
    g_object_unref(dialog);
}

typedef struct {
    AppState *app;
    char *uuid;
    char *id;
    char *type;
} DetailCtx;

static void detail_ctx_free(DetailCtx *ctx) {
    if (!ctx) {
        return;
    }
    g_free(ctx->uuid);
    g_free(ctx->id);
    g_free(ctx->type);
    g_free(ctx);
}

static void on_pick_icon(GtkButton *btn, gpointer user_data) {
    (void)btn;
    DetailCtx *ctx = user_data;
    ui_conn_pick_icon(ctx->app, ctx->uuid);
}

static void on_clear_icon(GtkButton *btn, gpointer user_data) {
    (void)btn;
    DetailCtx *ctx = user_data;
    ncs_icons_clear_uuid(&ctx->app->icons, ctx->uuid);
    app_persist_all(ctx->app);
    ui_connections_reload(ctx->app);
    app_show_status(ctx->app, _("Icon reset"));
}

static void on_group_toggled(GtkCheckButton *check, gpointer user_data) {
    DetailCtx *ctx = user_data;
    const char *gid = g_object_get_data(G_OBJECT(check), "group-id");
    NcsGroup *group = ncs_groups_find(&ctx->app->groups, gid);
    if (!group) {
        return;
    }
    if (gtk_check_button_get_active(check)) {
        ncs_group_add_member(group, ctx->uuid);
    } else {
        ncs_group_remove_member(group, ctx->uuid);
    }
    app_persist_all(ctx->app);
    ui_connections_reload(ctx->app);
    ui_sidebar_reload(ctx->app);
}

void ui_connection_detail_open(AppState *app, const NcsConnInfo *info) {
    DetailCtx *ctx = g_new0(DetailCtx, 1);
    ctx->app = app;
    ctx->uuid = g_strdup(info->uuid);
    ctx->id = g_strdup(info->id);
    ctx->type = g_strdup(info->type);

    GtkWidget *dialog = gtk_window_new();
    ui_prepare_themed_dialog(dialog);
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), info->id ? info->id : "Connection");
    gtk_window_set_default_size(GTK_WINDOW(dialog), 480, 520);
    g_object_set_data_full(G_OBJECT(dialog), "ctx", ctx, (GDestroyNotify)detail_ctx_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);

    char *hdr = g_strdup_printf("%s\n%s", info->id ? info->id : "", info->type ? info->type : "");
    GtkWidget *label = gtk_label_new(hdr);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    g_free(hdr);
    gtk_box_append(GTK_BOX(box), label);

    guint count = ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days,
                                          ncs_now_unix());
    char *hist =
        g_strdup_printf("Used %u times in the last %u days", count, app->prefs.frequent_days);
    GtkWidget *hl = gtk_label_new(hist);
    gtk_widget_add_css_class(hl, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(hl), 0);
    g_free(hist);
    gtk_box_append(GTK_BOX(box), hl);

    GtkWidget *icon_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *pick = gtk_button_new_with_label(_("Custom icon…"));
    GtkWidget *clear = gtk_button_new_with_label(_("Reset icon"));
    g_signal_connect(pick, "clicked", G_CALLBACK(on_pick_icon), ctx);
    g_signal_connect(clear, "clicked", G_CALLBACK(on_clear_icon), ctx);
    gtk_box_append(GTK_BOX(icon_row), pick);
    gtk_box_append(GTK_BOX(icon_row), clear);
    gtk_box_append(GTK_BOX(box), icon_row);

    GtkWidget *g_title = gtk_label_new(_("Groups"));
    gtk_label_set_xalign(GTK_LABEL(g_title), 0);
    gtk_widget_add_css_class(g_title, "ncs-panel-title");
    gtk_box_append(GTK_BOX(box), g_title);

    GtkWidget *gbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    for (guint i = 0; i < app->groups.groups->len; i++) {
        NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
        GtkWidget *check = gtk_check_button_new_with_label(g->name);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), ncs_group_has_member(g, info->uuid));
        g_object_set_data_full(G_OBJECT(check), "group-id", g_strdup(g->id), g_free);
        g_signal_connect(check, "toggled", G_CALLBACK(on_group_toggled), ctx);
        gtk_box_append(GTK_BOX(gbox), check);
    }
    if (app->groups.groups->len == 0) {
        gtk_box_append(GTK_BOX(gbox), gtk_label_new(_("No groups yet — use New group… in the sidebar.")));
    }
    gtk_box_append(GTK_BOX(box), gbox);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(box), close);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void inspector_add_row(GtkWidget *box, const char *key, const char *value) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *k = gtk_label_new(key);
    gtk_widget_add_css_class(k, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(k), 0);
    gtk_label_set_width_chars(GTK_LABEL(k), 14);
    gtk_label_set_ellipsize(GTK_LABEL(k), PANGO_ELLIPSIZE_END);
    GtkWidget *v = gtk_label_new(value ? value : "");
    gtk_widget_add_css_class(v, "ncs-prop-value");
    gtk_label_set_xalign(GTK_LABEL(v), 0);
    gtk_label_set_wrap(GTK_LABEL(v), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(v), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(v), TRUE);
    gtk_widget_set_hexpand(v, TRUE);
    gtk_box_append(GTK_BOX(row), k);
    gtk_box_append(GTK_BOX(row), v);
    gtk_box_append(GTK_BOX(box), row);
}

static void inspector_clear_props(AppState *app) {
    if (!app->right_props_box) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(app->right_props_box);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(app->right_props_box), child);
        child = next;
    }
}

void ui_inspector_update(AppState *app, const NcsConnInfo *info) {
    if (!app || !app->right_props_box) {
        return;
    }
    inspector_clear_props(app);
    if (!info) {
        GtkWidget *empty = gtk_label_new(_("Select a connection"));
        gtk_widget_add_css_class(empty, "ncs-muted");
        gtk_widget_add_css_class(empty, "ncs-empty-hint");
        gtk_label_set_xalign(GTK_LABEL(empty), 0);
        gtk_box_append(GTK_BOX(app->right_props_box), empty);
        app_show_conn_log(app, NULL);
        return;
    }

    GtkWidget *title = gtk_label_new(info->id ? info->id : _("Connection"));
    gtk_widget_add_css_class(title, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(app->right_props_box), title);

    inspector_add_row(app->right_props_box, _("Type"), info->type ? info->type : "");
    if (info->scope && *info->scope) {
        inspector_add_row(app->right_props_box, _("Scope"), info->scope);
    }
    inspector_add_row(app->right_props_box, _("State"), ncs_state_label(info->state));
    inspector_add_row(app->right_props_box, _("UUID"), info->uuid ? info->uuid : "");
    if (info->iface && *info->iface) {
        inspector_add_row(app->right_props_box, _("Interface"), info->iface);
    }
    if (info->ssid && *info->ssid) {
        inspector_add_row(app->right_props_box, _("SSID"), info->ssid);
    }
    inspector_add_row(app->right_props_box, _("Autoconnect"),
                      info->autoconnect ? _("Yes") : _("No"));
    {
        char *rate = ui_format_rate_kbps(info->rate_kbps);
        inspector_add_row(app->right_props_box, _("Bandwidth"), rate);
        g_free(rate);
    }

    guint uses =
        ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days, ncs_now_unix());
    char *uses_s =
        g_strdup_printf(_("%u in last %u days"), uses, app->prefs.frequent_days);
    inspector_add_row(app->right_props_box, _("Uses"), uses_s);
    g_free(uses_s);

    char *ago = ui_format_last_used(ncs_history_last_used(&app->history, info->uuid), ncs_now_unix());
    inspector_add_row(app->right_props_box, _("Recent"), ago);
    g_free(ago);

    if (info->iface || (info->id && ncs_iface_looks_like_bridge(info->id))) {
        const char *br_iface = info->iface && *info->iface ? info->iface : info->id;
        char *full = ncs_bridge_describe(br_iface);
        if (full && *full) {
            inspector_add_row(app->right_props_box, _("Purpose"), full);
        }
        g_free(full);
    } else if (info->detail && *info->detail) {
        inspector_add_row(app->right_props_box, _("Purpose"), info->detail);
    }

    GPtrArray *extra = ncs_conn_props_collect(app->nm, info);
    for (guint i = 0; i < extra->len; i++) {
        NcsPropRow *r = g_ptr_array_index(extra, i);
        inspector_add_row(app->right_props_box, r->key, r->value);
    }
    ncs_prop_rows_free(extra);
}

static gboolean inspector_split_apply_ratio(gpointer user_data) {
    AppState *app = user_data;
    if (!app || !app->inspector_split || app->inspector_split_ratio_set) {
        return G_SOURCE_REMOVE;
    }
    int h = gtk_widget_get_height(app->inspector_split);
    if (h <= 0) {
        return G_SOURCE_CONTINUE;
    }
    /* Properties : Log ≈ 3 : 1 */
    gtk_paned_set_position(GTK_PANED(app->inspector_split), (h * 3) / 4);
    app->inspector_split_ratio_set = TRUE;
    return G_SOURCE_REMOVE;
}

static void on_inspector_split_map(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    AppState *app = user_data;
    if (!app->inspector_split_ratio_set) {
        g_idle_add(inspector_split_apply_ratio, app);
    }
}

GtkWidget *ui_inspector_build(AppState *app) {
    GtkWidget *pane = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(pane, "ncs-right-pane");
    gtk_widget_set_size_request(pane, 320, -1);

    GtkWidget *split = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    app->inspector_split = split;
    app->inspector_split_ratio_set = FALSE;
    gtk_widget_set_vexpand(split, TRUE);
    gtk_paned_set_wide_handle(GTK_PANED(split), TRUE);
    gtk_paned_set_resize_start_child(GTK_PANED(split), TRUE);
    gtk_paned_set_shrink_start_child(GTK_PANED(split), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(split), TRUE);
    gtk_paned_set_shrink_end_child(GTK_PANED(split), TRUE);
    g_signal_connect(split, "map", G_CALLBACK(on_inspector_split_map), app);

    /* Top: properties */
    GtkWidget *props_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(props_wrap, "ncs-props-panel");
    gtk_widget_set_size_request(props_wrap, -1, 0);

    GtkWidget *props_cap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(props_cap, "ncs-pane-caption");
    GtkWidget *props_hdr = gtk_label_new(_("Properties"));
    gtk_widget_add_css_class(props_hdr, "ncs-pane-caption-label");
    gtk_label_set_xalign(GTK_LABEL(props_hdr), 0);
    gtk_widget_set_hexpand(props_hdr, TRUE);
    gtk_box_append(GTK_BOX(props_cap), props_hdr);
    gtk_box_append(GTK_BOX(props_wrap), props_cap);

    GtkWidget *props_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(props_scroll, TRUE);
    gtk_widget_set_margin_start(props_scroll, 10);
    gtk_widget_set_margin_end(props_scroll, 10);
    gtk_widget_set_margin_top(props_scroll, 8);
    gtk_widget_set_margin_bottom(props_scroll, 8);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(props_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(props_scroll), FALSE);
    app->right_props_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(app->right_props_box, "ncs-props-body");
    gtk_widget_set_hexpand(app->right_props_box, TRUE);
    gtk_widget_set_vexpand(app->right_props_box, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(props_scroll), app->right_props_box);
    gtk_box_append(GTK_BOX(props_wrap), props_scroll);
    gtk_paned_set_start_child(GTK_PANED(split), props_wrap);

    /* Bottom: log table (Time | Event) */
    GtkWidget *log_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(log_wrap, "ncs-log-panel");
    gtk_widget_set_size_request(log_wrap, -1, 0);

    GtkWidget *log_cap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(log_cap, "ncs-pane-caption");
    GtkWidget *log_hdr = gtk_label_new(_("Log"));
    gtk_widget_add_css_class(log_hdr, "ncs-pane-caption-label");
    gtk_label_set_xalign(GTK_LABEL(log_hdr), 0);
    gtk_widget_set_hexpand(log_hdr, TRUE);
    gtk_box_append(GTK_BOX(log_cap), log_hdr);
    gtk_box_append(GTK_BOX(log_wrap), log_cap);

    GtkWidget *log_cols = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(log_cols, "ncs-log-header");
    gtk_widget_set_margin_start(log_cols, 8);
    gtk_widget_set_margin_end(log_cols, 8);
    gtk_widget_set_margin_top(log_cols, 4);
    GtkWidget *time_hdr = gtk_label_new(_("Time"));
    gtk_widget_add_css_class(time_hdr, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(time_hdr), 0);
    GtkWidget *event_hdr = gtk_label_new(_("Event"));
    gtk_widget_add_css_class(event_hdr, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(event_hdr), 0);
    gtk_widget_set_hexpand(event_hdr, TRUE);
    app->right_log_time_sg = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
    gtk_size_group_add_widget(app->right_log_time_sg, time_hdr);
    gtk_box_append(GTK_BOX(log_cols), time_hdr);
    gtk_box_append(GTK_BOX(log_cols), event_hdr);
    gtk_box_append(GTK_BOX(log_wrap), log_cols);

    GtkWidget *log_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(log_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(log_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(log_scroll), FALSE);
    app->right_log_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(app->right_log_list), GTK_SELECTION_NONE);
    gtk_list_box_set_show_separators(GTK_LIST_BOX(app->right_log_list), FALSE);
    gtk_widget_add_css_class(app->right_log_list, "ncs-log-list");
    gtk_widget_add_css_class(app->right_log_list, "transparent");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(log_scroll), app->right_log_list);
    gtk_box_append(GTK_BOX(log_wrap), log_scroll);
    gtk_paned_set_end_child(GTK_PANED(split), log_wrap);

    gtk_box_append(GTK_BOX(pane), split);
    ui_inspector_update(app, NULL);
    return pane;
}
