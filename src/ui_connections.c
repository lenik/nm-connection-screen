/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "commons.h"
#include "config.h"
#include "label_print.h"
#include "qr_util.h"

#include <bas/locale/i18n.h>

#include <string.h>

typedef struct {
    AppState *app;
    char *uuid;
    char *id;
    char *type;
    NcsConnState state;
    guint uses;
    gboolean autoconnect;
    gboolean available;
    char *ssid;
    /* Touch tap vs scroll: connect only on release if finger barely moved. */
    double press_x;
    double press_y;
    gboolean touch_armed;
    gboolean touch_moved;
} CardCtx;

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

static GtkWidget *find_icon_board(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "icon-board"));
}

static GtkWidget *find_list_box(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "list-box"));
}

static GtkWidget *find_view_stack(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "view-stack"));
}

static GtkWidget *find_sort_header(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "sort-header"));
}

static gboolean is_historical(const NcsConnInfo *info) {
    /* Out-of-range Wi-Fi (and unavailable wired) live in History. */
    return !info->available;
}

/* Recently used even if currently out of range — keep in Wireless / All. */
static gboolean is_recently_used(AppState *app, const NcsConnInfo *info) {
    if (!info) {
        return FALSE;
    }
    if (ncs_history_last_used(&app->history, info->uuid) > 0) {
        return TRUE;
    }
    if (info->last_nm_ts == 0) {
        return FALSE;
    }
    guint64 now = ncs_now_unix();
    /* Keep profiles used within the last year. */
    return info->last_nm_ts + (guint64)365 * 86400 >= now;
}

static gboolean conn_matches_filter(AppState *app, const NcsConnInfo *info) {
    const char *sel = app->selected_group_id ? app->selected_group_id : "all";

    if (strcmp(sel, "history") == 0) {
        return is_historical(info);
    }

    /* Hide never-used out-of-range items; keep recently used for one-tap reconnect. */
    if (is_historical(info) && !is_recently_used(app, info)) {
        return FALSE;
    }

    if (strcmp(sel, "all") == 0) {
        return TRUE;
    }
    if (strcmp(sel, "frequent") == 0) {
        return ncs_history_is_frequent(&app->history, info->uuid, app->prefs.frequent_days,
                                       app->prefs.frequent_min_count, ncs_now_unix());
    }
    if (strcmp(sel, "ungrouped") == 0) {
        return !ncs_groups_is_assigned(&app->groups, info->uuid);
    }
    if (strcmp(sel, "wireless") == 0 || strcmp(sel, "wired") == 0 || strcmp(sel, "vpn") == 0 ||
        strcmp(sel, "bluetooth") == 0 || strcmp(sel, "other") == 0) {
        return ncs_conn_type_matches_group(info->type, sel);
    }
    NcsGroup *group = ncs_groups_find(&app->groups, sel);
    return group && ncs_group_has_member(group, info->uuid);
}

static void set_card_icon(GtkImage *image, AppState *app, const NcsConnInfo *info) {
    const NcsIconEntry *entry = ncs_icons_get(&app->icons, info->uuid);
    if (entry && entry->path && g_file_test(entry->path, G_FILE_TEST_IS_REGULAR)) {
        gtk_image_set_from_file(image, entry->path);
        return;
    }
    const char *name = (entry && entry->icon_name) ? entry->icon_name
                                                   : ncs_default_icon_for_type(info->type);
    gtk_image_set_from_icon_name(image, name);
}

static char *safe_conn_name(const char *id) {
    if (!id || !*id) {
        return g_strdup(_("connection"));
    }
    return g_utf8_make_valid(id, -1);
}

static void on_activate_ctx(CardCtx *ctx) {
    AppState *app = ctx->app;
    char *name = safe_conn_name(ctx->id);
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
    GdkDevice *dev = gdk_event_get_device(ev);
    if (!dev) {
        return FALSE;
    }
    return gdk_device_get_source(dev) == GDK_SOURCE_TOUCHSCREEN;
}

static void clear_selection_visuals(AppState *app) {
    GtkWidget *board = find_icon_board(app);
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
    GtkWidget *list_box = find_list_box(app);
    if (list_box) {
        for (GtkWidget *c = gtk_widget_get_first_child(list_box); c;
             c = gtk_widget_get_next_sibling(c)) {
            gtk_widget_remove_css_class(c, "ncs-desktop-selected");
        }
    }
}

static void select_connection_ctx(CardCtx *ctx, GtkWidget *widget) {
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
    if (!ncs_nm_backend_pending_uuid(app->nm) && ctx->id && *ctx->id) {
        char *msg = g_strdup_printf(_("Selected: %s"), ctx->id);
        app_show_status(app, msg);
        g_free(msg);
    }
}

static void show_conn_context_menu(CardCtx *ctx, GtkWidget *anchor, gdouble x, gdouble y);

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
            select_connection_ctx(ctx, widget);
        } else if (n_press == 2) {
            on_activate_ctx(ctx);
        }
        return;
    }

    /* Touch: arm a possible tap; connect only on release if not a scroll/pan. */
    if (n_press == 1) {
        ctx->touch_armed = TRUE;
        select_connection_ctx(ctx, widget);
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
    on_activate_ctx(ctx);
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

static void install_primary_gestures(GtkWidget *widget, CardCtx *ctx) {
    /* One ctx owned by the widget; shared by click + drag controllers. */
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

static char *format_last_used(guint64 ts, guint64 now) {
    if (ts == 0) {
        return g_strdup(_("never"));
    }
    if (now < ts) {
        return g_strdup(_("just now"));
    }
    guint64 ago = now - ts;
    if (ago < 60) {
        return g_strdup(_("just now"));
    }
    if (ago < 3600) {
        return g_strdup_printf(_("%llum ago"), (unsigned long long)(ago / 60));
    }
    if (ago < 86400) {
        return g_strdup_printf(_("%lluh ago"), (unsigned long long)(ago / 3600));
    }
    return g_strdup_printf(_("%llud ago"), (unsigned long long)(ago / 86400));
}

typedef struct {
    AppState *app;
    char *uuid;
    char *id;
    char *type;
    NcsConnState state;
    gboolean available;
    GtkWidget *popover;
} CtxMenuState;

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

static void menu_item_with_icon(GMenu *menu, const char *label, const char *action,
                                const char *icon_name) {
    GMenuItem *item = g_menu_item_new(label, action);
    if (icon_name) {
        GIcon *icon = g_themed_icon_new(icon_name);
        g_menu_item_set_icon(item, icon);
        g_object_unref(icon);
    }
    g_menu_append_item(menu, item);
    g_object_unref(item);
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
    on_activate_ctx(&tmp);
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

typedef struct {
    AppState *app;
    char *id;
} WifiQrUi;

static void wifi_qr_ui_free(WifiQrUi *ui) {
    if (!ui) {
        return;
    }
    g_free(ui->id);
    g_free(ui);
}

static gboolean on_qr_dialog_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                 GdkModifierType state, gpointer user_data) {
    (void)controller;
    (void)keycode;
    (void)state;
    if (keyval == GDK_KEY_Escape) {
        gtk_window_destroy(GTK_WINDOW(user_data));
        return TRUE;
    }
    return FALSE;
}

typedef struct {
    AppState *app;
    char *ssid;
    char *security;
    char *payload;
    GtkWidget *large_check;
} QrPrintCtx;

static void qr_print_ctx_free(gpointer p) {
    QrPrintCtx *ctx = p;
    if (!ctx) {
        return;
    }
    g_free(ctx->ssid);
    g_free(ctx->security);
    g_free(ctx->payload);
    g_free(ctx);
}

static void on_qr_print_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    QrPrintCtx *ctx = user_data;
    GError *error = NULL;
    gboolean large = TRUE;
    if (ctx->large_check) {
        large = gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->large_check));
    }
    if (!ncs_label_print_wifi_qr(ctx->ssid, ctx->security, ctx->payload, large, &error)) {
        char *msg = g_strdup_printf(_("Print failed: %s"),
                                    error ? error->message : _("unknown error"));
        app_show_status(ctx->app, msg);
        app_log_line(ctx->app, msg);
        g_free(msg);
        g_clear_error(&error);
        return;
    }
    /* Do not query paper width here — bidirectional ESC/POS status can stall USB. */
    app_show_status(ctx->app, large ? _("Printed large Wi-Fi QR label")
                                    : _("Printed small Wi-Fi QR label"));
    app_log_line(ctx->app, large ? _("Printed large Wi-Fi QR label")
                                 : _("Printed small Wi-Fi QR label"));
}

