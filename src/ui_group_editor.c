/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_group_icons.h"
#include "ui_connections_private.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

/* Priority stars: 0–5 filled. Internal order 0–5 with lower = higher priority. */
static int order_to_stars(gint order) {
    if (order < 0) {
        order = 0;
    }
    if (order > 5) {
        return 0;
    }
    return 5 - order;
}

static gint stars_to_order(int stars) {
    if (stars < 0) {
        stars = 0;
    }
    if (stars > 5) {
        stars = 5;
    }
    return 5 - stars;
}

GtkWidget *ui_find_group_bar(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "group-bar"));
}

void ui_group_edit_ctx_free(gpointer p) {
    GroupEditCtx *ctx = p;
    if (!ctx) {
        return;
    }
    g_free(ctx->group_id);
    g_free(ctx);
}

static gboolean commit_group_rename(AppState *app, const char *group_id, const char *name) {
    if (!app || !group_id || !name) {
        return FALSE;
    }
    char *trimmed = g_strdup(name);
    g_strstrip(trimmed);
    if (!*trimmed) {
        g_free(trimmed);
        return FALSE;
    }
    NcsGroup *g = ncs_groups_find(&app->groups, group_id);
    if (!g) {
        g_free(trimmed);
        return FALSE;
    }
    if (g->name && strcmp(g->name, trimmed) == 0) {
        g_free(trimmed);
        return TRUE;
    }
    ncs_groups_rename(&app->groups, group_id, trimmed);
    g_free(trimmed);
    app_persist_all(app);
    ui_sidebar_reload(app);
    app_show_status(app, _("Group renamed"));
    return TRUE;
}

typedef struct {
    AppState *app;
    char *group_id;
    char *name;
} GroupRenameIdle;

static void group_rename_idle_free(gpointer p) {
    GroupRenameIdle *r = p;
    if (!r) {
        return;
    }
    g_free(r->group_id);
    g_free(r->name);
    g_free(r);
}

static gboolean commit_group_rename_idle(gpointer user_data) {
    GroupRenameIdle *r = user_data;
    commit_group_rename(r->app, r->group_id, r->name);
    group_rename_idle_free(r);
    return G_SOURCE_REMOVE;
}

static void on_group_name_notify_editing(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    AppState *app = user_data;
    if (!GTK_IS_EDITABLE_LABEL(obj)) {
        return;
    }
    GtkEditableLabel *el = GTK_EDITABLE_LABEL(obj);
    if (gtk_editable_label_get_editing(el)) {
        return;
    }
    /* Defer rename — committing synchronously during notify::editing / dispose
     * can trip gtk_widget_is_ancestor CRITICAL while the label is torn down. */
    const char *gid = g_object_get_data(obj, "group-id");
    const char *text = gtk_editable_get_text(GTK_EDITABLE(el));
    if (!gid || !text) {
        return;
    }
    GroupRenameIdle *r = g_new0(GroupRenameIdle, 1);
    r->app = app;
    r->group_id = g_strdup(gid);
    r->name = g_strdup(text);
    g_idle_add(commit_group_rename_idle, r);
}

static void refresh_priority_stars(GtkWidget *box, int stars) {
    if (!box) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(box);
    int i = 0;
    while (child) {
        GtkWidget *img = gtk_button_get_child(GTK_BUTTON(child));
        if (GTK_IS_IMAGE(img)) {
            ncs_stock_icon_apply(GTK_IMAGE(img), i < stars ? "tabler:star" : "tabler:star-off",
                                 NULL, i < stars ? "starred-symbolic" : "non-starred-symbolic");
        }
        child = gtk_widget_get_next_sibling(child);
        i++;
    }
}

static void on_priority_star_clicked(GtkButton *btn, gpointer user_data) {
    GroupEditCtx *ctx = user_data;
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g) {
        return;
    }
    int star = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "star-index")); /* 1..5 */
    int cur = order_to_stars(g->order);
    int next = (cur == star) ? star - 1 : star; /* click again to step down */
    g->order = stars_to_order(next);
    ncs_groups_sort_by_order(&ctx->app->groups);
    app_persist_all(ctx->app);
    GtkWidget *box = gtk_widget_get_parent(GTK_WIDGET(btn));
    refresh_priority_stars(box, next);
    ui_sidebar_reload(ctx->app);
    ui_connections_reload_items(ctx->app);
}

