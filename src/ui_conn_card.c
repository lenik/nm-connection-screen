/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_conn_card.h"
#include "ui_connections_private.h"
#include "bridge_util.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <string.h>

#define NCS_TOUCH_TAP_SLOP_PX 14.0

static void card_ctx_free(gpointer p, GClosure *closure) {
    (void)closure;
    CardCtx *ctx = p;
    if (!ctx) {
        return;
    }
    g_free(ctx->uuid);
    g_free(ctx->id);
    g_free(ctx->type);
    g_free(ctx->ssid);
    g_free(ctx);
}

static void card_ctx_destroy(gpointer p) {
    card_ctx_free(p, NULL);
}

static CardCtx *card_ctx_new(AppState *app, const NcsConnInfo *info, guint uses) {
    CardCtx *ctx = g_new0(CardCtx, 1);
    ctx->app = app;
    ctx->uuid = g_strdup(info->uuid);
    ctx->id = g_strdup(info->id);
    ctx->type = g_strdup(info->type);
    ctx->state = info->state;
    ctx->uses = uses;
    ctx->autoconnect = info->autoconnect;
    ctx->available = info->available;
    ctx->ssid = g_strdup(info->ssid);
    return ctx;
}

/* Tabler wifi-0/1/2/wifi map nearby radio strength. */
static const char *wifi_icon_for_strength(gboolean available, guint8 strength) {
    (void)strength;
    if (!available) {
        return "tabler:wifi-off";
    }
    if (strength < 25) {
        return "tabler:wifi-0";
    }
    if (strength < 50) {
        return "tabler:wifi-1";
    }
    if (strength < 75) {
        return "tabler:wifi-2";
    }
    return "tabler:wifi";
}

void ui_set_card_icon(GtkImage *image, AppState *app, const NcsConnInfo *info) {
    const NcsIconEntry *entry = ncs_icons_get(&app->icons, info->uuid);
    if (entry && entry->path && *entry->path && g_file_test(entry->path, G_FILE_TEST_IS_REGULAR)) {
        ncs_stock_icon_apply(image, NULL, entry->path, ncs_default_icon_for_type(info->type));
        return;
    }
    const char *name = (entry && entry->icon_name) ? entry->icon_name : NULL;
    if (!name) {
        name = ui_conn_is_wifi(info) ? wifi_icon_for_strength(info->available, info->strength)
                                  : ncs_default_icon_for_type(info->type);
    }
    if (name && g_str_has_prefix(name, "tabler:")) {
        ncs_stock_icon_apply(image, name, NULL, ncs_default_icon_for_type(info->type));
        return;
    }
    gtk_image_set_from_icon_name(image, name);
}

void ui_card_activate(CardCtx *ctx) {
    AppState *app = ctx->app;
    char *name = ui_safe_conn_name(ctx->id);
    if (ctx->state == NCS_CONN_STATE_ACTIVATED || ctx->state == NCS_CONN_STATE_ACTIVATING) {
        /* ASCII "..." keeps gettext/msgfmt encoding simple across locales. */
        char *msg = g_strdup_printf(_("Disconnecting %s..."), name);
        app_show_status(app, msg);
        app_log_line(app, msg);
        g_free(msg);
        ncs_nm_backend_deactivate(app->nm, ctx->uuid);
    } else {
        char *msg = g_strdup_printf(_("Connecting to %s..."), name);
        app_show_status(app, msg);
        app_log_line(app, msg);
        g_free(msg);
        ncs_nm_backend_activate(app->nm, ctx->uuid);
    }
    g_free(name);
}

static gboolean is_touch_gesture(GtkGesture *gesture) {
    GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(gesture));
    if (!ev) {
        return FALSE;
    }
    GdkEventType et = gdk_event_get_event_type(ev);
    if (et == GDK_TOUCH_BEGIN || et == GDK_TOUCH_UPDATE || et == GDK_TOUCH_END ||
        et == GDK_TOUCH_CANCEL) {
        return TRUE;
    }
    /* X11/some compositors turn finger taps into mouse clicks. */
    if (gdk_event_get_pointer_emulated(ev)) {
        return TRUE;
    }
    GdkDevice *dev = gdk_event_get_device(ev);
    if (dev && gdk_device_get_source(dev) == GDK_SOURCE_TOUCHSCREEN) {
        return TRUE;
    }
    return FALSE;
}