static void ui_wifi_qr_dialog_open(AppState *app, const char *conn_id, const char *payload,
                                   const char *ssid, const char *security_label) {
    GError *error = NULL;
    GdkTexture *tex = ncs_qr_texture_new(payload, 8, &error);
    if (!tex) {
        char *msg = g_strdup_printf(_("Could not create QR code: %s"),
                                    error ? error->message : _("unknown error"));
        app_show_status(app, msg);
        app_log_line(app, msg);
        g_free(msg);
        g_clear_error(&error);
        return;
    }

    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("Wi-Fi QR code"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 420, 520);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_top(box, 20);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 20);
    gtk_widget_set_margin_end(box, 20);

    GtkWidget *title = gtk_label_new(conn_id && *conn_id ? conn_id : (ssid ? ssid : _("Wi-Fi")));
    gtk_widget_add_css_class(title, "ncs-panel-title");
    gtk_label_set_wrap(GTK_LABEL(title), TRUE);
    gtk_box_append(GTK_BOX(box), title);

    GtkWidget *picture = gtk_picture_new_for_paintable(GDK_PAINTABLE(tex));
    gtk_picture_set_content_fit(GTK_PICTURE(picture), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_halign(picture, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(picture, 280, 280);
    gtk_widget_add_css_class(picture, "ncs-qr-image");
    gtk_box_append(GTK_BOX(box), picture);
    g_object_unref(tex);

    GtkWidget *desc = gtk_label_new(
        _("Scan this QR code with your phone to join the Wi-Fi network."));
    gtk_label_set_wrap(GTK_LABEL(desc), TRUE);
    gtk_label_set_xalign(GTK_LABEL(desc), 0);
    gtk_widget_add_css_class(desc, "ncs-muted");
    gtk_box_append(GTK_BOX(box), desc);

    if (ssid && *ssid) {
        char *ssid_line = g_strdup_printf(_("Network: %s"), ssid);
        GtkWidget *sl = gtk_label_new(ssid_line);
        gtk_label_set_xalign(GTK_LABEL(sl), 0);
        gtk_label_set_selectable(GTK_LABEL(sl), TRUE);
        gtk_box_append(GTK_BOX(box), sl);
        g_free(ssid_line);
    }
    if (security_label && *security_label) {
        char *sec_line = g_strdup_printf(_("Security: %s"), security_label);
        GtkWidget *secl = gtk_label_new(sec_line);
        gtk_label_set_xalign(GTK_LABEL(secl), 0);
        gtk_box_append(GTK_BOX(box), secl);
        g_free(sec_line);
    }

    GtkWidget *hint = gtk_label_new(_("Password is embedded in the QR code and not shown here."));
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0);
    gtk_widget_add_css_class(hint, "ncs-muted");
    gtk_box_append(GTK_BOX(box), hint);

    QrPrintCtx *pctx = g_new0(QrPrintCtx, 1);
    pctx->app = app;
    pctx->ssid = g_strdup(ssid);
    pctx->security = g_strdup(security_label);
    pctx->payload = g_strdup(payload);
    g_object_set_data_full(G_OBJECT(dialog), "qr-print", pctx, qr_print_ctx_free);

    GtkWidget *large_check = gtk_check_button_new_with_label(_("Large QR"));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(large_check), TRUE);
    gtk_widget_set_tooltip_text(large_check,
                                _("Checked: large QR with bigger text. Unchecked: small QR."));
    pctx->large_check = large_check;
    gtk_box_append(GTK_BOX(box), large_check);

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(actions, GTK_ALIGN_END);
    gtk_widget_set_valign(actions, GTK_ALIGN_END);
    gtk_widget_set_vexpand(actions, TRUE);

    char *printer = ncs_label_printer_find();
    GtkWidget *print_btn = gtk_button_new_with_label(_("Print label"));
    gtk_widget_set_tooltip_text(print_btn, _("Print QR sticker on the barcode label printer"));
    gtk_widget_set_sensitive(print_btn, printer != NULL);
    if (!printer) {
        gtk_widget_set_tooltip_text(print_btn, _("No ACLAS label printer configured in CUPS"));
    }
    g_free(printer);
    g_signal_connect(print_btn, "clicked", G_CALLBACK(on_qr_print_clicked), pctx);
    gtk_box_append(GTK_BOX(actions), print_btn);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(actions), close);
    gtk_box_append(GTK_BOX(box), actions);

    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_qr_dialog_key), dialog);
    gtk_widget_add_controller(dialog, keys);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void ui_wifi_qr_error_dialog(AppState *app, const char *conn_id, const char *message) {
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("Wi-Fi QR code"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 360, 200);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 20);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 20);
    gtk_widget_set_margin_end(box, 20);

    if (conn_id && *conn_id) {
        GtkWidget *title = gtk_label_new(conn_id);
        gtk_widget_add_css_class(title, "ncs-panel-title");
        gtk_label_set_wrap(GTK_LABEL(title), TRUE);
        gtk_box_append(GTK_BOX(box), title);
    }
    GtkWidget *body = gtk_label_new(message);
    gtk_label_set_wrap(GTK_LABEL(body), TRUE);
    gtk_label_set_xalign(GTK_LABEL(body), 0);
    gtk_box_append(GTK_BOX(box), body);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    gtk_widget_set_vexpand(close, TRUE);
    gtk_widget_set_valign(close, GTK_ALIGN_END);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(box), close);

    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_qr_dialog_key), dialog);
    gtk_widget_add_controller(dialog, keys);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void on_wifi_qr_ready(NcsNmBackend *backend, const char *payload, const char *ssid,
                             const char *security_label, const char *error, gpointer user_data) {
    (void)backend;
    WifiQrUi *ui = user_data;
    AppState *app = ui->app;
    if (error || !payload) {
        const char *raw = error ? error : "Could not build Wi-Fi QR code";
        char *msg = g_strdup_printf("%s", _(raw));
        app_show_status(app, msg);
        app_log_line(app, msg);
        ui_wifi_qr_error_dialog(app, ui->id, msg);
        g_free(msg);
        wifi_qr_ui_free(ui);
        return;
    }
    ui_wifi_qr_dialog_open(app, ui->id, payload, ssid, security_label);
    wifi_qr_ui_free(ui);
}

typedef struct {
    AppState *app;
    char *uuid;
    char *id;
} ShowQrIdle;

static void show_qr_idle_free(ShowQrIdle *job) {
    if (!job) {
        return;
    }
    g_free(job->uuid);
    g_free(job->id);
    g_free(job);
}

static gboolean show_qr_idle_cb(gpointer user_data) {
    ShowQrIdle *job = user_data;
    WifiQrUi *ui = g_new0(WifiQrUi, 1);
    ui->app = job->app;
    ui->id = g_strdup(job->id);
    app_show_status(job->app, _("Preparing Wi-Fi QR code…"));
    ncs_nm_backend_wifi_qr(job->app->nm, job->uuid, on_wifi_qr_ready, ui);
    show_qr_idle_free(job);
    return G_SOURCE_REMOVE;
}

static void on_ctx_action_show_qr(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    /* Copy then defer: PopoverMenu may tear down before sync NM work finishes. */
    ShowQrIdle *job = g_new0(ShowQrIdle, 1);
    job->app = st->app;
    job->uuid = g_strdup(st->uuid);
    job->id = g_strdup(st->id);
    popdown_ctx_popover(st);
    g_idle_add(show_qr_idle_cb, job);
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

typedef struct {
    AppState *app;
    char *uuid;
} NewGroupDialogCtx;

static void new_group_dialog_ctx_free(gpointer p, GClosure *c) {
    (void)c;
    NewGroupDialogCtx *d = p;
    if (!d) {
        return;
    }
    g_free(d->uuid);
    g_free(d);
}

static void on_new_group_apply(GtkButton *btn, gpointer user_data) {
    NewGroupDialogCtx *d = user_data;
    GtkWidget *entry = g_object_get_data(G_OBJECT(btn), "entry");
    const char *name = gtk_editable_get_text(GTK_EDITABLE(entry));
    if (!name || !*name || !d || !d->app) {
        return;
    }
    NcsGroup *g = ncs_groups_add(&d->app->groups, name);
    ncs_group_add_member(g, d->uuid);
    app_persist_all(d->app);
    ui_sidebar_reload(d->app);
    ui_connections_reload(d->app);
    app_show_status(d->app, _("Group created"));
}

static void open_new_group_dialog(AppState *app, const char *uuid) {
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("New group"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 360, 160);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 20);
    gtk_widget_set_margin_bottom(box, 20);
    gtk_widget_set_margin_start(box, 20);
    gtk_widget_set_margin_end(box, 20);

    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), _("Group name"));
    gtk_box_append(GTK_BOX(box), entry);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *cancel = gtk_button_new_with_label(_("Cancel"));
    GtkWidget *ok = gtk_button_new_with_label(_("Create & add"));
    g_object_set_data(G_OBJECT(ok), "entry", entry);
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    NewGroupDialogCtx *d = g_new0(NewGroupDialogCtx, 1);
    d->app = app;
    d->uuid = g_strdup(uuid);
    g_signal_connect_data(ok, "clicked", G_CALLBACK(on_new_group_apply), d, new_group_dialog_ctx_free,
                          0);
    g_signal_connect_swapped(ok, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(row), cancel);
    gtk_box_append(GTK_BOX(row), ok);
    gtk_box_append(GTK_BOX(box), row);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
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

