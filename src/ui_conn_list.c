/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_connections_private.h"
#include "bridge_util.h"
#include "paths.h"

#include <bas/locale/i18n.h>

#include <string.h>

static GtkWidget *find_sort_header(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "sort-header"));
}

/* Column header is "802.11"; cells show the letter/suffix only (ac, ax, …). */
static const char *wifi_std_cell_text(const char *std) {
    if (!std || !*std) {
        return "—";
    }
    if (g_str_has_prefix(std, "802.11")) {
        const char *rest = std + 6;
        return *rest ? rest : "—";
    }
    /* Also strip a mistyped/partial "802.1" prefix if present. */
    if (g_str_has_prefix(std, "802.1") && !g_str_has_prefix(std, "802.11")) {
        const char *rest = std + 5;
        return *rest ? rest : "—";
    }
    return std;
}

/* Shared list column default widths so headers and cells line up. */
enum {
    NCS_LIST_ICON_W = 36,
    NCS_LIST_NAME_MIN_W = 96,
    NCS_LIST_TYPE_W = 100,
    NCS_LIST_SCOPE_W = 110,
    NCS_LIST_STATE_W = 110,
    NCS_LIST_SIGNAL_W = 56,
    NCS_LIST_PHY_W = 56,
    NCS_LIST_RATE_W = 88,
    NCS_LIST_RECENT_W = 100,
    NCS_LIST_USES_W = 56,
    NCS_LIST_COL_GAP = 6,
    NCS_LIST_COL_MIN_W = 36,
};

static const int list_col_defaults[NCS_LIST_COL_COUNT] = {
    [NCS_LIST_COL_ICON] = NCS_LIST_ICON_W,
    [NCS_LIST_COL_NAME] = NCS_LIST_NAME_MIN_W,
    [NCS_LIST_COL_TYPE] = NCS_LIST_TYPE_W,
    [NCS_LIST_COL_SCOPE] = NCS_LIST_SCOPE_W,
    [NCS_LIST_COL_STATE] = NCS_LIST_STATE_W,
    [NCS_LIST_COL_SIGNAL] = NCS_LIST_SIGNAL_W,
    [NCS_LIST_COL_PHY] = NCS_LIST_PHY_W,
    [NCS_LIST_COL_RATE] = NCS_LIST_RATE_W,
    [NCS_LIST_COL_RECENT] = NCS_LIST_RECENT_W,
    [NCS_LIST_COL_USES] = NCS_LIST_USES_W,
};

static int list_col_w(AppState *app, int col) {
    int def = (col >= 0 && col < NCS_LIST_COL_COUNT) ? list_col_defaults[col] : NCS_LIST_COL_MIN_W;
    int w = (app && col >= 0 && col < NCS_LIST_COL_COUNT) ? app->list_col_width[col] : 0;
    if (w <= 0) {
        w = def;
    }
    if (w < NCS_LIST_COL_MIN_W) {
        w = NCS_LIST_COL_MIN_W;
    }
    return w;
}

static const char *selected_group(AppState *app) {
    return app && app->selected_group_id ? app->selected_group_id : "wireless";
}

static gboolean show_scope_column(AppState *app) {
    return strcmp(selected_group(app), "bridge") == 0;
}

static gboolean show_signal_column(AppState *app) {
    const char *sel = selected_group(app);
    return strcmp(sel, "wireless") == 0 || strcmp(sel, "bluetooth") == 0;
}

static gboolean show_phy_column(AppState *app) {
    return strcmp(selected_group(app), "wireless") == 0;
}

static gboolean show_rate_column(AppState *app) {
    /* Bandwidth is useful for Wi-Fi / wired links; hide on bridge (Scope instead). */
    return strcmp(selected_group(app), "bridge") != 0;
}

static guint list_visible_mask(AppState *app) {
    guint m = 0;
    if (show_scope_column(app)) {
        m |= 1u << 0;
    }
    if (show_signal_column(app)) {
        m |= 1u << 1;
    }
    if (show_phy_column(app)) {
        m |= 1u << 2;
    }
    if (show_rate_column(app)) {
        m |= 1u << 3;
    }
    return m;
}

