/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_group_icons.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

static void refresh_group_icon_widgets(GroupEditCtx *ctx) {
    if (!ctx || !ctx->app) {
        return;
    }
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g) {
        return;
    }
    GtkWidget *bar = ui_find_group_bar(ctx->app);
    GtkWidget *preview = bar ? g_object_get_data(G_OBJECT(bar), "icon-preview") : NULL;
    if (preview && GTK_IS_IMAGE(preview)) {
        gtk_image_set_pixel_size(GTK_IMAGE(preview), 36);
        ncs_stock_icon_apply(GTK_IMAGE(preview), g->icon_name, g->icon_path, "folder-symbolic");
    }
    ui_sidebar_reload(ctx->app);
}

static void on_group_stock_icon(GtkButton *btn, gpointer user_data) {
    GroupEditCtx *ctx = user_data;
    const char *icon = g_object_get_data(G_OBJECT(btn), "icon-name");
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g || !icon) {
        return;
    }
    g_free(g->icon_name);
    g_free(g->icon_path);
    g->icon_name = g_strdup_printf("%s%s", NCS_TABLER_PREFIX, icon);
    g->icon_path = NULL;
    app_persist_all(ctx->app);
    refresh_group_icon_widgets(ctx);
    app_show_status(ctx->app, _("Group icon updated"));
    GtkWidget *pop = g_object_get_data(G_OBJECT(btn), "popover");
    if (pop) {
        gtk_popover_popdown(GTK_POPOVER(pop));
    }
}

static void on_group_icon_file(GObject *source, GAsyncResult *res, gpointer user_data) {
    GroupEditCtx *ctx = user_data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
            app_show_status(ctx->app, error->message);
        }
        g_error_free(error);
        ui_group_edit_ctx_free(ctx);
        return;
    }
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (g && file) {
        char *path = g_file_get_path(file);
        g_free(g->icon_path);
        g_free(g->icon_name);
        g->icon_path = path;
        g->icon_name = NULL;
        app_persist_all(ctx->app);
        refresh_group_icon_widgets(ctx);
        app_show_status(ctx->app, _("Group icon updated"));
    }
    if (file) {
        g_object_unref(file);
    }
    ui_group_edit_ctx_free(ctx);
}

static void on_group_upload_icon(GroupEditCtx *ctx) {
    GroupEditCtx *copy = g_new0(GroupEditCtx, 1);
    copy->app = ctx->app;
    copy->group_id = g_strdup(ctx->group_id);
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Choose group icon"));
    gtk_file_dialog_open(dialog, ctx->app->window, NULL, on_group_icon_file, copy);
    g_object_unref(dialog);
}

static void on_group_clear_icon(GroupEditCtx *ctx) {
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g) {
        return;
    }
    g_clear_pointer(&g->icon_name, g_free);
    g_clear_pointer(&g->icon_path, g_free);
    app_persist_all(ctx->app);
    refresh_group_icon_widgets(ctx);
}

void ui_clear_stock_icon_popover(GtkWidget *bar) {
    if (!bar) {
        return;
    }
    GtkWidget *pop = g_object_get_data(G_OBJECT(bar), "stock-popover");
    if (GTK_IS_WIDGET(pop)) {
        gtk_widget_unparent(pop);
    }
    g_object_set_data(G_OBJECT(bar), "stock-popover", NULL);
}

typedef struct {
    GroupEditCtx *ctx;
    GtkWidget *flow;
    GtkWidget *popover;
    GtkWidget *status;
    guint search_source;
} StockPickerState;

static void stock_picker_fill(StockPickerState *st, const char *keyword) {
    if (!st || !st->flow) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(st->flow);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(GTK_FLOW_BOX(st->flow), child);
        child = next;
    }

    GPtrArray *names = ncs_stock_icon_search(keyword, 240);
    for (guint i = 0; i < names->len; i++) {
        const char *n = g_ptr_array_index(names, i);
        const char *path = ncs_stock_icon_path(n);
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "ncs-view-btn");
        gtk_widget_add_css_class(b, "flat");
        gtk_widget_set_tooltip_text(b, n);
        GtkWidget *img = gtk_image_new();
        gtk_image_set_pixel_size(GTK_IMAGE(img), 26);
        if (path) {
            gtk_image_set_from_file(GTK_IMAGE(img), path);
        } else {
            gtk_image_set_from_icon_name(GTK_IMAGE(img), "image-missing-symbolic");
        }
        gtk_button_set_child(GTK_BUTTON(b), img);
        g_object_set_data_full(G_OBJECT(b), "icon-name", g_strdup(n), g_free);
        g_object_set_data(G_OBJECT(b), "popover", st->popover);
        g_signal_connect(b, "clicked", G_CALLBACK(on_group_stock_icon), st->ctx);
        gtk_flow_box_append(GTK_FLOW_BOX(st->flow), b);
    }
    if (st->status) {
        const GPtrArray *all = ncs_stock_icon_catalog();
        char *msg = g_strdup_printf(_("Showing %u of %u — type to filter"), names->len, all->len);
        gtk_label_set_text(GTK_LABEL(st->status), msg);
        g_free(msg);
    }
    g_ptr_array_free(names, TRUE);
}