static void begin_pick_connection_icon(AppState *app, const char *uuid) {
    IconPickCtx *ctx = g_new0(IconPickCtx, 1);
    ctx->app = app;
    ctx->uuid = g_strdup(uuid);
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Choose connection icon"));
    gtk_file_dialog_open(dialog, app->window, NULL, on_icon_file_chosen, ctx);
    g_object_unref(dialog);
}

static void on_ctx_action_set_icon(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    char *uuid = g_strdup(st->uuid);
    popdown_ctx_popover(st);
    begin_pick_connection_icon(app, uuid);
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

static void on_ctx_action_new_group(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    char *uuid = g_strdup(st->uuid);
    popdown_ctx_popover(st);
    open_new_group_dialog(app, uuid);
    g_free(uuid);
}

static gboolean ctx_popover_unparent_idle(gpointer data) {
    GtkWidget *popover = data;
    /* Drop actions only after activate has run (closed can fire first). */
    gtk_widget_insert_action_group(popover, "ctx", NULL);
    if (gtk_widget_get_parent(popover)) {
        gtk_widget_unparent(popover);
    }
    return G_SOURCE_REMOVE;
}

static void on_ctx_popover_closed(GtkPopover *popover, gpointer user_data) {
    (void)user_data;
    /* Do not clear "ctx" here — Show QR / Connect would become no-ops. */
    g_idle_add(ctx_popover_unparent_idle, GTK_WIDGET(popover));
}

static void show_conn_context_menu(CardCtx *ctx, GtkWidget *anchor, gdouble x, gdouble y) {
    select_connection_ctx(ctx, anchor);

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

    GMenu *menu = g_menu_new();
    GMenu *primary = g_menu_new();
    gboolean connected =
        ctx->state == NCS_CONN_STATE_ACTIVATED || ctx->state == NCS_CONN_STATE_ACTIVATING;
    const char *connect_label = _("Connect");
    if (connected) {
        connect_label = _("Disconnect");
    } else if (!ctx->available) {
        /* Saved profile, no current signal — activate without re-entering SSID. */
        connect_label = _("Connect anyway");
    }
    menu_item_with_icon(primary, connect_label, "ctx.connect",
                        connected ? "network-offline-symbolic"
                                  : "network-transmit-receive-symbolic");
    menu_item_with_icon(primary, _("Details…"), "ctx.details", "document-properties-symbolic");
    if (ncs_nm_backend_conn_is_wifi(ctx->app->nm, ctx->uuid) ||
        (ctx->type && (g_str_has_prefix(ctx->type, "802-11-wireless") ||
                       strcmp(ctx->type, "wifi") == 0))) {
        menu_item_with_icon(primary, _("Show QR code"), "ctx.show-qr", "phone-symbolic");
    }
    menu_item_with_icon(primary, _("Set icon…"), "ctx.set-icon", "document-edit-symbolic");
    menu_item_with_icon(primary, _("Reset icon"), "ctx.clear-icon", "edit-clear-symbolic");
    g_menu_append_section(menu, NULL, G_MENU_MODEL(primary));
    g_object_unref(primary);

    /* Native GMenu submenu — GtkPopoverMenu draws the disclosure arrow at the trailing edge. */
    GMenu *groups_menu = g_menu_new();
    AppState *app = ctx->app;
    if (app->groups.groups->len == 0) {
        menu_item_with_icon(groups_menu, _("No groups yet"), "ctx.noop", "folder-symbolic");
    } else {
        for (guint i = 0; i < app->groups.groups->len; i++) {
            NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
            gboolean in = ncs_group_has_member(g, ctx->uuid);
            GMenuItem *gi = g_menu_item_new(g->name, NULL);
            g_menu_item_set_action_and_target(gi, "ctx.toggle-group", "s", g->id);
            GIcon *gic =
                g_themed_icon_new(in ? "object-select-symbolic" : "list-add-symbolic");
            g_menu_item_set_icon(gi, gic);
            g_object_unref(gic);
            g_menu_append_item(groups_menu, gi);
            g_object_unref(gi);
        }
    }
    /* Same pattern as theme menu: append_submenu so nested popovers show a trailing ">". */
    {
        GMenuItem *groups_item = g_menu_item_new(_("Groups"), NULL);
        g_menu_item_set_submenu(groups_item, G_MENU_MODEL(groups_menu));
        GIcon *icon = g_themed_icon_new("folder-symbolic");
        g_menu_item_set_icon(groups_item, icon);
        g_object_unref(icon);
        g_menu_append_item(menu, groups_item);
        g_object_unref(groups_item);
    }
    g_object_unref(groups_menu);

    GMenu *create_sec = g_menu_new();
    menu_item_with_icon(create_sec, _("Add to new group…"), "ctx.new-group", "folder-new-symbolic");
    g_menu_append_section(menu, NULL, G_MENU_MODEL(create_sec));
    g_object_unref(create_sec);

    /* NESTED = cascading submenus beside the parent (not sliding/replacing). */
    GtkWidget *popover =
        gtk_popover_menu_new_from_model_full(G_MENU_MODEL(menu), GTK_POPOVER_MENU_NESTED);
    g_object_unref(menu);
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "ctx-state", st, ctx_menu_state_free);
    g_object_set_data_full(G_OBJECT(popover), "ctx-actions", actions, g_object_unref);

    /* Actions must live on the popover itself (GTK4 PopoverMenu lookup). */
    gtk_widget_insert_action_group(popover, "ctx", G_ACTION_GROUP(actions));
    gtk_widget_set_parent(popover, anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
    GdkRectangle rect = {(int)x, (int)y, 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    g_signal_connect(popover, "closed", G_CALLBACK(on_ctx_popover_closed), NULL);
    gtk_popover_popup(GTK_POPOVER(popover));
}

static void on_icon_secondary(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                              gpointer user_data) {
    if (n_press != 1) {
        return;
    }
    CardCtx *ctx = user_data;
    GtkWidget *widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    show_conn_context_menu(ctx, widget, x, y);
}

static GtkWidget *make_desktop_icon_fixed(AppState *app, const NcsConnInfo *info, guint uses) {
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
    if (!info->available) {
        gtk_widget_add_css_class(tile, "ncs-state-unavailable");
        gtk_widget_set_tooltip_text(tile, _("No signal — Connect anyway uses the saved profile"));
    }
    if (app->selected_uuid && info->uuid && strcmp(app->selected_uuid, info->uuid) == 0) {
        gtk_widget_add_css_class(tile, "ncs-desktop-selected");
    }
    gtk_widget_set_size_request(tile, 120, -1);

    GtkWidget *icon = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 48);
    gtk_widget_add_css_class(icon, "ncs-desktop-glyph");
    set_card_icon(GTK_IMAGE(icon), app, info);
    gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);

    GtkWidget *glyph = icon;
    if (info->autoconnect) {
        GtkWidget *overlay = gtk_overlay_new();
        gtk_widget_set_halign(overlay, GTK_ALIGN_CENTER);
        gtk_overlay_set_child(GTK_OVERLAY(overlay), icon);
        GtkWidget *badge = gtk_image_new_from_icon_name("media-playlist-repeat-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(badge), 14);
        gtk_widget_add_css_class(badge, "ncs-auto-badge");
        gtk_widget_set_halign(badge, GTK_ALIGN_END);
        gtk_widget_set_valign(badge, GTK_ALIGN_START);
        gtk_widget_set_margin_top(badge, 0);
        gtk_widget_set_margin_end(badge, 0);
        gtk_widget_set_tooltip_text(badge, _("Autoconnect"));
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), badge);
        glyph = overlay;
    }
    gtk_box_append(GTK_BOX(tile), glyph);

    GtkWidget *title = gtk_label_new(info->id);
    gtk_widget_add_css_class(title, "ncs-desktop-label");
    gtk_label_set_justify(GTK_LABEL(title), GTK_JUSTIFY_CENTER);
    gtk_label_set_wrap(GTK_LABEL(title), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(title), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(title), 12);
    gtk_label_set_lines(GTK_LABEL(title), 2);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(tile), title);
    /* Icon mode: no last-used time under the label. */
    (void)uses;

    install_primary_gestures(tile, card_ctx_new(app, info, uses));

    CardCtx *ctx2 = card_ctx_new(app, info, uses);
    GtkGesture *secondary = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(secondary), GDK_BUTTON_SECONDARY);
    g_signal_connect_data(secondary, "pressed", G_CALLBACK(on_icon_secondary), ctx2, card_ctx_free,
                          0);
    gtk_widget_add_controller(tile, GTK_EVENT_CONTROLLER(secondary));

    GtkEventController *motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "enter", G_CALLBACK(on_icon_enter), tile);
    g_signal_connect(motion, "leave", G_CALLBACK(on_icon_leave), tile);
    gtk_widget_add_controller(tile, motion);

    return tile;
}

static void icon_board_clear(GtkWidget *board) {
    if (!GTK_IS_FLOW_BOX(board)) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(board);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(GTK_FLOW_BOX(board), child);
        child = next;
    }
}