static void clear_selection_visuals(AppState *app) {
    GtkWidget *board = ui_find_icon_board(app);
    if (board && GTK_IS_FLOW_BOX(board)) {
        for (GtkWidget *child = gtk_widget_get_first_child(board); child;
             child = gtk_widget_get_next_sibling(child)) {
            GtkWidget *tile = gtk_widget_get_first_child(child);
            if (tile) {
                gtk_widget_remove_css_class(tile, "ncs-desktop-selected");
            }
            gtk_widget_remove_css_class(child, "ncs-desktop-selected");
        }
    }
    GtkWidget *list_box = ui_find_list_box(app);
    if (list_box) {
        for (GtkWidget *c = gtk_widget_get_first_child(list_box); c;
             c = gtk_widget_get_next_sibling(c)) {
            gtk_widget_remove_css_class(c, "ncs-desktop-selected");
        }
    }
}

void ui_card_select(CardCtx *ctx, GtkWidget *widget) {
    AppState *app = ctx->app;
    clear_selection_visuals(app);
    g_free(app->selected_uuid);
    app->selected_uuid = g_strdup(ctx->uuid);
    if (widget) {
        gtk_widget_add_css_class(widget, "ncs-desktop-selected");
    }
    NcsConnInfo info = {
        .uuid = ctx->uuid,
        .id = ctx->id,
        .type = ctx->type,
        .ssid = ctx->ssid,
        .state = ctx->state,
        .autoconnect = ctx->autoconnect,
    };
    ui_inspector_update(app, &info);
    app_show_conn_log(app, ctx->uuid);
    if (!ncs_nm_backend_pending_uuid(app->nm) && ctx->id && *ctx->id) {
        char *msg = g_strdup_printf(_("Selected: %s"), ctx->id);
        app_show_status(app, msg);
        g_free(msg);
    }
}

static void on_primary_pressed(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                               gpointer user_data) {
    CardCtx *ctx = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    gboolean touch = is_touch_gesture(GTK_GESTURE(gesture));

    ctx->press_x = x;
    ctx->press_y = y;
    ctx->touch_moved = FALSE;

    /* Mouse: click selects, double-click connects. */
    if (!touch) {
        ctx->touch_armed = FALSE;
        if (n_press == 1) {
            ui_card_select(ctx, widget);
        } else if (n_press == 2) {
            ui_card_activate(ctx);
        }
        return;
    }

    /* Touch: arm a possible tap; connect only on release if not a scroll/pan. */
    if (n_press == 1) {
        ctx->touch_armed = TRUE;
        ui_card_select(ctx, widget);
    }
}

static void on_primary_released(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                                gpointer user_data) {
    (void)gesture;
    (void)n_press;
    CardCtx *ctx = user_data;
    if (!ctx->touch_armed) {
        return;
    }
    ctx->touch_armed = FALSE;
    if (ctx->touch_moved) {
        return; /* finger dragged — treat as scroll, do not connect */
    }
    double dx = x - ctx->press_x;
    double dy = y - ctx->press_y;
    if ((dx * dx + dy * dy) > (NCS_TOUCH_TAP_SLOP_PX * NCS_TOUCH_TAP_SLOP_PX)) {
        return;
    }
    ui_card_activate(ctx);
}

static void on_primary_cancel(GtkGesture *gesture, GdkEventSequence *sequence, gpointer user_data) {
    (void)gesture;
    (void)sequence;
    CardCtx *ctx = user_data;
    ctx->touch_armed = FALSE;
    ctx->touch_moved = FALSE;
}

static void on_touch_drag_begin(GtkGestureDrag *drag, gdouble x, gdouble y, gpointer user_data) {
    (void)drag;
    (void)x;
    (void)y;
    CardCtx *ctx = user_data;
    ctx->touch_moved = FALSE;
}

static void on_touch_drag_update(GtkGestureDrag *drag, gdouble x, gdouble y, gpointer user_data) {
    (void)x;
    (void)y;
    CardCtx *ctx = user_data;
    double ox = 0, oy = 0;
    if (!gtk_gesture_drag_get_offset(drag, &ox, &oy)) {
        return;
    }
    if ((ox * ox + oy * oy) > (NCS_TOUCH_TAP_SLOP_PX * NCS_TOUCH_TAP_SLOP_PX)) {
        ctx->touch_moved = TRUE;
        ctx->touch_armed = FALSE; /* cancel pending connect; this is a scroll */
    }
}

static void on_long_press(GtkGestureLongPress *gesture, gdouble x, gdouble y, gpointer user_data) {
    CardCtx *ctx = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    /* Long-press replaces tap→connect; show the same menu as RMB. */
    ctx->touch_armed = FALSE;
    ctx->touch_moved = TRUE;
    ui_card_select(ctx, widget);
    ui_conn_menu_popup(ctx, widget, x, y);
}