static void ensure_sort_column_visible(AppState *app) {
    if (!app) {
        return;
    }
    if (app->sort_column == NCS_SORT_SCOPE && !show_scope_column(app)) {
        app->sort_column = NCS_SORT_RECENT;
    } else if (app->sort_column == NCS_SORT_SIGNAL && !show_signal_column(app)) {
        app->sort_column = NCS_SORT_RECENT;
    } else if (app->sort_column == NCS_SORT_PHY && !show_phy_column(app)) {
        app->sort_column = NCS_SORT_RECENT;
    } else if (app->sort_column == NCS_SORT_RATE && !show_rate_column(app)) {
        app->sort_column = NCS_SORT_RECENT;
    }
}

static void list_fixed_col(GtkWidget *w, int width) {
    gtk_widget_set_hexpand(w, FALSE);
    gtk_widget_set_halign(w, GTK_ALIGN_START);
    gtk_widget_set_size_request(w, width, -1);
    if (GTK_IS_LABEL(w)) {
        gtk_label_set_xalign(GTK_LABEL(w), 0);
        gtk_label_set_ellipsize(GTK_LABEL(w), PANGO_ELLIPSIZE_END);
    }
}

static void list_tag_col(GtkWidget *w, int col) {
    g_object_set_data(G_OBJECT(w), "list-col", GINT_TO_POINTER(col));
}

static void apply_list_col_width(GtkWidget *w, AppState *app, int col, gboolean expand) {
    int width = list_col_w(app, col);
    list_tag_col(w, col);
    if (expand) {
        gtk_widget_set_hexpand(w, TRUE);
        gtk_widget_set_halign(w, GTK_ALIGN_FILL);
        gtk_widget_set_size_request(w, width, -1);
    } else {
        list_fixed_col(w, width);
    }
}

static void sync_list_col_widths(AppState *app) {
    GtkWidget *header = find_sort_header(app);
    GtkWidget *list_box = ui_find_list_box(app);
    if (header) {
        for (GtkWidget *c = gtk_widget_get_first_child(header); c;
             c = gtk_widget_get_next_sibling(c)) {
            GtkWidget *cell = g_object_get_data(G_OBJECT(c), "list-cell");
            if (!cell) {
                cell = c;
            }
            gpointer p = g_object_get_data(G_OBJECT(cell), "list-col");
            if (!p && cell == c) {
                continue;
            }
            if (!p) {
                p = g_object_get_data(G_OBJECT(c), "list-col");
            }
            if (!p) {
                continue;
            }
            int col = GPOINTER_TO_INT(p);
            gboolean expand = col == NCS_LIST_COL_NAME;
            int w = list_col_w(app, col);
            gtk_widget_set_size_request(c, w, -1);
            if (expand) {
                gtk_widget_set_hexpand(c, TRUE);
                gtk_widget_set_halign(c, GTK_ALIGN_FILL);
            } else {
                gtk_widget_set_hexpand(c, FALSE);
            }
            if (cell && cell != c) {
                gtk_widget_set_hexpand(cell, TRUE);
            } else {
                apply_list_col_width(cell ? cell : c, app, col, expand);
            }
        }
    }
    if (list_box) {
        for (GtkWidget *row = gtk_widget_get_first_child(list_box); row;
             row = gtk_widget_get_next_sibling(row)) {
            for (GtkWidget *c = gtk_widget_get_first_child(row); c;
                 c = gtk_widget_get_next_sibling(c)) {
                gpointer p = g_object_get_data(G_OBJECT(c), "list-col");
                if (!p) {
                    continue;
                }
                int col = GPOINTER_TO_INT(p);
                apply_list_col_width(c, app, col, col == NCS_LIST_COL_NAME);
            }
        }
    }
}

typedef struct {
    AppState *app;
    int col;
    int start_w;
} ColResize;

static void col_resize_free(gpointer p, GClosure *closure) {
    (void)closure;
    g_free(p);
}

static void on_col_resize_drag_begin(GtkGestureDrag *gesture, gdouble x, gdouble y,
                                     gpointer user_data) {
    (void)x;
    (void)y;
    ColResize *st = user_data;
    st->start_w = list_col_w(st->app, st->col);
    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
}

static void on_col_resize_drag_update(GtkGestureDrag *gesture, gdouble offset_x, gdouble offset_y,
                                      gpointer user_data) {
    (void)gesture;
    (void)offset_y;
    ColResize *st = user_data;
    int w = st->start_w + (int)offset_x;
    if (w < NCS_LIST_COL_MIN_W) {
        w = NCS_LIST_COL_MIN_W;
    }
    if (w > 480) {
        w = 480;
    }
    st->app->list_col_width[st->col] = w;
    sync_list_col_widths(st->app);
}

