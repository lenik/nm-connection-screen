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

enum {
    NCS_BAND_ALL = 0,
    NCS_BAND_24 = 1,
    NCS_BAND_5 = 2,
    NCS_BAND_6 = 3,
    NCS_BAND_24_5 = 4,
};

typedef struct {
    double r, g, b;
} NcsColor;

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

static NcsColor color_for_key(const char *key) {
    guint h = g_str_hash(key ? key : "");
    NcsColor c = {
        .r = 0.20 + ((h >> 0) & 0xff) / 320.0,
        .g = 0.25 + ((h >> 8) & 0xff) / 320.0,
        .b = 0.30 + ((h >> 16) & 0xff) / 320.0,
    };
    if (c.r > 0.92) {
        c.r = 0.92;
    }
    if (c.g > 0.92) {
        c.g = 0.92;
    }
    if (c.b > 0.92) {
        c.b = 0.92;
    }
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

static GtkWidget *legend_box(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->scanner_page), "legend"));
}

static gboolean band_matches(int filter, const char *band) {
    const char *b = band && *band ? band : "2.4";
    switch (filter) {
    case NCS_BAND_24:
        return strcmp(b, "2.4") == 0;
    case NCS_BAND_5:
        return strcmp(b, "5") == 0;
    case NCS_BAND_6:
        return strcmp(b, "6") == 0;
    case NCS_BAND_24_5:
        return strcmp(b, "2.4") == 0 || strcmp(b, "5") == 0;
    case NCS_BAND_ALL:
    default:
        return TRUE;
    }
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
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, 4, top + 11);
    cairo_show_text(cr, "-40 dBm");
    cairo_move_to(cr, 4, (top + bottom) / 2 + 4);
    cairo_show_text(cr, "-70 dBm");
    cairo_move_to(cr, 2, bottom);
    cairo_show_text(cr, "-100 dBm");
}

static double dbm_to_y(gint8 dbm, double top, double bottom) {
    double norm = (dbm + 100) / 60.0;
    if (norm < 0) {
        norm = 0;
    }
    if (norm > 1) {
        norm = 1;
    }
    return bottom - norm * (bottom - top);
}

/* Catmull-Rom → cubic Bezier for smooth traces (not stepped). */
static void stroke_smooth_series(cairo_t *cr, GArray *arr, int width, double top, double bottom) {
    if (!arr || arr->len < 2) {
        return;
    }
    guint n = arr->len;
    double xs[NCS_SERIES_LEN];
    double ys[NCS_SERIES_LEN];
    for (guint i = 0; i < n; i++) {
        double t = (double)i / (double)(NCS_SERIES_LEN - 1);
        xs[i] = 48 + t * (width - 64);
        ys[i] = dbm_to_y(g_array_index(arr, gint8, i), top, bottom);
    }
    cairo_move_to(cr, xs[0], ys[0]);
    if (n == 2) {
        cairo_line_to(cr, xs[1], ys[1]);
        cairo_stroke(cr);
        return;
    }
    for (guint i = 0; i + 1 < n; i++) {
        double x0 = xs[i > 0 ? i - 1 : i];
        double y0 = ys[i > 0 ? i - 1 : i];
        double x1 = xs[i];
        double y1 = ys[i];
        double x2 = xs[i + 1];
        double y2 = ys[i + 1];
        double x3 = xs[i + 2 < n ? i + 2 : i + 1];
        double y3 = ys[i + 2 < n ? i + 2 : i + 1];
        double c1x = x1 + (x2 - x0) / 6.0;
        double c1y = y1 + (y2 - y0) / 6.0;
        double c2x = x2 - (x3 - x1) / 6.0;
        double c2y = y2 - (y3 - y1) / 6.0;
        cairo_curve_to(cr, c1x, c1y, c2x, c2y, x2, y2);
    }
    cairo_stroke(cr);
}