static void install_primary_gestures(GtkWidget *widget, CardCtx *ctx) {
    /* One ctx owned by the widget; shared by click + drag + long-press. */
    g_object_set_data_full(G_OBJECT(widget), "ncs-card-ctx", ctx, card_ctx_destroy);

    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    /* Non-exclusive so a finger drag can still scroll the parent scrolled window. */
    gtk_gesture_single_set_exclusive(GTK_GESTURE_SINGLE(click), FALSE);
    g_signal_connect(click, "pressed", G_CALLBACK(on_primary_pressed), ctx);
    g_signal_connect(click, "released", G_CALLBACK(on_primary_released), ctx);
    g_signal_connect(click, "cancel", G_CALLBACK(on_primary_cancel), ctx);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(click));

    GtkGesture *drag = gtk_gesture_drag_new();
    gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(drag), TRUE);
    gtk_gesture_single_set_exclusive(GTK_GESTURE_SINGLE(drag), FALSE);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(drag), GTK_PHASE_CAPTURE);
    g_signal_connect(drag, "drag-begin", G_CALLBACK(on_touch_drag_begin), ctx);
    g_signal_connect(drag, "drag-update", G_CALLBACK(on_touch_drag_update), ctx);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(drag));

    /* Explicit long-press → context menu. OS may also synthesize RMB; both OK. */
    GtkGesture *long_press = gtk_gesture_long_press_new();
    gtk_gesture_long_press_set_delay_factor(GTK_GESTURE_LONG_PRESS(long_press), 1.0);
    g_signal_connect(long_press, "pressed", G_CALLBACK(on_long_press), ctx);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(long_press));
}

static void on_icon_enter(GtkEventControllerMotion *c, gdouble x, gdouble y, gpointer data) {
    (void)c;
    (void)x;
    (void)y;
    gtk_widget_add_css_class(GTK_WIDGET(data), "ncs-desktop-hover");
}

static void on_icon_leave(GtkEventControllerMotion *c, gpointer data) {
    (void)c;
    gtk_widget_remove_css_class(GTK_WIDGET(data), "ncs-desktop-hover");
}

static GtkWidget *make_autoconnect_badge(int pixel) {
    /* Small Tabler refresh — “will reconnect / autoconnect”. */
    GtkWidget *badge = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(badge), pixel);
    ncs_stock_icon_apply(GTK_IMAGE(badge), "tabler:refresh", NULL, "view-refresh-symbolic");
    gtk_widget_add_css_class(badge, "ncs-auto-badge");
    gtk_widget_set_tooltip_text(badge, _("Autoconnect"));
    return badge;
}

static GtkWidget *make_favorite_badge(int pixel) {
    GtkWidget *star = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(star), pixel);
    ncs_stock_icon_apply(GTK_IMAGE(star), "tabler:star", NULL, "starred-symbolic");
    gtk_widget_add_css_class(star, "ncs-fav-badge");
    gtk_widget_set_tooltip_text(star, _("Favorite"));
    return star;
}

/* All badges share one top-right strip (side by side). */
GtkWidget *ui_make_icon_with_badges(GtkWidget *icon, gboolean autoconnect, gboolean favorite,
                                    int badge_px) {
    if (!autoconnect && !favorite) {
        return icon;
    }
    GtkWidget *overlay = gtk_overlay_new();
    gtk_widget_set_halign(overlay, GTK_ALIGN_CENTER);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), icon);

    GtkWidget *strip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(strip, "ncs-badge-strip");
    gtk_widget_set_halign(strip, GTK_ALIGN_END);
    gtk_widget_set_valign(strip, GTK_ALIGN_START);
    if (favorite) {
        gtk_box_append(GTK_BOX(strip), make_favorite_badge(badge_px));
    }
    if (autoconnect) {
        gtk_box_append(GTK_BOX(strip), make_autoconnect_badge(badge_px));
    }
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), strip);
    return overlay;
}

static void on_icon_secondary(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                              gpointer user_data) {
    if (n_press != 1) {
        return;
    }
    CardCtx *ctx = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    ui_conn_menu_popup(ctx, widget, x, y);
}