static GtkWidget *make_col_resize_grip(AppState *app, int col) {
    GtkWidget *grip = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(grip, "ncs-col-resize");
    gtk_widget_set_size_request(grip, 6, -1);
    gtk_widget_set_hexpand(grip, FALSE);
    gtk_widget_set_halign(grip, GTK_ALIGN_FILL);
    gtk_widget_set_cursor_from_name(grip, "col-resize");
    gtk_widget_set_tooltip_text(grip, _("Drag to resize column"));

    ColResize *st = g_new0(ColResize, 1);
    st->app = app;
    st->col = col;
    GtkGesture *drag = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(drag), GDK_BUTTON_PRIMARY);
    g_signal_connect_data(drag, "drag-begin", G_CALLBACK(on_col_resize_drag_begin), st, NULL, 0);
    g_signal_connect_data(drag, "drag-update", G_CALLBACK(on_col_resize_drag_update), st,
                          col_resize_free, 0);
    gtk_widget_add_controller(grip, GTK_EVENT_CONTROLLER(drag));
    return grip;
}

static GtkWidget *wrap_resizable_col(AppState *app, GtkWidget *cell, int col, gboolean expand) {
    /* Wrap width matches row cells; the grip steals a few px from the label. */
    int width = list_col_w(app, col);
    list_tag_col(cell, col);
    gtk_widget_set_hexpand(cell, TRUE);
    gtk_widget_set_halign(cell, GTK_ALIGN_FILL);
    (void)expand;
    GtkWidget *wrap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    list_tag_col(wrap, col);
    g_object_set_data(G_OBJECT(wrap), "list-cell", cell);
    if (expand) {
        gtk_widget_set_hexpand(wrap, TRUE);
        gtk_widget_set_halign(wrap, GTK_ALIGN_FILL);
    } else {
        gtk_widget_set_hexpand(wrap, FALSE);
    }
    gtk_widget_set_size_request(wrap, width, -1);
    gtk_box_append(GTK_BOX(wrap), cell);
    gtk_box_append(GTK_BOX(wrap), make_col_resize_grip(app, col));
    return wrap;
}

GtkWidget *ui_conn_list_row(AppState *app, const NcsConnInfo *info, guint uses) {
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
    ui_apply_conn_dim_classes(row, app, info);
    ui_apply_conn_group_color(row, app, info);
    if (info->detail && *info->detail) {
        char *tip = info->iface ? ncs_bridge_describe(info->iface) : NULL;
        gtk_widget_set_tooltip_text(row, tip && *tip ? tip : info->detail);
        g_free(tip);
    }
    if (app->selected_uuid && info->uuid && strcmp(app->selected_uuid, info->uuid) == 0) {
        gtk_widget_add_css_class(row, "ncs-desktop-selected");
    }

    GtkWidget *icon = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 28);
    ui_set_card_icon(GTK_IMAGE(icon), app, info);
    gboolean favorite = ncs_prefs_is_favorite(&app->prefs, info->uuid);
    GtkWidget *glyph = ui_make_icon_with_badges(icon, info->autoconnect, favorite, 10);
    apply_list_col_width(glyph, app, NCS_LIST_COL_ICON, FALSE);
    gtk_box_append(GTK_BOX(row), glyph);

    GtkWidget *name = gtk_label_new(info->id);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
    apply_list_col_width(name, app, NCS_LIST_COL_NAME, TRUE);
    gtk_box_append(GTK_BOX(row), name);

    char *type_s = ui_format_conn_type_label(info->type);
    GtkWidget *type = gtk_label_new(type_s);
    g_free(type_s);
    gtk_widget_add_css_class(type, "ncs-badge");
    apply_list_col_width(type, app, NCS_LIST_COL_TYPE, FALSE);
    gtk_box_append(GTK_BOX(row), type);

    if (show_scope_column(app)) {
        const char *scope = (info->scope && *info->scope) ? info->scope : "—";
        GtkWidget *scope_l = gtk_label_new(scope);
        apply_list_col_width(scope_l, app, NCS_LIST_COL_SCOPE, FALSE);
        gtk_box_append(GTK_BOX(row), scope_l);
    }

    GtkWidget *state = gtk_label_new(ncs_state_label(info->state));
    apply_list_col_width(state, app, NCS_LIST_COL_STATE, FALSE);
    gtk_box_append(GTK_BOX(row), state);

    if (show_signal_column(app)) {
        char *sig = NULL;
        gboolean radio = ui_conn_is_wifi(info) ||
                         (info->type && g_str_has_prefix(info->type, "bluetooth"));
        if (radio && info->available) {
            sig = g_strdup_printf("%u%%", (unsigned)info->strength);
        } else {
            sig = g_strdup("—");
        }
        GtkWidget *sig_l = gtk_label_new(sig);
        apply_list_col_width(sig_l, app, NCS_LIST_COL_SIGNAL, FALSE);
        g_free(sig);
        gtk_box_append(GTK_BOX(row), sig_l);
    }

    if (show_phy_column(app)) {
        const char *phy =
            (ui_conn_is_wifi(info) && info->wifi_std && *info->wifi_std)
                ? wifi_std_cell_text(info->wifi_std)
                : "—";
        GtkWidget *phy_l = gtk_label_new(phy);
        apply_list_col_width(phy_l, app, NCS_LIST_COL_PHY, FALSE);
        gtk_box_append(GTK_BOX(row), phy_l);
    }

    if (show_rate_column(app)) {
        char *rate = ui_format_rate_kbps(info->rate_kbps);
        GtkWidget *rate_l = gtk_label_new(rate);
        apply_list_col_width(rate_l, app, NCS_LIST_COL_RATE, FALSE);
        g_free(rate);
        gtk_box_append(GTK_BOX(row), rate_l);
    }

    char *ago = ui_format_last_used(ui_conn_recent_ts(app, info), ncs_now_unix());
    GtkWidget *recent = gtk_label_new(ago);
    apply_list_col_width(recent, app, NCS_LIST_COL_RECENT, FALSE);
    g_free(ago);
    gtk_box_append(GTK_BOX(row), recent);

    char *uses_s = g_strdup_printf("%u", uses);
    GtkWidget *uses_l = gtk_label_new(uses_s);
    apply_list_col_width(uses_l, app, NCS_LIST_COL_USES, FALSE);
    g_free(uses_s);
    gtk_box_append(GTK_BOX(row), uses_l);

    ui_conn_install_gestures(row, app, info, uses);
    return row;
}