static void icon_board_append(GtkWidget *board, GtkWidget *tile) {
    const int cell_w = 112;
    gtk_widget_set_size_request(tile, cell_w, -1);
    gtk_widget_set_hexpand(tile, FALSE);
    gtk_widget_set_halign(tile, GTK_ALIGN_START);
    gtk_flow_box_append(GTK_FLOW_BOX(board), tile);
    /* FlowBoxChild should not stretch — keep a left-packed flex-row wrap. */
    GtkWidget *child = gtk_widget_get_parent(tile);
    if (child) {
        gtk_widget_set_hexpand(child, FALSE);
        gtk_widget_set_halign(child, GTK_ALIGN_START);
        gtk_widget_set_valign(child, GTK_ALIGN_START);
    }
}

static guint64 conn_recent_ts(AppState *app, const NcsConnInfo *info) {
    guint64 h = ncs_history_last_used(&app->history, info->uuid);
    guint64 n = info->last_nm_ts;
    return h > n ? h : n;
}

static int cmp_conn(const NcsConnInfo *a, const NcsConnInfo *b, AppState *app) {
    int dir = app->sort_asc ? 1 : -1;
    int r = 0;
    guint64 now = ncs_now_unix();
    guint ua = ncs_history_count_since(&app->history, a->uuid, app->prefs.frequent_days, now);
    guint ub = ncs_history_count_since(&app->history, b->uuid, app->prefs.frequent_days, now);
    /* Always list in-range networks before out-of-range (saved) ones. */
    if (a->available != b->available) {
        return a->available ? -1 : 1;
    }
    guint64 la = conn_recent_ts(app, a);
    guint64 lb = conn_recent_ts(app, b);
    switch (app->sort_column) {
    case NCS_SORT_RECENT:
        if (la < lb) {
            r = -1;
        } else if (la > lb) {
            r = 1;
        } else {
            r = 0;
        }
        break;
    case NCS_SORT_TYPE:
        r = g_strcmp0(a->type, b->type);
        break;
    case NCS_SORT_STATE:
        r = (int)a->state - (int)b->state;
        break;
    case NCS_SORT_USES:
        r = (int)ua - (int)ub;
        break;
    case NCS_SORT_NAME:
    default:
        r = g_ascii_strcasecmp(a->id ? a->id : "", b->id ? b->id : "");
        break;
    }
    if (r == 0) {
        r = g_ascii_strcasecmp(a->id ? a->id : "", b->id ? b->id : "");
    }
    return r * dir;
}

static void sort_conn_array(GPtrArray *list, AppState *app) {
    for (guint i = 0; i + 1 < list->len; i++) {
        for (guint j = i + 1; j < list->len; j++) {
            NcsConnInfo *a = g_ptr_array_index(list, i);
            NcsConnInfo *b = g_ptr_array_index(list, j);
            if (cmp_conn(a, b, app) > 0) {
                gpointer tmp = list->pdata[i];
                list->pdata[i] = list->pdata[j];
                list->pdata[j] = tmp;
            }
        }
    }
}

/* Shared list column widths so headers and cells line up. */
enum {
    NCS_LIST_ICON_W = 36,
    NCS_LIST_TYPE_W = 160,
    NCS_LIST_STATE_W = 120,
    NCS_LIST_RECENT_W = 100,
    NCS_LIST_USES_W = 56,
    NCS_LIST_COL_GAP = 10,
};

static void list_fixed_col(GtkWidget *w, int width) {
    gtk_widget_set_hexpand(w, FALSE);
    gtk_widget_set_halign(w, GTK_ALIGN_START);
    gtk_widget_set_size_request(w, width, -1);
    if (GTK_IS_LABEL(w)) {
        gtk_label_set_xalign(GTK_LABEL(w), 0);
        gtk_label_set_ellipsize(GTK_LABEL(w), PANGO_ELLIPSIZE_END);
    }
}

static GtkWidget *make_list_row(AppState *app, const NcsConnInfo *info, guint uses) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, NCS_LIST_COL_GAP);
    gtk_widget_add_css_class(row, "ncs-list-row");
    if (info->state == NCS_CONN_STATE_ACTIVATED) {
        gtk_widget_add_css_class(row, "ncs-state-connected");
    } else if (info->state == NCS_CONN_STATE_ACTIVATING ||
               info->state == NCS_CONN_STATE_DEACTIVATING) {
        gtk_widget_add_css_class(row, "ncs-state-activating");
    } else {
        gtk_widget_add_css_class(row, "ncs-state-disconnected");
    }
    if (!info->available) {
        gtk_widget_add_css_class(row, "ncs-state-unavailable");
        gtk_widget_set_tooltip_text(row, _("No signal — Connect anyway uses the saved profile"));
    }
    if (app->selected_uuid && info->uuid && strcmp(app->selected_uuid, info->uuid) == 0) {
        gtk_widget_add_css_class(row, "ncs-desktop-selected");
    }

    GtkWidget *icon = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 28);
    set_card_icon(GTK_IMAGE(icon), app, info);
    GtkWidget *glyph = icon;
    if (info->autoconnect) {
        GtkWidget *overlay = gtk_overlay_new();
        gtk_overlay_set_child(GTK_OVERLAY(overlay), icon);
        GtkWidget *badge = gtk_image_new_from_icon_name("media-playlist-repeat-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(badge), 12);
        gtk_widget_add_css_class(badge, "ncs-auto-badge");
        gtk_widget_set_halign(badge, GTK_ALIGN_END);
        gtk_widget_set_valign(badge, GTK_ALIGN_START);
        gtk_widget_set_tooltip_text(badge, _("Autoconnect"));
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), badge);
        glyph = overlay;
    }
    list_fixed_col(glyph, NCS_LIST_ICON_W);
    gtk_box_append(GTK_BOX(row), glyph);

    GtkWidget *name = gtk_label_new(info->id);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_halign(name, GTK_ALIGN_FILL);
    gtk_box_append(GTK_BOX(row), name);

    GtkWidget *type = gtk_label_new(info->type ? info->type : "");
    gtk_widget_add_css_class(type, "ncs-badge");
    list_fixed_col(type, NCS_LIST_TYPE_W);
    gtk_box_append(GTK_BOX(row), type);

    GtkWidget *state = gtk_label_new(ncs_state_label(info->state));
    list_fixed_col(state, NCS_LIST_STATE_W);
    gtk_box_append(GTK_BOX(row), state);

    char *ago = format_last_used(ncs_history_last_used(&app->history, info->uuid), ncs_now_unix());
    GtkWidget *recent = gtk_label_new(ago);
    list_fixed_col(recent, NCS_LIST_RECENT_W);
    g_free(ago);
    gtk_box_append(GTK_BOX(row), recent);

    char *uses_s = g_strdup_printf("%u", uses);
    GtkWidget *uses_l = gtk_label_new(uses_s);
    list_fixed_col(uses_l, NCS_LIST_USES_W);
    g_free(uses_s);
    gtk_box_append(GTK_BOX(row), uses_l);

    install_primary_gestures(row, card_ctx_new(app, info, uses));

    CardCtx *ctx2 = card_ctx_new(app, info, uses);
    GtkGesture *secondary = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(secondary), GDK_BUTTON_SECONDARY);
    g_signal_connect_data(secondary, "pressed", G_CALLBACK(on_icon_secondary), ctx2, card_ctx_free,
                          0);
    gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(secondary));
    return row;
}

static void clear_box_children(GtkWidget *box) {
    GtkWidget *child = gtk_widget_get_first_child(box);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        if (GTK_IS_FLOW_BOX(box)) {
            gtk_flow_box_remove(GTK_FLOW_BOX(box), child);
        } else {
            gtk_box_remove(GTK_BOX(box), child);
        }
        child = next;
    }
}

static void update_sort_headers(AppState *app) {
    GtkWidget *header = find_sort_header(app);
    if (!header) {
        return;
    }
    for (GtkWidget *c = gtk_widget_get_first_child(header); c; c = gtk_widget_get_next_sibling(c)) {
        NcsSortColumn col = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "sort-col"));
        const char *base = g_object_get_data(G_OBJECT(c), "sort-base");
        if (!base || !GTK_IS_LABEL(c)) {
            continue;
        }
        if (col == app->sort_column) {
            char *t = g_strdup_printf("%s %s", base, app->sort_asc ? "^" : "v");
            gtk_label_set_text(GTK_LABEL(c), t);
            g_free(t);
            gtk_widget_add_css_class(c, "ncs-sort-active");
        } else {
            gtk_label_set_text(GTK_LABEL(c), base);
            gtk_widget_remove_css_class(c, "ncs-sort-active");
        }
    }
}

static void on_sort_pressed(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                            gpointer user_data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    AppState *app = user_data;
    GtkWidget *lab = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    NcsSortColumn col = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(lab), "sort-col"));
    if (app->sort_column == col) {
        app->sort_asc = !app->sort_asc;
    } else {
        app->sort_column = col;
        app->sort_asc = TRUE;
    }
    ui_connections_reload(app);
}

