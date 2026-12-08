/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_scanner_charts.h"

#include <bas/locale/i18n.h>

#include <string.h>

static void signal_series_free(gpointer p) {
    NcsSignalSeries *s = p;
    if (!s) {
        return;
    }
    g_free(s->ssid);
    if (s->samples) {
        g_array_unref(s->samples);
    }
    g_free(s);
}

static GtkWidget *timeline_area(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->scanner_page), "timeline"));
}

static GtkWidget *channel_area(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->scanner_page), "channel"));
}

static GtkWidget *chart_stack(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->scanner_page), "chart-stack"));
}

static GtkWidget *empty_label(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->scanner_page), "empty"));
}

static void ensure_series(AppState *app, const char *bssid, const char *ssid) {
    if (!app->signal_series) {
        app->signal_series =
            g_hash_table_new_full(g_str_hash, g_str_equal, g_free, signal_series_free);
    }
    NcsSignalSeries *s = g_hash_table_lookup(app->signal_series, bssid);
    if (!s) {
        s = g_new0(NcsSignalSeries, 1);
        s->samples = g_array_new(FALSE, FALSE, sizeof(gint8));
        g_hash_table_insert(app->signal_series, g_strdup(bssid), s);
    }
    if (ssid && *ssid) {
        if (!s->ssid || strcmp(s->ssid, ssid) != 0) {
            g_free(s->ssid);
            s->ssid = g_strdup(ssid);
        }
    }
}

void ui_scanner_sample(AppState *app) {
    if (!app->scanner_page) {
        return;
    }
    GPtrArray *aps = ncs_nm_backend_list_access_points(app->nm);
    for (guint i = 0; i < aps->len; i++) {
        NcsApInfo *ap = g_ptr_array_index(aps, i);
        if (!ap->bssid) {
            continue;
        }
        if (!ui_scanner_band_matches(app->scanner_band, ap->band)) {
            continue;
        }
        ensure_series(app, ap->bssid, ap->ssid);
        NcsSignalSeries *s = g_hash_table_lookup(app->signal_series, ap->bssid);
        gint8 v = ap->strength_dbm;
        g_array_append_val(s->samples, v);
        if (s->samples->len > NCS_SERIES_LEN) {
            g_array_remove_range(s->samples, 0, s->samples->len - NCS_SERIES_LEN);
        }
    }
    ncs_ap_info_list_free(aps);

    GtkWidget *tl = timeline_area(app);
    GtkWidget *ch = channel_area(app);
    if (tl) {
        gtk_widget_queue_draw(tl);
    }
    if (ch) {
        gtk_widget_queue_draw(ch);
    }
    ui_scanner_refresh_legend(app);
}

void ui_scanner_reload(AppState *app) {
    if (!app->scanner_page) {
        return;
    }

    gboolean has_wifi = ncs_nm_backend_has_wifi(app->nm);
    GtkWidget *empty = empty_label(app);
    if (!has_wifi) {
        gtk_label_set_text(GTK_LABEL(empty), _("No Wi-Fi device detected."));
        gtk_widget_set_visible(empty, TRUE);
    } else {
        gtk_widget_set_visible(empty, FALSE);
    }

    GPtrArray *aps = ncs_nm_backend_list_access_points(app->nm);
    guint visible = 0;
    for (guint i = 0; i < aps->len; i++) {
        NcsApInfo *ap = g_ptr_array_index(aps, i);
        if (ui_scanner_band_matches(app->scanner_band, ap->band)) {
            visible++;
        }
    }
    char *msg = g_strdup_printf(_("%u access points"), visible);
    app_show_status(app, msg);
    g_free(msg);
    ncs_ap_info_list_free(aps);

    GtkWidget *tl = timeline_area(app);
    GtkWidget *ch = channel_area(app);
    if (tl) {
        gtk_widget_queue_draw(tl);
    }
    if (ch) {
        gtk_widget_queue_draw(ch);
    }
    ui_scanner_refresh_legend(app);
}

static void on_auto_rescan_toggled(GtkCheckButton *btn, gpointer user_data) {
    AppState *app = user_data;
    app->prefs.auto_rescan = gtk_check_button_get_active(btn);
    app_persist_all(app);
}