static GtkWidget *make_priority_stars(GroupEditCtx *ctx, int stars) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(box, _("Priority (more stars = higher; click to change)"));
    for (int i = 1; i <= 5; i++) {
        GtkWidget *btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "flat");
        gtk_widget_add_css_class(btn, "ncs-star-btn");
        GtkWidget *img = gtk_image_new();
        gtk_image_set_pixel_size(GTK_IMAGE(img), 18);
        ncs_stock_icon_apply(GTK_IMAGE(img), i <= stars ? "tabler:star" : "tabler:star-off", NULL,
                             i <= stars ? "starred-symbolic" : "non-starred-symbolic");
        gtk_button_set_child(GTK_BUTTON(btn), img);
        g_object_set_data(G_OBJECT(btn), "star-index", GINT_TO_POINTER(i));
        g_signal_connect(btn, "clicked", G_CALLBACK(on_priority_star_clicked), ctx);
        gtk_box_append(GTK_BOX(box), btn);
    }
    return box;
}

typedef struct {
    AppState *app;
    char *group_id;
    GtkWidget *swatch;
} ColorPickCtx;

static void color_pick_ctx_free(gpointer p) {
    ColorPickCtx *c = p;
    if (!c) {
        return;
    }
    g_free(c->group_id);
    g_free(c);
}

/* Prefer toolkit ColorChooser (HSV triangle + RGB/HSV/hex). GtkColorDialog’s
 * portal path is often eyedropper-only and lacks a mixer. */
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void apply_picked_group_color(ColorPickCtx *c, const GdkRGBA *rgba) {
    NcsGroup *g = ncs_groups_find(&c->app->groups, c->group_id);
    if (!g || !rgba) {
        return;
    }
    char *hex = g_strdup_printf("#%02X%02X%02X", (int)(rgba->red * 255.0 + 0.5),
                                (int)(rgba->green * 255.0 + 0.5),
                                (int)(rgba->blue * 255.0 + 0.5));
    g_free(g->color);
    g->color = ncs_group_normalize_color(hex);
    g_free(hex);
    app_persist_all(c->app);
    ui_sidebar_reload(c->app);
    ui_connections_reload(c->app);
    app_show_status(c->app, _("Group color updated"));
}

static void on_group_color_response(GtkDialog *dialog, int response, gpointer user_data) {
    ColorPickCtx *c = user_data;
    if (response == GTK_RESPONSE_OK) {
        GdkRGBA rgba;
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(dialog), &rgba);
        apply_picked_group_color(c, &rgba);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
    color_pick_ctx_free(c);
}

static void on_group_color_clicked(GtkButton *btn, gpointer user_data) {
    GroupEditCtx *ctx = user_data;
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g) {
        return;
    }
    ColorPickCtx *c = g_new0(ColorPickCtx, 1);
    c->app = ctx->app;
    c->group_id = g_strdup(ctx->group_id);
    c->swatch = GTK_WIDGET(btn);

    GtkWidget *dialog = gtk_color_chooser_dialog_new(_("Group color"), ctx->app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(dialog), FALSE);

    GdkRGBA initial = {.red = 0.25, .green = 0.55, .blue = 0.85, .alpha = 1.0};
    if (g->color) {
        gdk_rgba_parse(&initial, g->color);
    }
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(dialog), &initial);
    g_signal_connect(dialog, "response", G_CALLBACK(on_group_color_response), c);
    gtk_window_present(GTK_WINDOW(dialog));
}
G_GNUC_END_IGNORE_DEPRECATIONS

typedef struct {
    AppState *app;
    char *group_id;
    GtkWidget *popover;
} ColorMenuState;

static void color_menu_state_free(gpointer p) {
    ColorMenuState *st = p;
    if (!st) {
        return;
    }
    g_free(st->group_id);
    g_free(st);
}

static void on_swatch_clear_action(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    ColorMenuState *st = user_data;
    NcsGroup *g = ncs_groups_find(&st->app->groups, st->group_id);
    if (g) {
        g_clear_pointer(&g->color, g_free);
        app_persist_all(st->app);
        ui_sidebar_reload(st->app);
        ui_connections_reload(st->app);
    }
    if (st->popover) {
        gtk_popover_popdown(GTK_POPOVER(st->popover));
    }
}