static void fill_sort_header(AppState *app, GtkWidget *header);

static void apply_sort_header_state(AppState *app, GtkWidget *header) {
    for (GtkWidget *c = gtk_widget_get_first_child(header); c; c = gtk_widget_get_next_sibling(c)) {
        GtkWidget *cell = g_object_get_data(G_OBJECT(c), "list-cell");
        if (!cell) {
            cell = c;
        }
        const char *base = g_object_get_data(G_OBJECT(cell), "sort-base");
        GtkWidget *arrow = g_object_get_data(G_OBJECT(cell), "sort-arrow");
        if (!base || !arrow || !GTK_IS_LABEL(arrow)) {
            continue;
        }
        NcsSortColumn col = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(cell), "sort-col"));
        if (col == app->sort_column) {
            /* Small filled triangles — cleaner than ASCII ^ / v. */
            gtk_label_set_text(GTK_LABEL(arrow), app->sort_asc ? "▴" : "▾");
            gtk_widget_set_visible(arrow, TRUE);
            gtk_widget_add_css_class(cell, "ncs-sort-active");
        } else {
            gtk_label_set_text(GTK_LABEL(arrow), "");
            gtk_widget_set_visible(arrow, FALSE);
            gtk_widget_remove_css_class(cell, "ncs-sort-active");
        }
    }
}

void ui_conn_list_update_header(AppState *app) {
    GtkWidget *header = find_sort_header(app);
    if (!header) {
        return;
    }
    ensure_sort_column_visible(app);
    guint want = list_visible_mask(app);
    guint have = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(header), "col-mask"));
    if (want != have) {
        ui_clear_box_children(header);
        fill_sort_header(app, header);
        return;
    }
    apply_sort_header_state(app, header);
}

static void on_sort_pressed(GtkGestureClick *gesture, gint n_press, gdouble x, gdouble y,
                            gpointer user_data) {
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    AppState *app = user_data;
    GtkWidget *row = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    NcsSortColumn col = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "sort-col"));
    if (app->sort_column == col) {
        app->sort_asc = !app->sort_asc;
    } else {
        app->sort_column = col;
        app->sort_asc = TRUE;
    }
    ui_connections_reload(app);
}

