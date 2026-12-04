/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include <bas/locale/i18n.h>

#include <math.h>
#include <string.h>

#define NCS_SERIES_LEN 60

typedef struct {
    double r, g, b;
} NcsColor;

static NcsColor color_for_key(const char *key) {
    guint h = g_str_hash(key);
    NcsColor c = {
        .r = 0.25 + ((h >> 0) & 0xff) / 400.0,
        .g = 0.30 + ((h >> 8) & 0xff) / 400.0,
        .b = 0.35 + ((h >> 16) & 0xff) / 400.0,
    };
    return c;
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

static void ensure_series(AppState *app, const char *bssid) {
    if (!app->signal_series) {
        app->signal_series =
            g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_array_unref);
    }
    if (!g_hash_table_contains(app->signal_series, bssid)) {
        GArray *arr = g_array_new(FALSE, FALSE, sizeof(gint8));
        g_hash_table_insert(app->signal_series, g_strdup(bssid), arr);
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
        ensure_series(app, ap->bssid);
        GArray *arr = g_hash_table_lookup(app->signal_series, ap->bssid);
        gint8 v = ap->strength_dbm;
        g_array_append_val(arr, v);
        if (arr->len > NCS_SERIES_LEN) {
            g_array_remove_range(arr, 0, arr->len - NCS_SERIES_LEN);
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
}

static void draw_grid(cairo_t *cr, int w, int h, double top, double bottom) {
    (void)h;
    cairo_set_source_rgba(cr, 0.4, 0.45, 0.5, 0.25);
    cairo_set_line_width(cr, 1.0);
    for (int i = 0; i <= 4; i++) {
        double y = top + (bottom - top) * i / 4.0;
        cairo_move_to(cr, 48, y);
        cairo_line_to(cr, w - 16, y);
        cairo_stroke(cr);
    }
    cairo_set_source_rgba(cr, 0.35, 0.4, 0.45, 0.95);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12);
    cairo_move_to(cr, 6, top + 12);
    cairo_show_text(cr, "-40");
    cairo_move_to(cr, 6, (top + bottom) / 2);
    cairo_show_text(cr, "-70");
    cairo_move_to(cr, 4, bottom);
    cairo_show_text(cr, "-100");
}

static void on_draw_timeline(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                             gpointer user_data) {
    (void)area;
    AppState *app = user_data;
    cairo_set_source_rgb(cr, 0.99, 0.99, 1.0);
    cairo_paint(cr);

    double top = 20, bottom = height - 24;
    if (bottom <= top + 20) {
        return;
    }
    draw_grid(cr, width, height, top, bottom);

    if (!app->signal_series) {
        return;
    }

    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, app->signal_series);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        const char *bssid = key;
        GArray *arr = value;
        if (arr->len < 2) {
            continue;
        }
        NcsColor c = color_for_key(bssid);
        gboolean selected = app->selected_bssid && strcmp(app->selected_bssid, bssid) == 0;
        cairo_set_source_rgba(cr, c.r, c.g, c.b, selected ? 1.0 : 0.55);
        cairo_set_line_width(cr, selected ? 3.0 : 1.6);
        for (guint i = 0; i < arr->len; i++) {
            gint8 dbm = g_array_index(arr, gint8, i);
            double t = (double)i / (double)(NCS_SERIES_LEN - 1);
            double x = 48 + t * (width - 64);
            double norm = (dbm + 100) / 60.0;
            if (norm < 0) {
                norm = 0;
            }
            if (norm > 1) {
                norm = 1;
            }
            double y = bottom - norm * (bottom - top);
            if (i == 0) {
                cairo_move_to(cr, x, y);
            } else {
                cairo_line_to(cr, x, y);
            }
        }
        cairo_stroke(cr);
    }
}

static double channel_x(guint channel, const char *band, int width) {
    double third = (width - 64) / 3.0;
    double base = 48;
    if (band && strcmp(band, "5") == 0) {
        base += third;
        return base + ((channel - 36) / 165.0) * third;
    }
    if (band && strcmp(band, "6") == 0) {
        base += 2 * third;
        return base + ((channel - 1) / 233.0) * third;
    }
    return base + ((channel - 1) / 13.0) * third;
}

static void on_draw_channel(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                            gpointer user_data) {
    (void)area;
    AppState *app = user_data;
    cairo_set_source_rgb(cr, 0.99, 0.99, 1.0);
    cairo_paint(cr);

    double top = 24, bottom = height - 36;
    if (bottom <= top + 20) {
        return;
    }
    draw_grid(cr, width, height, top, bottom);

    cairo_set_source_rgba(cr, 0.3, 0.35, 0.4, 0.95);
    cairo_set_font_size(cr, 13);
    double third = (width - 64) / 3.0;
    cairo_move_to(cr, 48 + third * 0.3, height - 12);
    cairo_show_text(cr, "2.4 GHz");
    cairo_move_to(cr, 48 + third * 1.3, height - 12);
    cairo_show_text(cr, "5 GHz");
    cairo_move_to(cr, 48 + third * 2.3, height - 12);
    cairo_show_text(cr, "6 GHz");

    GPtrArray *aps = ncs_nm_backend_list_access_points(app->nm);
    for (guint i = 0; i < aps->len; i++) {
        NcsApInfo *ap = g_ptr_array_index(aps, i);
        if (!ap->bssid || ap->channel == 0) {
            continue;
        }
        NcsColor c = color_for_key(ap->bssid);
        gboolean selected = app->selected_bssid && strcmp(app->selected_bssid, ap->bssid) == 0;
        double cx = channel_x(ap->channel, ap->band, width);
        double norm = (ap->strength_dbm + 100) / 60.0;
        if (norm < 0.05) {
            norm = 0.05;
        }
        if (norm > 1) {
            norm = 1;
        }
        double peak = bottom - norm * (bottom - top);
        double half = 22.0;
        cairo_set_source_rgba(cr, c.r, c.g, c.b, selected ? 0.5 : 0.24);
        cairo_move_to(cr, cx - half, bottom);
        cairo_curve_to(cr, cx - half * 0.4, bottom, cx - half * 0.3, peak, cx, peak);
        cairo_curve_to(cr, cx + half * 0.3, peak, cx + half * 0.4, bottom, cx + half, bottom);
        cairo_close_path(cr);
        cairo_fill(cr);

        cairo_set_source_rgba(cr, c.r, c.g, c.b, selected ? 1.0 : 0.75);
        cairo_set_line_width(cr, selected ? 2.2 : 1.1);
        cairo_move_to(cr, cx - half, bottom);
        cairo_curve_to(cr, cx - half * 0.4, bottom, cx - half * 0.3, peak, cx, peak);
        cairo_curve_to(cr, cx + half * 0.3, peak, cx + half * 0.4, bottom, cx + half, bottom);
        cairo_stroke(cr);

        if (selected || ap->active) {
            cairo_set_font_size(cr, 11);
            cairo_move_to(cr, cx - 24, peak - 6);
            cairo_show_text(cr, ap->ssid);
        }
    }
    ncs_ap_info_list_free(aps);
}