void ui_conn_install_gestures(GtkWidget *widget, AppState *app,
                              const NcsConnInfo *info, guint uses) {
    install_primary_gestures(widget, card_ctx_new(app, info, uses));

    CardCtx *ctx2 = card_ctx_new(app, info, uses);
    GtkGesture *secondary = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(secondary), GDK_BUTTON_SECONDARY);
    g_signal_connect_data(secondary, "pressed", G_CALLBACK(on_icon_secondary), ctx2, card_ctx_free,
                          0);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(secondary));
}

GtkWidget *ui_conn_icon_tile(AppState *app, const NcsConnInfo *info, guint uses) {
    GtkWidget *tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(tile, "ncs-desktop-icon");
    gtk_widget_set_halign(tile, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(tile, GTK_ALIGN_START);
    gtk_widget_set_hexpand(tile, FALSE);
    gtk_widget_set_vexpand(tile, FALSE);
    if (info->state == NCS_CONN_STATE_ACTIVATED) {
        gtk_widget_add_css_class(tile, "ncs-state-connected");
    } else if (info->state == NCS_CONN_STATE_ACTIVATING ||
               info->state == NCS_CONN_STATE_DEACTIVATING) {
        gtk_widget_add_css_class(tile, "ncs-state-activating");
    } else {
        gtk_widget_add_css_class(tile, "ncs-state-disconnected");
    }
    ui_apply_conn_dim_classes(tile, app, info);
    ui_apply_conn_group_color(tile, app, info);
    if (app->selected_uuid && info->uuid && strcmp(app->selected_uuid, info->uuid) == 0) {
        gtk_widget_add_css_class(tile, "ncs-desktop-selected");
    }
    double zoom = app_icon_zoom(app);
    int cell_w = (int)(120.0 * zoom + 0.5);
    int glyph_px = (int)(48.0 * zoom + 0.5);
    int badge_px = (int)(12.0 * zoom + 0.5);
    int title_chars = (int)(12.0 * zoom + 0.5);
    int detail_chars = (int)(14.0 * zoom + 0.5);
    if (cell_w < 72) {
        cell_w = 72;
    }
    if (glyph_px < 24) {
        glyph_px = 24;
    }
    if (badge_px < 8) {
        badge_px = 8;
    }
    if (title_chars < 8) {
        title_chars = 8;
    }
    if (detail_chars < 10) {
        detail_chars = 10;
    }
    gtk_widget_set_size_request(tile, cell_w, -1);

    GtkWidget *icon = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(icon), glyph_px);
    gtk_widget_add_css_class(icon, "ncs-desktop-glyph");
    ui_set_card_icon(GTK_IMAGE(icon), app, info);
    gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);

    gboolean favorite = ncs_prefs_is_favorite(&app->prefs, info->uuid);
    GtkWidget *glyph = ui_make_icon_with_badges(icon, info->autoconnect, favorite, badge_px);
    gtk_box_append(GTK_BOX(tile), glyph);

    GtkWidget *title = gtk_label_new(info->id);
    gtk_widget_add_css_class(title, "ncs-desktop-label");
    gtk_label_set_justify(GTK_LABEL(title), GTK_JUSTIFY_CENTER);
    gtk_label_set_wrap(GTK_LABEL(title), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(title), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(title), title_chars);
    gtk_label_set_lines(GTK_LABEL(title), 2);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(tile), title);
    if (info->detail && *info->detail) {
        GtkWidget *detail = gtk_label_new(info->detail);
        gtk_widget_add_css_class(detail, "ncs-muted");
        gtk_label_set_justify(GTK_LABEL(detail), GTK_JUSTIFY_CENTER);
        gtk_label_set_wrap(GTK_LABEL(detail), TRUE);
        gtk_label_set_wrap_mode(GTK_LABEL(detail), PANGO_WRAP_WORD_CHAR);
        gtk_label_set_max_width_chars(GTK_LABEL(detail), detail_chars);
        gtk_label_set_lines(GTK_LABEL(detail), 2);
        gtk_label_set_ellipsize(GTK_LABEL(detail), PANGO_ELLIPSIZE_END);
        gtk_box_append(GTK_BOX(tile), detail);
        char *tip = NULL;
        if (info->iface) {
            tip = ncs_bridge_describe(info->iface);
        }
        gtk_widget_set_tooltip_text(tile, tip && *tip ? tip : info->detail);
        g_free(tip);
    }
    (void)uses;

    ui_conn_install_gestures(tile, app, info, uses);

    GtkEventController *motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "enter", G_CALLBACK(on_icon_enter), tile);
    g_signal_connect(motion, "leave", G_CALLBACK(on_icon_leave), tile);
    gtk_widget_add_controller(tile, motion);

    return tile;
}
