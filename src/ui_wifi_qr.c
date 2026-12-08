/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_connections_private.h"
#include "label_print.h"
#include "qr_util.h"

#include <bas/locale/i18n.h>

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
    GtkWindow *parent;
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

static void show_print_unavailable(GtkWindow *parent, const char *title, const char *body) {
    GtkAlertDialog *alert = gtk_alert_dialog_new("%s", title ? title : _("Printing unavailable"));
    gtk_alert_dialog_set_detail(alert, body);
    gtk_alert_dialog_set_modal(alert, TRUE);
    gtk_alert_dialog_show(alert, parent);
    g_object_unref(alert);
}

static void on_qr_print_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    QrPrintCtx *ctx = user_data;
    if (!ncs_label_print_cups_available()) {
        show_print_unavailable(
            ctx->parent, _("Printing unavailable"),
            _("CUPS client tools were not found. Install the cups-client package "
              "to print Wi-Fi QR labels."));
        return;
    }
    char *printer = ncs_label_printer_find();
    if (!printer) {
        show_print_unavailable(
            ctx->parent, _("No label printer"),
            _("No ACLAS label printer is configured in CUPS "
              "(expected a queue named like ACLAS_LPBCCFN)."));
        return;
    }
    g_free(printer);

    GError *error = NULL;
    gboolean large = TRUE;
    if (ctx->large_check) {
        large = gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->large_check));
    }
    if (!ncs_label_print_wifi_qr(ctx->ssid, ctx->security, ctx->payload, large, &error)) {
        char *msg = g_strdup_printf(_("Print failed: %s"),
                                    error ? error->message : _("unknown error"));
        show_print_unavailable(ctx->parent, _("Print failed"), msg);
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
    ui_prepare_themed_dialog(dialog);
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
    pctx->parent = GTK_WINDOW(dialog);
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

    GtkWidget *print_btn = gtk_button_new_with_label(_("Print label"));
    if (!ncs_label_print_cups_available()) {
        gtk_widget_set_tooltip_text(print_btn, _("Requires cups-client (not installed)"));
    } else {
        char *probe = ncs_label_printer_find();
        if (probe) {
            gtk_widget_set_tooltip_text(print_btn,
                                        _("Print QR sticker on the barcode label printer"));
            g_free(probe);
        } else {
            gtk_widget_set_tooltip_text(print_btn,
                                        _("No ACLAS label printer configured in CUPS"));
        }
    }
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
    ui_prepare_themed_dialog(dialog);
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

void ui_wifi_qr_schedule(AppState *app, const char *uuid, const char *id) {
    /* Copy then defer: PopoverMenu may tear down before sync NM work finishes. */
    ShowQrIdle *job = g_new0(ShowQrIdle, 1);
    job->app = app;
    job->uuid = g_strdup(uuid);
    job->id = g_strdup(id);
    g_idle_add(show_qr_idle_cb, job);
}