static void refresh_legend(AppState *app) {
    GtkWidget *box = legend_box(app);
    if (!box) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(box);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(box), child);
        child = next;
    }

    GtkWidget *title = gtk_label_new(_("Legend — each color is one AP (SSID / dBm)"));
    gtk_widget_add_css_class(title, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_box_append(GTK_BOX(box), title);

    if (!app->signal_series) {
        return;
    }

    typedef struct {
        const char *bssid;
        const char *ssid;
        gint8 last;
        NcsColor c;
    } Leg;
    GArray *legs = g_array_new(FALSE, FALSE, sizeof(Leg));
    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, app->signal_series);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        NcsSignalSeries *s = value;
        if (!s->samples || s->samples->len == 0) {
            continue;
        }
        Leg L = {
            .bssid = key,
            .ssid = s->ssid,
            .last = g_array_index(s->samples, gint8, s->samples->len - 1),
            .c = color_for_key(key),
        };
        g_array_append_val(legs, L);
    }
    for (guint i = 0; i + 1 < legs->len; i++) {
        for (guint j = i + 1; j < legs->len; j++) {
            Leg *a = &g_array_index(legs, Leg, i);
            Leg *b = &g_array_index(legs, Leg, j);
            if (a->last < b->last) {
                Leg tmp = *a;
                *a = *b;
                *b = tmp;
            }
        }
    }

    GtkWidget *flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 4);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 4);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 12);
    guint shown = 0;
    for (guint i = 0; i < legs->len && shown < 12; i++) {
        Leg *L = &g_array_index(legs, Leg, i);
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        char *dot = g_strdup_printf("<span foreground=\"#%02x%02x%02x\">●</span>",
                                    (int)(L->c.r * 255), (int)(L->c.g * 255), (int)(L->c.b * 255));
        GtkWidget *mark = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(mark), dot);
        g_free(dot);
        const char *label = (L->ssid && *L->ssid) ? L->ssid : L->bssid;
        char *txt = g_strdup_printf("%s  %d dBm", label, (int)L->last);
        GtkWidget *lab = gtk_label_new(txt);
        gtk_label_set_ellipsize(GTK_LABEL(lab), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(lab), 22);
        g_free(txt);
        gtk_box_append(GTK_BOX(row), mark);
        gtk_box_append(GTK_BOX(row), lab);
        gtk_flow_box_append(GTK_FLOW_BOX(flow), row);
        shown++;
    }
    gtk_box_append(GTK_BOX(box), flow);
    g_array_free(legs, TRUE);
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
        if (!band_matches(app->scanner_band, ap->band)) {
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
    refresh_legend(app);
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
        NcsSignalSeries *s = value;
        if (!s->samples || s->samples->len < 2) {
            continue;
        }
        NcsColor c = color_for_key(bssid);
        gboolean selected = app->selected_bssid && strcmp(app->selected_bssid, bssid) == 0;
        cairo_set_source_rgba(cr, c.r, c.g, c.b, selected ? 1.0 : 0.7);
        cairo_set_line_width(cr, selected ? 2.8 : 1.7);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        stroke_smooth_series(cr, s->samples, width, top, bottom);
    }
}