static void on_swatch_popover_closed(GtkPopover *popover, gpointer user_data) {
    (void)user_data;
    GtkWidget *w = GTK_WIDGET(popover);
    GtkWidget *parent = gtk_widget_get_parent(w);
    if (parent) {
        gtk_widget_unparent(w);
    }
}

static void on_group_color_rmb(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                               gpointer user_data) {
    (void)n_press;
    (void)x;
    (void)y;
    if (gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)) != GDK_BUTTON_SECONDARY) {
        return;
    }
    GroupEditCtx *ctx = user_data;
    GtkWidget *swatch = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g || !swatch) {
        return;
    }

    ColorMenuState *st = g_new0(ColorMenuState, 1);
    st->app = ctx->app;
    st->group_id = g_strdup(ctx->group_id);

    GSimpleActionGroup *actions = g_simple_action_group_new();
    GActionEntry entries[] = {
        {"clear", on_swatch_clear_action, NULL, NULL, NULL, {0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(actions), entries, G_N_ELEMENTS(entries), st);
    GSimpleAction *clear_a =
        G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(actions), "clear"));
    if (clear_a) {
        g_simple_action_set_enabled(clear_a, g->color && *g->color);
    }

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(box, "ncs-ctx-menu");
    GtkWidget *clear_btn =
        ui_ctx_menu_row(_("Clear"), "tabler:eraser", NULL, "swatch.clear", NULL);
    if (!(g->color && *g->color)) {
        gtk_widget_set_sensitive(clear_btn, FALSE);
    }
    gtk_box_append(GTK_BOX(box), clear_btn);

    GtkWidget *popover = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(popover), box);
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "swatch-state", st, color_menu_state_free);
    g_object_set_data_full(G_OBJECT(popover), "swatch-actions", actions, g_object_unref);

    gtk_widget_insert_action_group(popover, "swatch", G_ACTION_GROUP(actions));
    GtkWidget *bar = ui_find_group_bar(ctx->app);
    GtkWidget *parent = bar ? bar : GTK_WIDGET(ctx->app->window);
    gtk_widget_set_parent(popover, parent);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
    g_signal_connect(popover, "closed", G_CALLBACK(on_swatch_popover_closed), NULL);
    {
        graphene_point_t local = GRAPHENE_POINT_INIT(14.f, 14.f);
        graphene_point_t in_parent;
        GdkRectangle rect = {0, 0, 1, 1};
        if (gtk_widget_compute_point(swatch, parent, &local, &in_parent)) {
            rect.x = (int)in_parent.x;
            rect.y = (int)in_parent.y;
        }
        gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    }
    gtk_popover_popup(GTK_POPOVER(popover));
}

static void on_group_delete(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GroupEditCtx *ctx = user_data;
    AppState *app = ctx->app;
    char *gid = g_strdup(ctx->group_id);
    ncs_groups_remove(&app->groups, gid);
    g_free(gid);
    g_free(app->selected_group_id);
    app->selected_group_id = g_strdup("wireless");
    app_persist_all(app);
    ui_sidebar_reload(app);
    ui_connections_reload(app);
    app_show_status(app, _("Group deleted"));
}

static void on_group_icon_clicked(GtkButton *btn, gpointer user_data) {
    ui_group_icon_picker_open(GTK_WIDGET(btn), user_data);
}

