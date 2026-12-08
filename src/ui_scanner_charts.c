/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_scanner_charts.h"
#include "theme.h"

#include <bas/locale/i18n.h>

#include <stdio.h>
#include <string.h>

typedef struct {
    double r, g, b;
} NcsColor;

static gboolean parse_hex_rgb(const char *hex, NcsColor *out) {
    unsigned int r = 0, g = 0, b = 0;
    if (!hex || sscanf(hex, "#%02x%02x%02x", &r, &g, &b) != 3) {
        return FALSE;
    }
    out->r = r / 255.0;
    out->g = g / 255.0;
    out->b = b / 255.0;
    return TRUE;
}

static const NcsTheme *scanner_theme(AppState *app) {
    return ncs_theme_find(app && app->prefs.theme ? app->prefs.theme : NULL);
}

static NcsColor color_for_key(AppState *app, const char *key) {
    const NcsTheme *theme = scanner_theme(app);
    guint h = g_str_hash(key ? key : "");
    double lift = theme && theme->dark ? 0.35 : 0.15;
    NcsColor c = {
        .r = lift + ((h >> 0) & 0xff) / 380.0,
        .g = lift + ((h >> 8) & 0xff) / 380.0,
        .b = lift + ((h >> 16) & 0xff) / 380.0,
    };
    if (c.r > 0.95) {
        c.r = 0.95;
    }
    if (c.g > 0.95) {
        c.g = 0.95;
    }
    if (c.b > 0.95) {
        c.b = 0.95;
    }
    return c;
}

static void fill_chart_bg(cairo_t *cr, AppState *app) {
    NcsColor bg = {.r = 0.99, .g = 0.99, .b = 1.0};
    const NcsTheme *theme = scanner_theme(app);
    if (theme) {
        parse_hex_rgb(theme->bg, &bg);
    }
    cairo_set_source_rgb(cr, bg.r, bg.g, bg.b);
    cairo_paint(cr);
}

static GtkWidget *legend_box(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->scanner_page), "legend"));
}

gboolean ui_scanner_band_matches(int filter, const char *band) {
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

static void draw_grid(cairo_t *cr, AppState *app, int w, int h, double top, double bottom) {
    (void)h;
    NcsColor grid = {.r = 0.4, .g = 0.45, .b = 0.5};
    NcsColor ink = {.r = 0.35, .g = 0.4, .b = 0.45};
    const NcsTheme *theme = scanner_theme(app);
    if (theme) {
        parse_hex_rgb(theme->border, &grid);
        parse_hex_rgb(theme->muted, &ink);
    }
    cairo_set_source_rgba(cr, grid.r, grid.g, grid.b, 0.35);
    cairo_set_line_width(cr, 1.0);
    for (int i = 0; i <= 4; i++) {
        double y = top + (bottom - top) * i / 4.0;
        cairo_move_to(cr, 48, y);
        cairo_line_to(cr, w - 16, y);
        cairo_stroke(cr);
    }
    cairo_set_source_rgba(cr, ink.r, ink.g, ink.b, 0.95);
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

void ui_scanner_refresh_legend(AppState *app) {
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
            .c = color_for_key(app, key),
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
        gtk_widget_add_css_class(lab, "ncs-muted");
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

void ui_scanner_draw_timeline(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                              gpointer user_data) {
    (void)area;
    AppState *app = user_data;
    fill_chart_bg(cr, app);

    double top = 20, bottom = height - 24;
    if (bottom <= top + 20) {
        return;
    }
    draw_grid(cr, app, width, height, top, bottom);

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
        NcsColor c = color_for_key(app, bssid);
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

void ui_scanner_draw_channel(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                             gpointer user_data) {
    (void)area;
    AppState *app = user_data;
    fill_chart_bg(cr, app);

    double top = 24, bottom = height - 36;
    if (bottom <= top + 20) {
        return;
    }
    draw_grid(cr, app, width, height, top, bottom);

    NcsColor label = {.r = 0.3, .g = 0.35, .b = 0.4};
    const NcsTheme *theme = scanner_theme(app);
    if (theme) {
        parse_hex_rgb(theme->ink, &label);
    }
    cairo_set_source_rgba(cr, label.r, label.g, label.b, 0.95);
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
        if (!ui_scanner_band_matches(app->scanner_band, ap->band)) {
            continue;
        }
        NcsColor c = color_for_key(app, ap->bssid);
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