static gboolean stock_picker_search_idle(gpointer user_data) {
    StockPickerState *st = user_data;
    st->search_source = 0;
    GtkWidget *entry = g_object_get_data(G_OBJECT(st->popover), "search-entry");
    const char *q = entry ? gtk_editable_get_text(GTK_EDITABLE(entry)) : "";
    stock_picker_fill(st, q);
    return G_SOURCE_REMOVE;
}

static void on_stock_search_changed(GtkEditable *editable, gpointer user_data) {
    (void)editable;
    StockPickerState *st = user_data;
    if (st->search_source) {
        g_source_remove(st->search_source);
    }
    st->search_source = g_timeout_add(120, stock_picker_search_idle, st);
}

static void stock_picker_state_free(gpointer p) {
    StockPickerState *st = p;
    if (!st) {
        return;
    }
    if (st->search_source) {
        g_source_remove(st->search_source);
    }
    g_free(st);
}

void ui_group_icon_picker_open(GtkWidget *anchor, GroupEditCtx *ctx) {
    GtkWidget *bar = ui_find_group_bar(ctx->app);
    ui_clear_stock_icon_popover(bar);

    GtkWidget *popover = gtk_popover_new();
    gtk_widget_set_parent(popover, bar ? bar : anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), TRUE);
    if (bar) {
        g_object_set_data(G_OBJECT(bar), "stock-popover", popover);
    }

    StockPickerState *st = g_new0(StockPickerState, 1);
    st->ctx = ctx;
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "picker-state", st, stock_picker_state_free);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(outer, 10);
    gtk_widget_set_margin_bottom(outer, 10);
    gtk_widget_set_margin_start(outer, 10);
    gtk_widget_set_margin_end(outer, 10);

    GtkWidget *search = gtk_search_entry_new();
    gtk_editable_set_width_chars(GTK_EDITABLE(search), 28);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(search),
                                          _("Search icons (wifi, server, …)"));
    g_object_set_data(G_OBJECT(popover), "search-entry", search);
    g_signal_connect(search, "search-changed", G_CALLBACK(on_stock_search_changed), st);
    gtk_box_append(GTK_BOX(outer), search);

    st->status = gtk_label_new("");
    gtk_widget_add_css_class(st->status, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(st->status), 0);
    gtk_box_append(GTK_BOX(outer), st->status);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_size_request(scroll, 320, 260);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);

    st->flow = gtk_flow_box_new();
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(st->flow), 6);
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(st->flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(st->flow), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), st->flow);
    gtk_box_append(GTK_BOX(outer), scroll);

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *upload = gtk_button_new_with_label(_("Upload…"));
    GtkWidget *reset = gtk_button_new_with_label(_("Reset"));
    g_signal_connect_swapped(upload, "clicked", G_CALLBACK(on_group_upload_icon), ctx);
    g_signal_connect_swapped(reset, "clicked", G_CALLBACK(on_group_clear_icon), ctx);
    g_signal_connect_swapped(upload, "clicked", G_CALLBACK(gtk_popover_popdown), popover);
    g_signal_connect_swapped(reset, "clicked", G_CALLBACK(gtk_popover_popdown), popover);
    gtk_box_append(GTK_BOX(actions), upload);
    gtk_box_append(GTK_BOX(actions), reset);
    gtk_box_append(GTK_BOX(outer), actions);

    stock_picker_fill(st, "");

    gtk_popover_set_child(GTK_POPOVER(popover), outer);
    if (bar && anchor && gtk_widget_get_parent(anchor)) {
        graphene_rect_t bounds;
        if (gtk_widget_compute_bounds(anchor, bar, &bounds)) {
            GdkRectangle rect = {
                .x = (int)bounds.origin.x,
                .y = (int)bounds.origin.y,
                .width = (int)bounds.size.width,
                .height = (int)bounds.size.height,
            };
            gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
        }
    }
    gtk_popover_popup(GTK_POPOVER(popover));
    gtk_widget_grab_focus(search);
}