void ui_group_editor_reload(AppState *app) {
    GtkWidget *bar = ui_find_group_bar(app);
    if (!bar) {
        return;
    }
    ui_clear_stock_icon_popover(bar);
    ui_clear_box_children(bar);
    g_object_set_data(G_OBJECT(app->connections_page), "group-name-entry", NULL);

    const char *sel = app->selected_group_id;
    NcsGroup *g = sel ? ncs_groups_find(&app->groups, sel) : NULL;
    if (!g) {
        gtk_widget_set_visible(bar, FALSE);
        return;
    }
    gtk_widget_set_visible(bar, TRUE);

    GroupEditCtx *ctx = g_new0(GroupEditCtx, 1);
    ctx->app = app;
    ctx->group_id = g_strdup(g->id);
    g_object_set_data_full(G_OBJECT(bar), "edit-ctx", ctx, ui_group_edit_ctx_free);

    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(top, 12);
    gtk_widget_set_margin_end(top, 8);
    gtk_widget_set_margin_top(top, 8);
    gtk_widget_set_margin_bottom(top, 8);
    gtk_widget_add_css_class(top, "ncs-group-edit");

    GtkWidget *icon_btn = gtk_button_new();
    gtk_widget_add_css_class(icon_btn, "ncs-group-icon-btn");
    gtk_widget_add_css_class(icon_btn, "flat");
    gtk_widget_set_tooltip_text(icon_btn, _("Change icon"));
    GtkWidget *preview = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(preview), 36);
    ncs_stock_icon_apply(GTK_IMAGE(preview), g->icon_name, g->icon_path, "folder-symbolic");
    gtk_button_set_child(GTK_BUTTON(icon_btn), preview);
    g_object_set_data(G_OBJECT(bar), "icon-preview", preview);
    g_signal_connect(icon_btn, "clicked", G_CALLBACK(on_group_icon_clicked), ctx);
    gtk_box_append(GTK_BOX(top), icon_btn);

    GtkWidget *color_btn = gtk_button_new();
    gtk_widget_add_css_class(color_btn, "ncs-color-swatch");
    gtk_widget_add_css_class(color_btn, "flat");
    ui_ensure_swatch_base_css();
    gtk_widget_set_size_request(color_btn, 32, 32);
    gtk_widget_set_halign(color_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(color_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(color_btn, FALSE);
    gtk_widget_set_vexpand(color_btn, FALSE);
    gtk_widget_set_tooltip_text(color_btn, _("Group color (right-click to clear)"));
    if (g->color && *g->color) {
        ui_apply_group_color_class(color_btn, g->color);
    } else {
        GtkWidget *empty = gtk_image_new();
        gtk_image_set_pixel_size(GTK_IMAGE(empty), 16);
        ncs_stock_icon_apply(GTK_IMAGE(empty), "tabler:color-swatch", NULL, "color-select-symbolic");
        gtk_button_set_child(GTK_BUTTON(color_btn), empty);
    }
    g_signal_connect(color_btn, "clicked", G_CALLBACK(on_group_color_clicked), ctx);
    {
        GtkGesture *rmb = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rmb), GDK_BUTTON_SECONDARY);
        g_signal_connect(rmb, "pressed", G_CALLBACK(on_group_color_rmb), ctx);
        gtk_widget_add_controller(color_btn, GTK_EVENT_CONTROLLER(rmb));
    }
    gtk_box_append(GTK_BOX(top), color_btn);

    GtkWidget *mid = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(mid, TRUE);

    GtkWidget *name = gtk_editable_label_new(g->name ? g->name : "");
    gtk_widget_add_css_class(name, "ncs-group-name-label");
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_tooltip_text(name, _("Click to rename"));
    g_object_set_data_full(G_OBJECT(name), "group-id", g_strdup(g->id), g_free);
    g_object_set_data(G_OBJECT(app->connections_page), "group-name-entry", name);
    g_signal_connect(name, "notify::editing", G_CALLBACK(on_group_name_notify_editing), app);
    gtk_box_append(GTK_BOX(mid), name);

    GtkWidget *meta = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    char *members = g_strdup_printf(ngettext("%u member", "%u members", g->members->len),
                                    g->members->len);
    GtkWidget *mem = gtk_label_new(members);
    gtk_widget_add_css_class(mem, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(mem), 0);
    g_free(members);
    gtk_box_append(GTK_BOX(meta), mem);

    GtkWidget *prio_lab = gtk_label_new(_("Priority"));
    gtk_widget_add_css_class(prio_lab, "ncs-muted");
    gtk_box_append(GTK_BOX(meta), prio_lab);
    gtk_box_append(GTK_BOX(meta), make_priority_stars(ctx, order_to_stars(g->order)));

    gtk_box_append(GTK_BOX(mid), meta);
    gtk_box_append(GTK_BOX(top), mid);

    GtkWidget *del = gtk_button_new_from_icon_name("user-trash-symbolic");
    gtk_widget_add_css_class(del, "flat");
    gtk_widget_set_tooltip_text(del, _("Delete group"));
    gtk_widget_set_valign(del, GTK_ALIGN_CENTER);
    g_signal_connect(del, "clicked", G_CALLBACK(on_group_delete), ctx);
    gtk_box_append(GTK_BOX(top), del);

    gtk_box_append(GTK_BOX(bar), top);
}