static void on_show_signal(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    GtkWidget *stack = chart_stack(app);
    gtk_stack_set_visible_child_name(GTK_STACK(stack), "signal");
    GtkWidget *sig = g_object_get_data(G_OBJECT(app->scanner_page), "btn-signal");
    GtkWidget *ch = g_object_get_data(G_OBJECT(app->scanner_page), "btn-channel");
    gtk_widget_add_css_class(sig, "ncs-nav-active");
    gtk_widget_remove_css_class(ch, "ncs-nav-active");
}

static void on_show_channel(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    GtkWidget *stack = chart_stack(app);
    gtk_stack_set_visible_child_name(GTK_STACK(stack), "channel");
    GtkWidget *sig = g_object_get_data(G_OBJECT(app->scanner_page), "btn-signal");
    GtkWidget *ch = g_object_get_data(G_OBJECT(app->scanner_page), "btn-channel");
    gtk_widget_add_css_class(ch, "ncs-nav-active");
    gtk_widget_remove_css_class(sig, "ncs-nav-active");
}

static void update_band_buttons(AppState *app) {
    static const char *ids[] = {"band-all", "band-24", "band-5", "band-6", "band-245", NULL};
    for (int i = 0; ids[i]; i++) {
        GtkWidget *b = g_object_get_data(G_OBJECT(app->scanner_page), ids[i]);
        if (!b) {
            continue;
        }
        if (i == app->scanner_band) {
            gtk_widget_add_css_class(b, "ncs-nav-active");
        } else {
            gtk_widget_remove_css_class(b, "ncs-nav-active");
        }
    }
}

static void on_band_clicked(GtkButton *btn, gpointer user_data) {
    AppState *app = user_data;
    int band = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "band"));
    app->scanner_band = band;
    update_band_buttons(app);
    ui_scanner_reload(app);
}

static GtkWidget *band_btn(AppState *app, const char *label, int band, const char *key) {
    GtkWidget *btn = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(btn, "ncs-view-btn");
    g_object_set_data(G_OBJECT(btn), "band", GINT_TO_POINTER(band));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_band_clicked), app);
    g_object_set_data(G_OBJECT(app->scanner_page), key, btn);
    return btn;
}