static double channel_x_for_band(guint channel, const char *band, int width, int filter) {
    double usable = width - 64.0;
    double base = 48.0;
    if (filter == NCS_BAND_24) {
        return base + ((channel - 1) / 13.0) * usable;
    }
    if (filter == NCS_BAND_5) {
        return base + ((channel - 36) / 165.0) * usable;
    }
    if (filter == NCS_BAND_6) {
        return base + ((channel - 1) / 233.0) * usable;
    }
    if (filter == NCS_BAND_24_5) {
        double half = usable / 2.0;
        if (band && strcmp(band, "5") == 0) {
            return base + half + ((channel - 36) / 165.0) * half;
        }
        return base + ((channel - 1) / 13.0) * half;
    }
    /* all: three bands */
    double third = usable / 3.0;
    if (band && strcmp(band, "5") == 0) {
        return base + third + ((channel - 36) / 165.0) * third;
    }
    if (band && strcmp(band, "6") == 0) {
        return base + 2 * third + ((channel - 1) / 233.0) * third;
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
    double usable = width - 64.0;
    if (app->scanner_band == NCS_BAND_24) {
        cairo_move_to(cr, 48 + usable * 0.4, height - 12);
        cairo_show_text(cr, "2.4 GHz");
    } else if (app->scanner_band == NCS_BAND_5) {
        cairo_move_to(cr, 48 + usable * 0.4, height - 12);
        cairo_show_text(cr, "5 GHz");
    } else if (app->scanner_band == NCS_BAND_6) {
        cairo_move_to(cr, 48 + usable * 0.4, height - 12);
        cairo_show_text(cr, "6 GHz");
    } else if (app->scanner_band == NCS_BAND_24_5) {
        cairo_move_to(cr, 48 + usable * 0.15, height - 12);
        cairo_show_text(cr, "2.4 GHz");
        cairo_move_to(cr, 48 + usable * 0.65, height - 12);
        cairo_show_text(cr, "5 GHz");
    } else {
        double third = usable / 3.0;
        cairo_move_to(cr, 48 + third * 0.25, height - 12);
        cairo_show_text(cr, "2.4 GHz");
        cairo_move_to(cr, 48 + third * 1.25, height - 12);
        cairo_show_text(cr, "5 GHz");
        cairo_move_to(cr, 48 + third * 2.25, height - 12);
        cairo_show_text(cr, "6 GHz");
    }

    GPtrArray *aps = ncs_nm_backend_list_access_points(app->nm);
    for (guint i = 0; i < aps->len; i++) {
        NcsApInfo *ap = g_ptr_array_index(aps, i);
        if (!ap->bssid || ap->channel == 0) {
            continue;
        }
        if (!band_matches(app->scanner_band, ap->band)) {
            continue;
        }
        NcsColor c = color_for_key(ap->bssid);
        gboolean selected = app->selected_bssid && strcmp(app->selected_bssid, ap->bssid) == 0;
        double cx = channel_x_for_band(ap->channel, ap->band, width, app->scanner_band);
        double peak = dbm_to_y(ap->strength_dbm, top, bottom);
        /* Wider lobe ≈ Wi-Fi channel occupancy (~20 MHz) for a more continuous shape. */
        double half = 28.0;
        cairo_set_source_rgba(cr, c.r, c.g, c.b, selected ? 0.45 : 0.22);
        cairo_move_to(cr, cx - half, bottom);
        cairo_curve_to(cr, cx - half * 0.55, bottom, cx - half * 0.45, peak, cx, peak);
        cairo_curve_to(cr, cx + half * 0.45, peak, cx + half * 0.55, bottom, cx + half, bottom);
        cairo_close_path(cr);
        cairo_fill(cr);

        cairo_set_source_rgba(cr, c.r, c.g, c.b, selected ? 1.0 : 0.8);
        cairo_set_line_width(cr, selected ? 2.2 : 1.2);
        cairo_move_to(cr, cx - half, bottom);
        cairo_curve_to(cr, cx - half * 0.55, bottom, cx - half * 0.45, peak, cx, peak);
        cairo_curve_to(cr, cx + half * 0.45, peak, cx + half * 0.55, bottom, cx + half, bottom);
        cairo_stroke(cr);

        if (selected || ap->active) {
            cairo_set_font_size(cr, 11);
            cairo_move_to(cr, cx - 24, peak - 6);
            cairo_show_text(cr, ap->ssid ? ap->ssid : ap->bssid);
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
        gtk_label_set_text(GTK_LABEL(empty), _("No Wi-Fi device detected."));
        gtk_widget_set_visible(empty, TRUE);
    } else {
        gtk_widget_set_visible(empty, FALSE);
    }

    GPtrArray *aps = ncs_nm_backend_list_access_points(app->nm);
    guint visible = 0;
    for (guint i = 0; i < aps->len; i++) {
        NcsApInfo *ap = g_ptr_array_index(aps, i);
        if (band_matches(app->scanner_band, ap->band)) {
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
    refresh_legend(app);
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

    GtkWidget *auto_scan = gtk_check_button_new_with_label(_("Auto-rescan"));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(auto_scan), app->prefs.auto_rescan);
    g_signal_connect(auto_scan, "toggled", G_CALLBACK(on_auto_rescan_toggled), app);
    gtk_box_append(GTK_BOX(tools), auto_scan);
    gtk_box_append(GTK_BOX(page), tools);

    GtkWidget *bands = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(bands, "ncs-nav");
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

    GtkWidget *legend = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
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