static GtkWidget *make_sort_label(AppState *app, const char *base, NcsSortColumn col, int width,
                                  gboolean expand) {
    GtkWidget *lab = gtk_label_new(base);
    gtk_widget_add_css_class(lab, "ncs-sort-label");
    gtk_label_set_xalign(GTK_LABEL(lab), 0);
    if (expand) {
        gtk_widget_set_hexpand(lab, TRUE);
        gtk_widget_set_halign(lab, GTK_ALIGN_FILL);
    } else {
        list_fixed_col(lab, width);
    }
    g_object_set_data(G_OBJECT(lab), "sort-col", GINT_TO_POINTER(col));
    g_object_set_data_full(G_OBJECT(lab), "sort-base", g_strdup(base), g_free);
    gtk_widget_set_cursor_from_name(lab, "pointer");
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(on_sort_pressed), app);
    gtk_widget_add_controller(lab, GTK_EVENT_CONTROLLER(click));
    return lab;
}

static void on_sidebar_item(GtkButton *btn, gpointer user_data) {
    AppState *app = user_data;
    const char *id = g_object_get_data(G_OBJECT(btn), "nav-id");
    const char *page = g_object_get_data(G_OBJECT(btn), "nav-page");
    if (page && strcmp(page, "scanner") == 0) {
        app_show_page(app, "scanner");
        ui_sidebar_reload(app);
        return;
    }
    if (id) {
        g_free(app->selected_group_id);
        app->selected_group_id = g_strdup(id);
    }
    app_show_page(app, "connections");
    ui_sidebar_reload(app);
    ui_connections_reload(app);
}

static const char *nav_icon_for(const char *id, const char *page) {
    if (page && strcmp(page, "scanner") == 0) {
        return "network-wireless-symbolic";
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
        return "network-wired-symbolic";
    }
    if (strcmp(id, "vpn") == 0) {
        return "network-vpn-symbolic";
    }
    if (strcmp(id, "bluetooth") == 0) {
        return "bluetooth-active-symbolic";
    }
    if (strcmp(id, "other") == 0) {
        return "network-workgroup-symbolic";
    }
    if (strcmp(id, "frequent") == 0) {
        return "starred-symbolic";
    }
    if (strcmp(id, "history") == 0) {
        return "document-open-recent-symbolic";
    }
    if (strcmp(id, "ungrouped") == 0) {
        return "folder-symbolic";
    }
    return "folder-symbolic";
}

static GtkWidget *make_nav_btn(AppState *app, const char *id, const char *label, const char *page,
                               gboolean active, gboolean indent) {
    GtkWidget *btn = gtk_button_new();
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *img = gtk_image_new_from_icon_name(nav_icon_for(id, page));
    gtk_image_set_pixel_size(GTK_IMAGE(img), app->sidebar_compact ? 26 : 18);
    gtk_box_append(GTK_BOX(row), img);
    if (!app->sidebar_compact) {
        GtkWidget *lab = gtk_label_new(label);
        gtk_label_set_xalign(GTK_LABEL(lab), 0);
        gtk_widget_set_hexpand(lab, TRUE);
        gtk_box_append(GTK_BOX(row), lab);
    }
    gtk_button_set_child(GTK_BUTTON(btn), row);
    gtk_widget_set_tooltip_text(btn, label);

    gtk_widget_add_css_class(btn, "ncs-nav-item");
    if (indent && !app->sidebar_compact) {
        gtk_widget_add_css_class(btn, "ncs-nav-indent");
    }
    if (active) {
        gtk_widget_add_css_class(btn, "ncs-nav-item-active");
    }
    if (id) {
        g_object_set_data_full(G_OBJECT(btn), "nav-id", g_strdup(id), g_free);
    }
    if (page) {
        g_object_set_data_full(G_OBJECT(btn), "nav-page", g_strdup(page), g_free);
    }
    gtk_widget_set_halign(btn, GTK_ALIGN_FILL);
    g_signal_connect(btn, "clicked", G_CALLBACK(on_sidebar_item), app);
    return btn;
}

static GtkWidget *make_nav_section(AppState *app, const char *title) {
    if (app->sidebar_compact) {
        GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
        gtk_widget_set_margin_top(sep, 6);
        gtk_widget_set_margin_bottom(sep, 6);
        return sep;
    }
    GtkWidget *l = gtk_label_new(title);
    gtk_widget_add_css_class(l, "ncs-nav-section");
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    return l;
}

void ui_sidebar_reload(AppState *app) {
    if (!app->sidebar_box) {
        return;
    }
    clear_box_children(app->sidebar_box);

    const char *page = gtk_stack_get_visible_child_name(app->stack);
    gboolean on_conn = !page || strcmp(page, "connections") == 0;
    const char *sel = app->selected_group_id ? app->selected_group_id : "all";

    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("CONNECTIONS")));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "all", _("All"), "connections",
                                on_conn && strcmp(sel, "all") == 0, FALSE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "wireless", _("Wireless"), "connections",
                                on_conn && strcmp(sel, "wireless") == 0, TRUE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "wired", _("Wired"), "connections",
                                on_conn && strcmp(sel, "wired") == 0, TRUE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "vpn", _("VPN"), "connections",
                                on_conn && strcmp(sel, "vpn") == 0, TRUE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "bluetooth", _("Bluetooth"), "connections",
                                on_conn && strcmp(sel, "bluetooth") == 0, TRUE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "other", _("Other system"), "connections",
                                on_conn && strcmp(sel, "other") == 0, TRUE));

    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("SMART")));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "frequent", _("Frequent"), "connections",
                                on_conn && strcmp(sel, "frequent") == 0, FALSE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "history", _("History"), "connections",
                                on_conn && strcmp(sel, "history") == 0, FALSE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "ungrouped", _("Ungrouped"), "connections",
                                on_conn && strcmp(sel, "ungrouped") == 0, FALSE));

    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("GROUPS")));
    for (guint i = 0; i < app->groups.groups->len; i++) {
        NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
        gtk_box_append(GTK_BOX(app->sidebar_box),
                       make_nav_btn(app, g->id, g->name, "connections",
                                    on_conn && strcmp(sel, g->id) == 0, TRUE));
    }
    GtkWidget *manage = gtk_button_new();
    GtkWidget *mrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *mimg = gtk_image_new_from_icon_name("document-edit-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(mimg), app->sidebar_compact ? 26 : 18);
    gtk_box_append(GTK_BOX(mrow), mimg);
    if (!app->sidebar_compact) {
        GtkWidget *mlab = gtk_label_new(_("Manage groups…"));
        gtk_label_set_xalign(GTK_LABEL(mlab), 0);
        gtk_box_append(GTK_BOX(mrow), mlab);
    }
    gtk_button_set_child(GTK_BUTTON(manage), mrow);
    gtk_widget_set_tooltip_text(manage, _("Manage groups…"));
    gtk_widget_add_css_class(manage, "ncs-nav-item");
    g_signal_connect_swapped(manage, "clicked", G_CALLBACK(ui_groups_manage_open), app);
    gtk_box_append(GTK_BOX(app->sidebar_box), manage);

    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(app->sidebar_box), sep);
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, NULL, _("Wi-Fi Scan"), "scanner", !on_conn, FALSE));

    GtkWidget *sep2 = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(app->sidebar_box), sep2);

    GtkWidget *about = gtk_button_new();
    GtkWidget *arow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *aimg = gtk_image_new_from_icon_name("help-about-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(aimg), app->sidebar_compact ? 26 : 18);
    gtk_box_append(GTK_BOX(arow), aimg);
    if (!app->sidebar_compact) {
        GtkWidget *alab = gtk_label_new(_("About"));
        gtk_label_set_xalign(GTK_LABEL(alab), 0);
        gtk_widget_set_hexpand(alab, TRUE);
        gtk_box_append(GTK_BOX(arow), alab);
    }
    gtk_button_set_child(GTK_BUTTON(about), arow);
    gtk_widget_set_tooltip_text(about, _("About"));
    gtk_widget_add_css_class(about, "ncs-nav-item");
    g_signal_connect_swapped(about, "clicked", G_CALLBACK(ui_about_open), app);
    gtk_box_append(GTK_BOX(app->sidebar_box), about);
}