static GtkWidget *make_sort_label(AppState *app, const char *base, NcsSortColumn sort_col,
                                  int list_col, gboolean expand) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(row, "ncs-sort-label");

    GtkWidget *title = gtk_label_new(base);
    gtk_widget_add_css_class(title, "ncs-sort-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(row), title);

    GtkWidget *arrow = gtk_label_new("");
    gtk_widget_add_css_class(arrow, "ncs-sort-arrow");
    gtk_label_set_xalign(GTK_LABEL(arrow), 0.5);
    gtk_widget_set_halign(arrow, GTK_ALIGN_END);
    gtk_widget_set_valign(arrow, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(arrow, FALSE);
    gtk_box_append(GTK_BOX(row), arrow);

    g_object_set_data(G_OBJECT(row), "sort-col", GINT_TO_POINTER(sort_col));
    g_object_set_data_full(G_OBJECT(row), "sort-base", g_strdup(base), g_free);
    g_object_set_data(G_OBJECT(row), "sort-arrow", arrow);
    gtk_widget_set_cursor_from_name(row, "pointer");
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(on_sort_pressed), app);
    gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(click));
    return wrap_resizable_col(app, row, list_col, expand);
}

static void fill_sort_header(AppState *app, GtkWidget *header) {
    ensure_sort_column_visible(app);
    g_object_set_data(G_OBJECT(header), "col-mask", GUINT_TO_POINTER(list_visible_mask(app)));

    GtkWidget *pad = gtk_label_new("");
    apply_list_col_width(pad, app, NCS_LIST_COL_ICON, FALSE);
    gtk_box_append(GTK_BOX(header), wrap_resizable_col(app, pad, NCS_LIST_COL_ICON, FALSE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Name"), NCS_SORT_NAME, NCS_LIST_COL_NAME, TRUE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Type"), NCS_SORT_TYPE, NCS_LIST_COL_TYPE, FALSE));
    if (show_scope_column(app)) {
        gtk_box_append(GTK_BOX(header),
                       make_sort_label(app, _("Scope"), NCS_SORT_SCOPE, NCS_LIST_COL_SCOPE, FALSE));
    }
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("State"), NCS_SORT_STATE, NCS_LIST_COL_STATE, FALSE));
    if (show_signal_column(app)) {
        gtk_box_append(GTK_BOX(header), make_sort_label(app, _("Signal"), NCS_SORT_SIGNAL,
                                                        NCS_LIST_COL_SIGNAL, FALSE));
    }
    if (show_phy_column(app)) {
        gtk_box_append(GTK_BOX(header), make_sort_label(app, _("802.11"), NCS_SORT_PHY,
                                                        NCS_LIST_COL_PHY, FALSE));
    }
    if (show_rate_column(app)) {
        gtk_box_append(GTK_BOX(header), make_sort_label(app, _("Bandwidth"), NCS_SORT_RATE,
                                                        NCS_LIST_COL_RATE, FALSE));
    }
    gtk_box_append(GTK_BOX(header), make_sort_label(app, _("Recent"), NCS_SORT_RECENT,
                                                    NCS_LIST_COL_RECENT, FALSE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Uses"), NCS_SORT_USES, NCS_LIST_COL_USES, FALSE));

    apply_sort_header_state(app, header);
}

GtkWidget *ui_conn_list_build(AppState *app, GtkWidget *page) {
    /* List view: outer horizontal scroll (shrink to ~20em); inner vertical for rows. */
    GtkWidget *list_hscroll = gtk_scrolled_window_new();
    gtk_widget_add_css_class(list_hscroll, "ncs-list-scroll");
    gtk_widget_add_css_class(list_hscroll, "ncs-desktop-scroll");
    gtk_widget_set_vexpand(list_hscroll, TRUE);
    gtk_widget_set_hexpand(list_hscroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(list_hscroll), GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(list_hscroll), FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(list_hscroll), FALSE);

    GtkWidget *list_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, NCS_LIST_COL_GAP);
    gtk_widget_add_css_class(header, "ncs-sort-header");
    gtk_widget_set_margin_start(header, 12);
    gtk_widget_set_margin_end(header, 4);
    fill_sort_header(app, header);
    gtk_box_append(GTK_BOX(list_wrap), header);

    GtkWidget *list_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(list_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(list_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(list_scroll), FALSE);
    GtkWidget *list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(list_box, 12);
    gtk_widget_set_margin_end(list_box, 4);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(list_scroll), list_box);
    gtk_box_append(GTK_BOX(list_wrap), list_scroll);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(list_hscroll), list_wrap);

    g_object_set_data(G_OBJECT(page), "list-box", list_box);
    g_object_set_data(G_OBJECT(page), "sort-header", header);
    return list_hscroll;
}