void ui_scanner_reload(AppState *app) {
    if (!app->scanner_page) {
        return;
    }

    gboolean has_wifi = ncs_nm_backend_has_wifi(app->nm);
    GtkWidget *empty = empty_label(app);
    if (!has_wifi) {
        gtk_label_set_text(GTK_LABEL(empty), "No Wi-Fi device detected.");
        gtk_widget_set_visible(empty, TRUE);
    } else {
        gtk_widget_set_visible(empty, FALSE);
    }

    GPtrArray *aps = ncs_nm_backend_list_access_points(app->nm);
    char *msg = g_strdup_printf("%u access points", aps->len);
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

GtkWidget *ui_scanner_build(AppState *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_start(page, 24);
    gtk_widget_set_margin_end(page, 24);
    gtk_widget_set_margin_top(page, 16);
    gtk_widget_set_margin_bottom(page, 16);

    GtkWidget *tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(tools, "ncs-chip-bar");
    gtk_widget_set_margin_bottom(tools, 12);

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
    gtk_box_append(GTK_BOX(sig_box), gtk_image_new_from_icon_name("utilities-system-monitor-symbolic"));
    gtk_box_append(GTK_BOX(sig_box), gtk_label_new(_("Signal")));
    gtk_button_set_child(GTK_BUTTON(btn_sig), sig_box);
    gtk_widget_add_css_class(btn_sig, "ncs-nav-active");

    GtkWidget *btn_ch = gtk_button_new();
    GtkWidget *ch_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(ch_box), gtk_image_new_from_icon_name("view-continuous-symbolic"));
    gtk_box_append(GTK_BOX(ch_box), gtk_label_new(_("Channel")));
    gtk_button_set_child(GTK_BUTTON(btn_ch), ch_box);

    g_signal_connect(btn_sig, "clicked", G_CALLBACK(on_show_signal), app);
    g_signal_connect(btn_ch, "clicked", G_CALLBACK(on_show_channel), app);
    gtk_box_append(GTK_BOX(toggle), btn_sig);
    gtk_box_append(GTK_BOX(toggle), btn_ch);
    gtk_box_append(GTK_BOX(tools), toggle);

    GtkWidget *auto_scan = gtk_check_button_new_with_label("Auto-rescan");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(auto_scan), app->prefs.auto_rescan);
    g_signal_connect(auto_scan, "toggled", G_CALLBACK(on_auto_rescan_toggled), app);
    gtk_box_append(GTK_BOX(tools), auto_scan);
    gtk_box_append(GTK_BOX(page), tools);

    GtkWidget *empty = gtk_label_new("");
    gtk_widget_add_css_class(empty, "ncs-muted");
    gtk_box_append(GTK_BOX(page), empty);

    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(panel, "ncs-panel");
    gtk_widget_set_vexpand(panel, TRUE);
    gtk_widget_set_hexpand(panel, TRUE);

    GtkWidget *stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_widget_set_hexpand(stack, TRUE);

    GtkWidget *timeline = gtk_drawing_area_new();
    gtk_widget_set_hexpand(timeline, TRUE);
    gtk_widget_set_vexpand(timeline, TRUE);
    gtk_widget_set_size_request(timeline, -1, 280);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(timeline), on_draw_timeline, app, NULL);
    gtk_stack_add_named(GTK_STACK(stack), timeline, "signal");

    GtkWidget *channel = gtk_drawing_area_new();
    gtk_widget_set_hexpand(channel, TRUE);
    gtk_widget_set_vexpand(channel, TRUE);
    gtk_widget_set_size_request(channel, -1, 280);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(channel), on_draw_channel, app, NULL);
    gtk_stack_add_named(GTK_STACK(stack), channel, "channel");

    gtk_box_append(GTK_BOX(panel), stack);
    gtk_box_append(GTK_BOX(page), panel);

    g_object_set_data(G_OBJECT(page), "timeline", timeline);
    g_object_set_data(G_OBJECT(page), "channel", channel);
    g_object_set_data(G_OBJECT(page), "chart-stack", stack);
    g_object_set_data(G_OBJECT(page), "empty", empty);
    g_object_set_data(G_OBJECT(page), "btn-signal", btn_sig);
    g_object_set_data(G_OBJECT(page), "btn-channel", btn_ch);
    app->scanner_page = page;
    return page;
}