void ui_connections_reload(AppState *app) {
    if (!app->connections_page) {
        return;
    }

    GtkWidget *view_stack = find_view_stack(app);
    if (app->view_mode == NCS_VIEW_LIST) {
        gtk_stack_set_visible_child_name(GTK_STACK(view_stack), "list");
    } else {
        gtk_stack_set_visible_child_name(GTK_STACK(view_stack), "icons");
    }
    update_sort_headers(app);

    GtkWidget *board = find_icon_board(app);
    GtkWidget *list_box = find_list_box(app);
    icon_board_clear(board);
    clear_box_children(list_box);

    GPtrArray *raw = ncs_nm_backend_list_connections(app->nm);
    GPtrArray *list = g_ptr_array_new();
    for (guint i = 0; i < raw->len; i++) {
        NcsConnInfo *info = g_ptr_array_index(raw, i);
        if (conn_matches_filter(app, info)) {
            g_ptr_array_add(list, info);
        }
    }
    sort_conn_array(list, app);

    guint shown = 0;
    const char *progress_name = NULL;
    NcsConnState progress_state = NCS_CONN_STATE_UNKNOWN;
    for (guint i = 0; i < list->len; i++) {
        NcsConnInfo *info = g_ptr_array_index(list, i);
        guint uses = ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days,
                                             ncs_now_unix());
        icon_board_append(board, make_desktop_icon_fixed(app, info, uses));
        gtk_box_append(GTK_BOX(list_box), make_list_row(app, info, uses));
        if (info->state == NCS_CONN_STATE_ACTIVATING ||
            info->state == NCS_CONN_STATE_DEACTIVATING) {
            progress_name = info->id;
            progress_state = info->state;
        }
        shown++;
    }
    g_ptr_array_free(list, TRUE);
    ncs_conn_info_list_free(raw);

    if (progress_state == NCS_CONN_STATE_ACTIVATING && progress_name) {
        char *name = safe_conn_name(progress_name);
        char *msg = g_strdup_printf(_("Connecting to %s..."), name);
        app_show_status(app, msg);
        g_free(msg);
        g_free(name);
    } else if (progress_state == NCS_CONN_STATE_DEACTIVATING && progress_name) {
        char *name = safe_conn_name(progress_name);
        char *msg = g_strdup_printf(_("Disconnecting %s..."), name);
        app_show_status(app, msg);
        g_free(msg);
        g_free(name);
    } else {
        char *msg = g_strdup_printf(_("%u connections"), shown);
        app_show_status(app, msg);
        g_free(msg);
    }
}

GtkWidget *ui_connections_build(AppState *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    /* No end margin — scrollbar must sit on the window edge. */
    gtk_widget_set_margin_start(page, 0);
    gtk_widget_set_margin_end(page, 0);
    gtk_widget_set_margin_top(page, 0);
    gtk_widget_set_margin_bottom(page, 0);

    GtkWidget *view_stack = gtk_stack_new();
    gtk_widget_set_vexpand(view_stack, TRUE);
    gtk_widget_set_hexpand(view_stack, TRUE);

    /* Icons view — FlowBox flex-row wrap; vertical scroll only. */
    GtkWidget *icon_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(icon_scroll, TRUE);
    gtk_widget_set_hexpand(icon_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(icon_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(icon_scroll), FALSE);

    GtkWidget *board = gtk_flow_box_new();
    gtk_widget_add_css_class(board, "ncs-desktop");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(board), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(board), FALSE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(board), 1);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(board), 64);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(board), 16);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(board), 28);
    gtk_widget_set_halign(board, GTK_ALIGN_FILL);
    gtk_widget_set_valign(board, GTK_ALIGN_START);
    gtk_widget_set_hexpand(board, TRUE);
    gtk_widget_set_margin_start(board, 12);
    gtk_widget_set_margin_end(board, 4);
    gtk_widget_set_margin_top(board, 8);
    gtk_widget_set_margin_bottom(board, 16);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(icon_scroll), board);
    gtk_stack_add_named(GTK_STACK(view_stack), icon_scroll, "icons");

    /* List view */
    GtkWidget *list_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, NCS_LIST_COL_GAP);
    gtk_widget_add_css_class(header, "ncs-sort-header");
    gtk_widget_set_margin_start(header, 12);
    gtk_widget_set_margin_end(header, 4);
    GtkWidget *pad = gtk_label_new("");
    list_fixed_col(pad, NCS_LIST_ICON_W);
    gtk_box_append(GTK_BOX(header), pad);
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Name"), NCS_SORT_NAME, 0, TRUE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Type"), NCS_SORT_TYPE, NCS_LIST_TYPE_W, FALSE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("State"), NCS_SORT_STATE, NCS_LIST_STATE_W, FALSE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Recent"), NCS_SORT_RECENT, NCS_LIST_RECENT_W, FALSE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Uses"), NCS_SORT_USES, NCS_LIST_USES_W, FALSE));
    gtk_box_append(GTK_BOX(list_wrap), header);

    GtkWidget *list_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(list_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(list_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    GtkWidget *list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(list_box, 12);
    gtk_widget_set_margin_end(list_box, 4);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(list_scroll), list_box);
    gtk_box_append(GTK_BOX(list_wrap), list_scroll);
    gtk_stack_add_named(GTK_STACK(view_stack), list_wrap, "list");

    gtk_box_append(GTK_BOX(page), view_stack);

    g_object_set_data(G_OBJECT(page), "icon-board", board);
    g_object_set_data(G_OBJECT(page), "list-box", list_box);
    g_object_set_data(G_OBJECT(page), "view-stack", view_stack);
    g_object_set_data(G_OBJECT(page), "sort-header", header);
    app->connections_page = page;
    if (!app->selected_group_id) {
        app->selected_group_id = g_strdup("all");
    }
    return page;
}

/* ---- detail / groups (unchanged behavior) ---- */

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
    begin_pick_connection_icon(ctx->app, ctx->uuid);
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
        gtk_box_append(GTK_BOX(gbox), gtk_label_new(_("No groups yet — use Manage groups.")));
    }
    gtk_box_append(GTK_BOX(box), gbox);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(box), close);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

typedef struct {
    AppState *app;
    GtkWidget *list;
    GtkWidget *entry;
} GroupsUi;

static void groups_ui_reload(GroupsUi *ui) {
    clear_box_children(ui->list);
    for (guint i = 0; i < ui->app->groups.groups->len; i++) {
        NcsGroup *g = g_ptr_array_index(ui->app->groups.groups, i);
        char *line = g_strdup_printf("%s  (%u)", g->name, g->members->len);
        GtkWidget *row = gtk_label_new(line);
        gtk_label_set_xalign(GTK_LABEL(row), 0);
        g_free(line);
        gtk_box_append(GTK_BOX(ui->list), row);
    }
}

static void on_add_group(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GroupsUi *ui = user_data;
    const char *name = gtk_editable_get_text(GTK_EDITABLE(ui->entry));
    if (!name || !*name) {
        return;
    }
    ncs_groups_add(&ui->app->groups, name);
    gtk_editable_set_text(GTK_EDITABLE(ui->entry), "");
    app_persist_all(ui->app);
    groups_ui_reload(ui);
    ui_sidebar_reload(ui->app);
    ui_connections_reload(ui->app);
}

static void on_delete_selected_group(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GroupsUi *ui = user_data;
    if (ui->app->groups.groups->len == 0) {
        return;
    }
    NcsGroup *g = g_ptr_array_index(ui->app->groups.groups, ui->app->groups.groups->len - 1);
    char *id = g_strdup(g->id);
    ncs_groups_remove(&ui->app->groups, id);
    g_free(id);
    app_persist_all(ui->app);
    groups_ui_reload(ui);
    ui_sidebar_reload(ui->app);
    ui_connections_reload(ui->app);
}

typedef struct {
    AppState *app;
    GtkWidget *popover;
} ThemeMenuState;

static void theme_menu_state_free(gpointer p) {
    g_free(p);
}

static void on_theme_menu_set(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    ThemeMenuState *st = user_data;
    const char *id = g_variant_get_string(param, NULL);
    if (!id || !*id || !st || !st->app) {
        return;
    }
    app_apply_theme(st->app, id);
    app_persist_all(st->app);
    app_show_status(st->app, _("Theme updated"));
    if (st->popover) {
        gtk_popover_popdown(GTK_POPOVER(st->popover));
    }
}

static gboolean theme_popover_unparent_idle(gpointer data) {
    GtkWidget *popover = data;
    /* Clear actions only after the activate has had a chance to run. */
    gtk_widget_insert_action_group(popover, "theme", NULL);
    if (gtk_widget_get_parent(popover)) {
        gtk_widget_unparent(popover);
    }
    return G_SOURCE_REMOVE;
}

static void on_theme_popover_closed(GtkPopover *popover, gpointer user_data) {
    (void)user_data;
    /* Do not drop the action group here — nested menu activation can run after
     * "closed", and clearing "theme" first makes theme.set a no-op. */
    g_idle_add(theme_popover_unparent_idle, popover);
}