GtkWidget *ui_scanner_build(AppState *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_start(page, 24);
    gtk_widget_set_margin_end(page, 24);
    gtk_widget_set_margin_top(page, 16);
    gtk_widget_set_margin_bottom(page, 16);
    app->scanner_page = page;
    app->scanner_band = NCS_BAND_ALL;

    GtkWidget *tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(tools, "ncs-chip-bar");
    gtk_widget_set_margin_bottom(tools, 8);

    GtkWidget *icon = gtk_image_new_from_icon_name("network-wireless-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 22);
    gtk_box_append(GTK_BOX(tools), icon);

    GtkWidget *title = gtk_label_new(_("Wi-Fi Scan"));
    gtk_widget_add_css_class(title, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_box_append(GTK_BOX(tools), title);

    GtkWidget *spacer = gtk_label_new("");
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(tools), spacer);

    GtkWidget *toggle = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(toggle, "ncs-nav");
    GtkWidget *btn_sig = gtk_button_new();
    GtkWidget *sig_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(sig_box),
                   gtk_image_new_from_icon_name("utilities-system-monitor-symbolic"));
    gtk_box_append(GTK_BOX(sig_box), gtk_label_new(_("Signal")));
    gtk_button_set_child(GTK_BUTTON(btn_sig), sig_box);
    gtk_widget_add_css_class(btn_sig, "ncs-chart-btn");
    gtk_widget_add_css_class(btn_sig, "flat");
    gtk_widget_add_css_class(btn_sig, "ncs-nav-active");

    GtkWidget *btn_ch = gtk_button_new();
    GtkWidget *ch_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(ch_box), gtk_image_new_from_icon_name("view-continuous-symbolic"));
    gtk_box_append(GTK_BOX(ch_box), gtk_label_new(_("Channel")));
    gtk_button_set_child(GTK_BUTTON(btn_ch), ch_box);
    gtk_widget_add_css_class(btn_ch, "ncs-chart-btn");
    gtk_widget_add_css_class(btn_ch, "flat");

    g_signal_connect(btn_sig, "clicked", G_CALLBACK(on_show_signal), app);
    g_signal_connect(btn_ch, "clicked", G_CALLBACK(on_show_channel), app);
    gtk_box_append(GTK_BOX(toggle), btn_sig);
    gtk_box_append(GTK_BOX(toggle), btn_ch);
    gtk_box_append(GTK_BOX(tools), toggle);

    GtkWidget *auto_scan = gtk_check_button_new_with_label(_("Auto-rescan"));
    gtk_widget_add_css_class(auto_scan, "ncs-check");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(auto_scan), app->prefs.auto_rescan);
    g_signal_connect(auto_scan, "toggled", G_CALLBACK(on_auto_rescan_toggled), app);
    gtk_box_append(GTK_BOX(tools), auto_scan);
    gtk_box_append(GTK_BOX(page), tools);

    GtkWidget *bands = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(bands, "ncs-nav");
    gtk_widget_add_css_class(bands, "ncs-scanner-bands");
    gtk_widget_set_margin_bottom(bands, 8);
    GtkWidget *band_lab = gtk_label_new(_("Band:"));
    gtk_widget_add_css_class(band_lab, "ncs-muted");
    gtk_box_append(GTK_BOX(bands), band_lab);
    gtk_box_append(GTK_BOX(bands), band_btn(app, _("All"), NCS_BAND_ALL, "band-all"));
    gtk_box_append(GTK_BOX(bands), band_btn(app, "2.4", NCS_BAND_24, "band-24"));
    gtk_box_append(GTK_BOX(bands), band_btn(app, "5", NCS_BAND_5, "band-5"));
    gtk_box_append(GTK_BOX(bands), band_btn(app, "6", NCS_BAND_6, "band-6"));
    gtk_box_append(GTK_BOX(bands), band_btn(app, _("2.4+5"), NCS_BAND_24_5, "band-245"));
    gtk_box_append(GTK_BOX(page), bands);
    update_band_buttons(app);

    GtkWidget *empty = gtk_label_new("");
    gtk_widget_add_css_class(empty, "ncs-muted");
    gtk_box_append(GTK_BOX(page), empty);

    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(panel, "ncs-panel");
    gtk_widget_set_vexpand(panel, TRUE);
    gtk_widget_set_hexpand(panel, TRUE);

    GtkWidget *stack = gtk_stack_new();
    gtk_stack_set_vhomogeneous(GTK_STACK(stack), FALSE);
    gtk_stack_set_hhomogeneous(GTK_STACK(stack), FALSE);
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_widget_set_hexpand(stack, TRUE);

    GtkWidget *timeline = gtk_drawing_area_new();
    gtk_widget_set_hexpand(timeline, TRUE);
    gtk_widget_set_vexpand(timeline, TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(timeline), ui_scanner_draw_timeline, app, NULL);
    gtk_stack_add_named(GTK_STACK(stack), timeline, "signal");

    GtkWidget *channel = gtk_drawing_area_new();
    gtk_widget_set_hexpand(channel, TRUE);
    gtk_widget_set_vexpand(channel, TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(channel), ui_scanner_draw_channel, app, NULL);
    gtk_stack_add_named(GTK_STACK(stack), channel, "channel");

    gtk_box_append(GTK_BOX(panel), stack);

    GtkWidget *legend = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_add_css_class(legend, "ncs-scanner-legend");
    gtk_widget_set_margin_top(legend, 4);
    gtk_box_append(GTK_BOX(panel), legend);

    gtk_box_append(GTK_BOX(page), panel);

    g_object_set_data(G_OBJECT(page), "timeline", timeline);
    g_object_set_data(G_OBJECT(page), "channel", channel);
    g_object_set_data(G_OBJECT(page), "chart-stack", stack);
    g_object_set_data(G_OBJECT(page), "empty", empty);
    g_object_set_data(G_OBJECT(page), "legend", legend);
    g_object_set_data(G_OBJECT(page), "btn-signal", btn_sig);
    g_object_set_data(G_OBJECT(page), "btn-channel", btn_ch);
    return page;
}