void ui_style_settings_open(AppState *app) {
    ThemeMenuState *st = g_new0(ThemeMenuState, 1);
    st->app = app;

    GSimpleActionGroup *actions = g_simple_action_group_new();
    const GActionEntry entries[] = {
        {"set", on_theme_menu_set, "s", NULL, NULL, {0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(actions), entries, G_N_ELEMENTS(entries), st);

    GMenu *menu = g_menu_new();
    guint n = 0;
    const NcsTheme *themes = ncs_themes(&n);
    char *cur_norm = ncs_theme_normalize(app->prefs.theme);

    GMenu *minor_light = g_menu_new();
    GMenu *minor_dark = g_menu_new();
    GMenu *vibe_light = g_menu_new();
    GMenu *vibe_dark = g_menu_new();
    GMenu *country_light = g_menu_new();
    GMenu *country_dark = g_menu_new();

    for (guint i = 0; i < n; i++) {
        GMenu *dest = NULL;
        switch (themes[i].group) {
        case NCS_THEME_GROUP_MINOR:
            dest = themes[i].dark ? minor_dark : minor_light;
            break;
        case NCS_THEME_GROUP_VIBE:
            dest = themes[i].dark ? vibe_dark : vibe_light;
            break;
        case NCS_THEME_GROUP_COUNTRY:
            dest = themes[i].dark ? country_dark : country_light;
            break;
        default:
            dest = themes[i].dark ? vibe_dark : vibe_light;
            break;
        }
        char *label =
            g_strdup_printf("%s%s", themes[i].label,
                            strcmp(themes[i].id, cur_norm) == 0 ? " *" : "");
        GMenuItem *item = g_menu_item_new(label, NULL);
        g_menu_item_set_action_and_target(item, "theme.set", "s", themes[i].id);
        g_menu_append_item(dest, item);
        g_object_unref(item);
        g_free(label);
    }
    g_free(cur_norm);

    GMenu *minor_sec = g_menu_new();
    g_menu_append_submenu(minor_sec, _("Minor (light)"), G_MENU_MODEL(minor_light));
    g_menu_append_submenu(minor_sec, _("Minor (dark)"), G_MENU_MODEL(minor_dark));
    g_menu_append_section(menu, NULL, G_MENU_MODEL(minor_sec));
    g_object_unref(minor_sec);
    g_object_unref(minor_light);
    g_object_unref(minor_dark);

    GMenu *vibe_sec = g_menu_new();
    g_menu_append_submenu(vibe_sec, _("Vibe (light)"), G_MENU_MODEL(vibe_light));
    g_menu_append_submenu(vibe_sec, _("Vibe (dark)"), G_MENU_MODEL(vibe_dark));
    g_menu_append_section(menu, NULL, G_MENU_MODEL(vibe_sec));
    g_object_unref(vibe_sec);
    g_object_unref(vibe_light);
    g_object_unref(vibe_dark);

    GMenu *country_sec = g_menu_new();
    g_menu_append_submenu(country_sec, _("Country (light)"), G_MENU_MODEL(country_light));
    g_menu_append_submenu(country_sec, _("Country (dark)"), G_MENU_MODEL(country_dark));
    g_menu_append_section(menu, NULL, G_MENU_MODEL(country_sec));
    g_object_unref(country_sec);
    g_object_unref(country_light);
    g_object_unref(country_dark);

    /* Cascading nested submenus — parent stays visible beside the child. */
    GtkWidget *popover =
        gtk_popover_menu_new_from_model_full(G_MENU_MODEL(menu), GTK_POPOVER_MENU_NESTED);
    g_object_unref(menu);
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "theme-state", st, theme_menu_state_free);
    g_object_set_data_full(G_OBJECT(popover), "theme-actions", actions, g_object_unref);

    gtk_widget_insert_action_group(popover, "theme", G_ACTION_GROUP(actions));
    GtkWidget *anchor =
        app->footer_style_btn ? app->footer_style_btn : GTK_WIDGET(app->window);
    gtk_widget_set_parent(popover, anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), TRUE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
    g_signal_connect(popover, "closed", G_CALLBACK(on_theme_popover_closed), NULL);
    gtk_popover_popup(GTK_POPOVER(popover));
}

static gboolean on_shortcuts_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                 GdkModifierType state, gpointer user_data) {
    (void)controller;
    (void)keycode;
    (void)state;
    if (keyval == GDK_KEY_Escape) {
        gtk_window_destroy(GTK_WINDOW(user_data));
        return TRUE;
    }
    return FALSE;
}

static GtkWidget *shortcuts_entry(const char *icon, const char *keys, const char *desc) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(row, "ncs-shortcut-row");
    GtkWidget *img = gtk_image_new_from_icon_name(icon);
    gtk_image_set_pixel_size(GTK_IMAGE(img), 18);
    gtk_widget_set_valign(img, GTK_ALIGN_CENTER);
    GtkWidget *k = gtk_label_new(keys);
    gtk_widget_add_css_class(k, "ncs-badge");
    gtk_label_set_xalign(GTK_LABEL(k), 0);
    gtk_label_set_width_chars(GTK_LABEL(k), 12);
    GtkWidget *v = gtk_label_new(desc);
    gtk_label_set_xalign(GTK_LABEL(v), 0);
    gtk_label_set_ellipsize(GTK_LABEL(v), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(v, TRUE);
    gtk_box_append(GTK_BOX(row), img);
    gtk_box_append(GTK_BOX(row), k);
    gtk_box_append(GTK_BOX(row), v);
    return row;
}

void ui_shortcuts_open(AppState *app) {
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("Keyboard shortcuts"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 640, 420);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 20);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 20);
    gtk_widget_set_margin_end(box, 20);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_append(GTK_BOX(hdr), gtk_image_new_from_icon_name("input-keyboard-symbolic"));
    GtkWidget *title = gtk_label_new(_("Shortcuts"));
    gtk_widget_add_css_class(title, "ncs-panel-title");
    gtk_box_append(GTK_BOX(hdr), title);
    gtk_box_append(GTK_BOX(box), hdr);

    static const char *rows[][3] = {
        {"application-exit-symbolic", "Ctrl+Q", N_("Quit")},
        {"open-menu-symbolic", "F1", N_("Toggle menu labels")},
        {"document-properties-symbolic", "F2", N_("Toggle properties pane")},
        {"input-keyboard-symbolic", "Ctrl+/", N_("This shortcuts window")},
        {"applications-graphics-symbolic", "Ctrl+,", N_("Style list")},
        {"view-grid-symbolic", "Ctrl+1", N_("Icons view")},
        {"view-list-symbolic", "Ctrl+2", N_("List view")},
        {"network-wireless-symbolic", "Ctrl+S", N_("Wi-Fi scanner")},
        {"network-wireless-symbolic", "Ctrl+W", N_("Wireless filter")},
        {"starred-symbolic", "Ctrl+F", N_("Frequent")},
        {"document-open-recent-symbolic", "Ctrl+H", N_("History")},
        {"view-refresh-symbolic", "F5 / Ctrl+R", N_("Refresh")},
        {NULL, NULL, NULL},
    };

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
    gtk_widget_set_hexpand(grid, TRUE);
    gtk_widget_set_vexpand(grid, TRUE);

    int n = 0;
    while (rows[n][0]) {
        n++;
    }
    int half = (n + 1) / 2;
    for (int i = 0; i < n; i++) {
        int col = i < half ? 0 : 1;
        int row = i < half ? i : i - half;
        GtkWidget *entry = shortcuts_entry(rows[i][0], rows[i][1], _(rows[i][2]));
        gtk_widget_set_hexpand(entry, TRUE);
        gtk_grid_attach(GTK_GRID(grid), entry, col, row, 1, 1);
    }

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_widget_set_hexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), grid);
    gtk_box_append(GTK_BOX(box), scroll);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    gtk_widget_set_halign(close, GTK_ALIGN_END);
    gtk_widget_set_valign(close, GTK_ALIGN_END);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(box), close);

    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_shortcuts_key), dialog);
    gtk_widget_add_controller(dialog, keys);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

void ui_groups_manage_open(AppState *app) {
    GroupsUi *ui = g_new0(GroupsUi, 1);
    ui->app = app;

    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("Manage groups"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 420, 420);
    g_object_set_data_full(G_OBJECT(dialog), "ui", ui, g_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);

    ui->list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), ui->list);
    gtk_box_append(GTK_BOX(box), scroll);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    ui->entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui->entry), _("New group name"));
    gtk_widget_set_hexpand(ui->entry, TRUE);
    GtkWidget *add = gtk_button_new_with_label(_("Add"));
    GtkWidget *del = gtk_button_new_with_label(_("Delete last"));
    g_signal_connect(add, "clicked", G_CALLBACK(on_add_group), ui);
    g_signal_connect(del, "clicked", G_CALLBACK(on_delete_selected_group), ui);
    gtk_box_append(GTK_BOX(row), ui->entry);
    gtk_box_append(GTK_BOX(row), add);
    gtk_box_append(GTK_BOX(row), del);
    gtk_box_append(GTK_BOX(box), row);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(box), close);

    groups_ui_reload(ui);
    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void on_settings_style(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *dialog = user_data;
    AppState *app = g_object_get_data(G_OBJECT(dialog), "app");
    gtk_window_destroy(GTK_WINDOW(dialog));
    ui_style_settings_open(app);
}

static void on_settings_shortcuts(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *dialog = user_data;
    AppState *app = g_object_get_data(G_OBJECT(dialog), "app");
    gtk_window_destroy(GTK_WINDOW(dialog));
    ui_shortcuts_open(app);
}

void ui_settings_open(AppState *app) {
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("Settings"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 420, 280);
    g_object_set_data(G_OBJECT(dialog), "app", app);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_top(box, 24);
    gtk_widget_set_margin_bottom(box, 24);
    gtk_widget_set_margin_start(box, 24);
    gtk_widget_set_margin_end(box, 24);

    GtkWidget *title = gtk_label_new(_("Settings"));
    gtk_widget_add_css_class(title, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_box_append(GTK_BOX(box), title);

    GtkWidget *style_btn = gtk_button_new();
    GtkWidget *srow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_append(GTK_BOX(srow), gtk_image_new_from_icon_name("preferences-color-symbolic"));
    gtk_box_append(GTK_BOX(srow), gtk_label_new(_("Appearance / Style")));
    gtk_button_set_child(GTK_BUTTON(style_btn), srow);
    gtk_widget_add_css_class(style_btn, "ncs-toolbar-btn");
    g_signal_connect(style_btn, "clicked", G_CALLBACK(on_settings_style), dialog);
    gtk_box_append(GTK_BOX(box), style_btn);

    GtkWidget *keys_btn = gtk_button_new();
    GtkWidget *krow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_append(GTK_BOX(krow), gtk_image_new_from_icon_name("input-keyboard-symbolic"));
    gtk_box_append(GTK_BOX(krow), gtk_label_new(_("Keyboard shortcuts")));
    gtk_button_set_child(GTK_BUTTON(keys_btn), krow);
    gtk_widget_add_css_class(keys_btn, "ncs-toolbar-btn");
    g_signal_connect(keys_btn, "clicked", G_CALLBACK(on_settings_shortcuts), dialog);
    gtk_box_append(GTK_BOX(box), keys_btn);

    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(box), close);

    gtk_window_set_child(GTK_WINDOW(dialog), box);
    gtk_window_present(GTK_WINDOW(dialog));
}

static char *load_changelog_excerpt(void) {
    const char *candidates[] = {
        "debian/changelog",
        "../debian/changelog",
        "../../debian/changelog",
        NULL,
    };
    const char *srcdir = g_getenv("MESON_SOURCE_ROOT");
    char *src_path = NULL;
    if (srcdir) {
        src_path = g_build_filename(srcdir, "debian", "changelog", NULL);
    }
    GString *out = g_string_new(NULL);
    const char *path = NULL;
    if (src_path && g_file_test(src_path, G_FILE_TEST_IS_REGULAR)) {
        path = src_path;
    } else {
        for (int i = 0; candidates[i]; i++) {
            if (g_file_test(candidates[i], G_FILE_TEST_IS_REGULAR)) {
                path = candidates[i];
                break;
            }
        }
    }
    if (path) {
        char *text = NULL;
        if (g_file_get_contents(path, &text, NULL, NULL) && text) {
            char **lines = g_strsplit(text, "\n", -1);
            int n = 0;
            for (int i = 0; lines[i] && n < 40; i++) {
                g_string_append(out, lines[i]);
                g_string_append_c(out, '\n');
                n++;
            }
            g_strfreev(lines);
            g_free(text);
        }
    }
    g_free(src_path);
    if (out->len == 0) {
        g_string_append_printf(out, "nm-connection-screen %s\n", PROJECT_VERSION);
    }
    return g_string_free(out, FALSE);
}

void ui_about_open(AppState *app) {
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), _("About"));
    gtk_window_set_default_size(GTK_WINDOW(dialog), 520, 520);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 24);
    gtk_widget_set_margin_bottom(box, 24);
    gtk_widget_set_margin_start(box, 24);
    gtk_widget_set_margin_end(box, 24);

    GtkWidget *logo = gtk_image_new_from_icon_name("network-workgroup-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(logo), 72);
    gtk_widget_add_css_class(logo, "ncs-about-logo");
    gtk_widget_set_halign(logo, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), logo);

    GtkWidget *name = gtk_label_new(_("NM Connection Screen"));
    gtk_widget_add_css_class(name, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(name), 0.5);
    gtk_box_append(GTK_BOX(box), name);

    char *ver = g_strdup_printf(_("Version %s"), PROJECT_VERSION);
    GtkWidget *ver_l = gtk_label_new(ver);
    gtk_widget_add_css_class(ver_l, "ncs-about-version");
    gtk_label_set_xalign(GTK_LABEL(ver_l), 0.5);
    g_free(ver);
    gtk_box_append(GTK_BOX(box), ver_l);

    char *author = g_strdup_printf(_("Author: %s <%s>"), PROJECT_AUTHOR, PROJECT_EMAIL);
    GtkWidget *author_l = gtk_label_new(author);
    gtk_label_set_xalign(GTK_LABEL(author_l), 0.5);
    g_free(author);
    gtk_box_append(GTK_BOX(box), author_l);

    GtkWidget *license = gtk_label_new(_("License: AGPL-3.0-or-later"));
    gtk_widget_add_css_class(license, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(license), 0.5);
    gtk_box_append(GTK_BOX(box), license);

    GtkWidget *hist_title = gtk_label_new(_("Version history"));
    gtk_widget_add_css_class(hist_title, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(hist_title), 0);
    gtk_box_append(GTK_BOX(box), hist_title);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    char *changelog = load_changelog_excerpt();
    GtkWidget *hist = gtk_label_new(changelog);
    g_free(changelog);
    gtk_label_set_xalign(GTK_LABEL(hist), 0);
    gtk_label_set_yalign(GTK_LABEL(hist), 0);
    gtk_label_set_wrap(GTK_LABEL(hist), TRUE);
    gtk_label_set_selectable(GTK_LABEL(hist), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), hist);
    gtk_box_append(GTK_BOX(box), scroll);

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
    gtk_label_set_width_chars(GTK_LABEL(k), 12);
    GtkWidget *v = gtk_label_new(value ? value : "");
    gtk_label_set_xalign(GTK_LABEL(v), 0);
    gtk_label_set_ellipsize(GTK_LABEL(v), PANGO_ELLIPSIZE_END);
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
        gtk_label_set_xalign(GTK_LABEL(empty), 0);
        gtk_box_append(GTK_BOX(app->right_props_box), empty);
        return;
    }

    GtkWidget *title = gtk_label_new(info->id ? info->id : _("Connection"));
    gtk_widget_add_css_class(title, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(app->right_props_box), title);

    inspector_add_row(app->right_props_box, _("Type"), info->type ? info->type : "");
    inspector_add_row(app->right_props_box, _("State"), ncs_state_label(info->state));
    inspector_add_row(app->right_props_box, _("UUID"), info->uuid ? info->uuid : "");
    if (info->ssid && *info->ssid) {
        inspector_add_row(app->right_props_box, _("SSID"), info->ssid);
    }
    inspector_add_row(app->right_props_box, _("Autoconnect"),
                      info->autoconnect ? _("Yes") : _("No"));

    guint uses =
        ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days, ncs_now_unix());
    char *uses_s = g_strdup_printf("%u / %u d", uses, app->prefs.frequent_days);
    inspector_add_row(app->right_props_box, _("Uses"), uses_s);
    g_free(uses_s);

    char *ago = format_last_used(ncs_history_last_used(&app->history, info->uuid), ncs_now_unix());
    inspector_add_row(app->right_props_box, _("Recent"), ago);
    g_free(ago);
}

GtkWidget *ui_inspector_build(AppState *app) {
    GtkWidget *pane = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(pane, "ncs-right-pane");
    gtk_widget_set_size_request(pane, 220, -1);

    GtkWidget *split = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_vexpand(split, TRUE);
    gtk_paned_set_wide_handle(GTK_PANED(split), TRUE);
    gtk_paned_set_resize_start_child(GTK_PANED(split), TRUE);
    gtk_paned_set_shrink_start_child(GTK_PANED(split), FALSE);
    gtk_paned_set_resize_end_child(GTK_PANED(split), TRUE);
    gtk_paned_set_shrink_end_child(GTK_PANED(split), FALSE);

    /* Top: properties */
    GtkWidget *props_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(props_wrap, "ncs-props-panel");
    gtk_widget_set_size_request(props_wrap, -1, 120);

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
    app->right_props_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(props_scroll), app->right_props_box);
    gtk_box_append(GTK_BOX(props_wrap), props_scroll);
    gtk_paned_set_start_child(GTK_PANED(split), props_wrap);

    /* Bottom: log */
    GtkWidget *log_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(log_wrap, "ncs-log-panel");
    gtk_widget_set_size_request(log_wrap, -1, 120);

    GtkWidget *log_cap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(log_cap, "ncs-pane-caption");
    GtkWidget *log_hdr = gtk_label_new(_("Log"));
    gtk_widget_add_css_class(log_hdr, "ncs-pane-caption-label");
    gtk_label_set_xalign(GTK_LABEL(log_hdr), 0);
    gtk_widget_set_hexpand(log_hdr, TRUE);
    gtk_box_append(GTK_BOX(log_cap), log_hdr);
    gtk_box_append(GTK_BOX(log_wrap), log_cap);

    GtkWidget *log_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(log_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(log_scroll), GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_AUTOMATIC);
    app->right_log_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(app->right_log_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(app->right_log_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(app->right_log_view), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(app->right_log_view, "ncs-log-view");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(log_scroll), app->right_log_view);
    gtk_box_append(GTK_BOX(log_wrap), log_scroll);
    gtk_paned_set_end_child(GTK_PANED(split), log_wrap);

    gtk_box_append(GTK_BOX(pane), split);
    ui_inspector_update(app, NULL);
    app_log_line(app, _("Ready"));
    return pane;
}
