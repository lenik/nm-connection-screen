/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_connections_private.h"
#include "paths.h"

#include <bas/locale/i18n.h>

#include <string.h>

GtkWidget *ui_find_icon_board(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "icon-board"));
}

static gboolean on_icon_view_scroll(GtkEventControllerScroll *controller, gdouble dx, gdouble dy,
                                    gpointer user_data) {
    (void)dx;
    AppState *app = user_data;
    GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller));
    GdkModifierType mods = ev ? gdk_event_get_modifier_state(ev) : 0;
    if ((mods & GDK_CONTROL_MASK) == 0) {
        return FALSE; /* let the scrolled window pan normally */
    }
    if (dy < 0) {
        app_icon_zoom_step(app, 1);
    } else if (dy > 0) {
        app_icon_zoom_step(app, -1);
    }
    return TRUE;
}

GtkWidget *ui_find_list_box(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "list-box"));
}

static GtkWidget *find_view_stack(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "view-stack"));
}

static gboolean is_historical(const NcsConnInfo *info) {
    /* Out-of-range Wi-Fi (and unavailable wired) live in History. */
    return !info->available;
}

guint64 ui_conn_recent_ts(AppState *app, const NcsConnInfo *info) {
    guint64 h = ncs_history_last_used(&app->history, info->uuid);
    guint64 n = info->last_nm_ts;
    return h > n ? h : n;
}

/* Stale if never used, or last use older than ~30 days — treated like never-used. */
#define NCS_STALE_SECS ((guint64)30 * 86400)

static gboolean is_stale_unused(AppState *app, const NcsConnInfo *info) {
    if (!info) {
        return TRUE;
    }
    guint64 ts = ui_conn_recent_ts(app, info);
    if (ts == 0) {
        return TRUE;
    }
    return ts + NCS_STALE_SECS < ncs_now_unix();
}

static gboolean is_never_used(AppState *app, const NcsConnInfo *info) {
    /* Includes >1 month idle — same visual/hide policy as never used. */
    return is_stale_unused(app, info);
}

/* Synthetic rows (live scan / device-only) are not NM profiles — always list when present. */
static gboolean is_synthetic_conn(const NcsConnInfo *info) {
    return info && info->uuid &&
           (g_str_has_prefix(info->uuid, "ssid:") || g_str_has_prefix(info->uuid, "device:"));
}

gboolean ui_conn_is_wifi(const NcsConnInfo *info) {
    return info && info->type &&
           (g_str_has_prefix(info->type, "802-11-wireless") || strcmp(info->type, "wifi") == 0);
}

/* Match by uuid and by ssid:… twin so live-AP and saved profile hide together. */
static gboolean conn_is_user_hidden(AppState *app, const NcsConnInfo *info) {
    if (!app || !info || !info->uuid || !*info->uuid) {
        return FALSE;
    }
    if (ncs_prefs_is_hidden(&app->prefs, info->uuid)) {
        return TRUE;
    }
    const char *ssid = info->ssid;
    if ((!ssid || !*ssid) && g_str_has_prefix(info->uuid, "ssid:")) {
        ssid = info->uuid + 5;
    }
    if (ssid && *ssid) {
        char *key = g_strdup_printf("ssid:%s", ssid);
        gboolean hit = ncs_prefs_is_hidden(&app->prefs, key);
        g_free(key);
        if (hit) {
            return TRUE;
        }
    }
    return FALSE;
}

static void prefs_set_hidden_related(AppState *app, const char *uuid, gboolean hidden) {
    if (!app || !uuid || !*uuid) {
        return;
    }
    ncs_prefs_set_hidden(&app->prefs, uuid, hidden);
    const char *ssid = NULL;
    if (g_str_has_prefix(uuid, "ssid:")) {
        ssid = uuid + 5;
    } else {
        GPtrArray *raw = ncs_nm_backend_list_connections(app->nm);
        for (guint i = 0; i < raw->len; i++) {
            NcsConnInfo *info = g_ptr_array_index(raw, i);
            if (info->uuid && strcmp(info->uuid, uuid) == 0) {
                if (info->ssid && *info->ssid) {
                    ssid = info->ssid;
                }
                break;
            }
        }
        if (ssid && *ssid) {
            char *key = g_strdup_printf("ssid:%s", ssid);
            ncs_prefs_set_hidden(&app->prefs, key, hidden);
            g_free(key);
        }
        /* Also mark every row that shares this SSID (saved ↔ live). */
        if (ssid && *ssid) {
            for (guint i = 0; i < raw->len; i++) {
                NcsConnInfo *info = g_ptr_array_index(raw, i);
                if (!info->uuid || strcmp(info->uuid, uuid) == 0) {
                    continue;
                }
                const char *other = info->ssid;
                if ((!other || !*other) && g_str_has_prefix(info->uuid, "ssid:")) {
                    other = info->uuid + 5;
                }
                if (other && strcmp(other, ssid) == 0) {
                    ncs_prefs_set_hidden(&app->prefs, info->uuid, hidden);
                }
            }
        }
        ncs_conn_info_list_free(raw);
        return;
    }
    if (ssid && *ssid) {
        GPtrArray *raw = ncs_nm_backend_list_connections(app->nm);
        for (guint i = 0; i < raw->len; i++) {
            NcsConnInfo *info = g_ptr_array_index(raw, i);
            if (!info->uuid || strcmp(info->uuid, uuid) == 0) {
                continue;
            }
            if (info->ssid && strcmp(info->ssid, ssid) == 0) {
                ncs_prefs_set_hidden(&app->prefs, info->uuid, hidden);
            }
        }
        ncs_conn_info_list_free(raw);
    }
}

static gboolean conn_matches_filter(AppState *app, const NcsConnInfo *info) {
    const char *sel = app->selected_group_id ? app->selected_group_id : "wireless";
    gboolean favorite = ncs_prefs_is_favorite(&app->prefs, info->uuid);

    /* User-hidden (incl. live ssid: rows) stay out unless Ctrl+U reveals them. */
    if (conn_is_user_hidden(app, info) && !app->show_all_unused) {
        return FALSE;
    }

    if (strcmp(sel, "history") == 0) {
        /* Out-of-range / unavailable only — stale/never-used stay out. */
        return is_historical(info) && !is_stale_unused(app, info);
    }

    /* Never-used / >1mo idle stay hidden unless favorited or "show all" is on.
     * In-range Wi-Fi (saved or live scan) always stays listed. */
    if (!is_synthetic_conn(info) && is_stale_unused(app, info) && !favorite &&
        !app->show_all_unused && strcmp(sel, "favorites") != 0) {
        if (!(info->available && ui_conn_is_wifi(info))) {
            return FALSE;
        }
    }

    if (strcmp(sel, "all") == 0) {
        return TRUE;
    }
    if (strcmp(sel, "favorites") == 0) {
        return favorite;
    }
    if (strcmp(sel, "frequent") == 0) {
        return ncs_history_is_frequent(&app->history, info->uuid, app->prefs.frequent_days,
                                       app->prefs.frequent_min_count, ncs_now_unix());
    }
    if (strcmp(sel, "ungrouped") == 0) {
        return !ncs_groups_is_assigned(&app->groups, info->uuid);
    }
    if (strcmp(sel, "wireless") == 0 || strcmp(sel, "wired") == 0 || strcmp(sel, "vpn") == 0 ||
        strcmp(sel, "bridge") == 0 || strcmp(sel, "bluetooth") == 0 ||
        strcmp(sel, "other") == 0) {
        if (app->prefs.grouping && ncs_groups_is_assigned(&app->groups, info->uuid)) {
            /* Grouping on: typed views only show ungrouped connections. */
            return FALSE;
        }
        return ncs_conn_type_matches_group(info->type, sel);
    }
    NcsGroup *group = ncs_groups_find(&app->groups, sel);
    return group && ncs_group_has_member(group, info->uuid);
}

static gboolean uuid_is_user_hidden(AppState *app, const char *uuid) {
    if (!app || !uuid || !*uuid) {
        return FALSE;
    }
    if (ncs_prefs_is_hidden(&app->prefs, uuid)) {
        return TRUE;
    }
    const char *ssid = NULL;
    char *owned_ssid = NULL;
    if (g_str_has_prefix(uuid, "ssid:")) {
        ssid = uuid + 5;
    } else {
        GPtrArray *raw = ncs_nm_backend_list_connections(app->nm);
        for (guint i = 0; i < raw->len; i++) {
            NcsConnInfo *info = g_ptr_array_index(raw, i);
            if (info->uuid && strcmp(info->uuid, uuid) == 0 && info->ssid && *info->ssid) {
                owned_ssid = g_strdup(info->ssid);
                ssid = owned_ssid;
                break;
            }
        }
        ncs_conn_info_list_free(raw);
    }
    gboolean hit = FALSE;
    if (ssid && *ssid) {
        char *key = g_strdup_printf("ssid:%s", ssid);
        hit = ncs_prefs_is_hidden(&app->prefs, key);
        g_free(key);
    }
    g_free(owned_ssid);
    return hit;
}

gboolean ui_conn_toggle_hidden(AppState *app, const char *uuid) {
    if (!app || !uuid || !*uuid) {
        return FALSE;
    }
    gboolean on = !uuid_is_user_hidden(app, uuid);
    prefs_set_hidden_related(app, uuid, on);
    app_persist_all(app);
    if (on && app->selected_uuid && strcmp(app->selected_uuid, uuid) == 0) {
        g_clear_pointer(&app->selected_uuid, g_free);
        ui_inspector_update(app, NULL);
        app_show_conn_log(app, NULL);
    }
    ui_connections_reload(app);
    app_show_status(app, on ? _("Connection hidden") : _("Connection unhidden"));
    return on;
}

void ui_apply_conn_dim_classes(GtkWidget *widget, AppState *app, const NcsConnInfo *info) {
    if (!info->available) {
        gtk_widget_add_css_class(widget, "ncs-state-unavailable");
        gtk_widget_set_tooltip_text(widget, _("No signal — Connect anyway uses the saved profile"));
    }
    if (is_never_used(app, info)) {
        gtk_widget_add_css_class(widget, "ncs-state-never-used");
    }
    if (conn_is_user_hidden(app, info)) {
        gtk_widget_add_css_class(widget, "ncs-state-hidden");
        gtk_widget_set_tooltip_text(widget, _("Hidden — Del or Unhide to show again"));
    }
}

char *ui_safe_conn_name(const char *id) {
    if (!id || !*id) {
        return g_strdup(_("connection"));
    }
    return g_utf8_make_valid(id, -1);
}

char *ui_format_last_used(guint64 ts, guint64 now) {
    if (ts == 0) {
        return g_strdup(_("never"));
    }
    if (now < ts) {
        return g_strdup(_("moment ago"));
    }
    guint64 ago = now - ts;
    if (ago < 60) {
        return g_strdup(_("moment ago"));
    }
    if (ago < 3600) {
        return g_strdup_printf(_("%llu min ago"), (unsigned long long)(ago / 60));
    }
    if (ago < 86400) {
        return g_strdup_printf(_("%llu h ago"), (unsigned long long)(ago / 3600));
    }
    return g_strdup_printf(_("%llu d ago"), (unsigned long long)(ago / 86400));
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

static int icon_cell_width(AppState *app) {
    int w = (int)(112.0 * app_icon_zoom(app) + 0.5);
    return w < 64 ? 64 : w;
}

static void icon_board_append(GtkWidget *board, GtkWidget *tile, AppState *app) {
    const int cell_w = icon_cell_width(app);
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

static int conn_status_rank(NcsConnState state) {
    switch (state) {
    case NCS_CONN_STATE_ACTIVATED:
        return 0;
    case NCS_CONN_STATE_ACTIVATING:
        return 1;
    case NCS_CONN_STATE_DEACTIVATING:
        return 2;
    case NCS_CONN_STATE_DISCONNECTED:
        return 3;
    default:
        return 4;
    }
}

static int cmp_name(const NcsConnInfo *a, const NcsConnInfo *b) {
    return g_ascii_strcasecmp(a->id ? a->id : "", b->id ? b->id : "");
}

char *ui_format_conn_type_label(const char *type) {
    if (!type || !*type) {
        return g_strdup("");
    }
    if (g_str_has_suffix(type, "-wireless")) {
        return g_strndup(type, strlen(type) - strlen("-wireless"));
    }
    if (g_str_has_suffix(type, "-ethernet")) {
        return g_strndup(type, strlen(type) - strlen("-ethernet"));
    }
    return g_strdup(type);
}

static int wifi_phy_rank(const char *std) {
    const char *p = std ? std : "";
    if (g_str_has_prefix(p, "802.11")) {
        p += 6;
    }
    if (strstr(p, "ax")) {
        return 6;
    }
    if (strstr(p, "ac")) {
        return 5;
    }
    if (strstr(p, "n")) {
        return 4;
    }
    if (strstr(p, "g")) {
        return 3;
    }
    if (strstr(p, "a")) {
        return 2;
    }
    if (strstr(p, "b")) {
        return 1;
    }
    return 0;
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
    guint64 la = ui_conn_recent_ts(app, a);
    guint64 lb = ui_conn_recent_ts(app, b);
    switch (app->sort_column) {
    case NCS_SORT_RECENT:
        /* Default order: status → recent time → name. Status stays connected-first. */
        r = conn_status_rank(a->state) - conn_status_rank(b->state);
        if (r != 0) {
            return r;
        }
        if (la < lb) {
            r = -1;
        } else if (la > lb) {
            r = 1;
        } else {
            r = 0;
        }
        if (r != 0) {
            return r * dir;
        }
        return cmp_name(a, b);
    case NCS_SORT_TYPE: {
        char *ta = ui_format_conn_type_label(a->type);
        char *tb = ui_format_conn_type_label(b->type);
        r = g_ascii_strcasecmp(ta, tb);
        g_free(ta);
        g_free(tb);
        break;
    }
    case NCS_SORT_SCOPE:
        r = g_ascii_strcasecmp(a->scope ? a->scope : "", b->scope ? b->scope : "");
        break;
    case NCS_SORT_STATE:
        r = conn_status_rank(a->state) - conn_status_rank(b->state);
        break;
    case NCS_SORT_SIGNAL: {
        int sa = (a->available && a->strength > 0) ? (int)a->strength : -1;
        int sb = (b->available && b->strength > 0) ? (int)b->strength : -1;
        r = sa - sb;
        break;
    }
    case NCS_SORT_PHY:
        r = wifi_phy_rank(a->wifi_std) - wifi_phy_rank(b->wifi_std);
        if (r == 0) {
            r = g_strcmp0(a->wifi_std, b->wifi_std);
        }
        break;
    case NCS_SORT_RATE:
        if (a->rate_kbps < b->rate_kbps) {
            r = -1;
        } else if (a->rate_kbps > b->rate_kbps) {
            r = 1;
        } else {
            r = 0;
        }
        break;
    case NCS_SORT_USES:
        r = (int)ua - (int)ub;
        break;
    case NCS_SORT_NAME:
    default:
        r = cmp_name(a, b);
        break;
    }
    if (r == 0) {
        r = conn_status_rank(a->state) - conn_status_rank(b->state);
    }
    if (r == 0) {
        if (la < lb) {
            r = -1;
        } else if (la > lb) {
            r = 1;
        }
        if (r != 0) {
            /* Prefer newer when tie-breaking away from the Recent column. */
            return -r;
        }
    }
    if (r == 0) {
        r = cmp_name(a, b);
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

char *ui_format_rate_kbps(guint32 rate_kbps) {
    if (rate_kbps == 0) {
        return g_strdup("—");
    }
    if (rate_kbps >= 1000) {
        double mbps = rate_kbps / 1000.0;
        if (mbps >= 100) {
            return g_strdup_printf("%.0f Mb/s", mbps);
        }
        return g_strdup_printf("%.1f Mb/s", mbps);
    }
    return g_strdup_printf("%u kb/s", rate_kbps);
}

void ui_clear_box_children(GtkWidget *box) {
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

void ui_connections_reload_items(AppState *app) {
    if (!app || !app->connections_page) {
        return;
    }

    GtkWidget *view_stack = find_view_stack(app);
    if (app->view_mode == NCS_VIEW_LIST) {
        gtk_stack_set_visible_child_name(GTK_STACK(view_stack), "list");
    } else {
        gtk_stack_set_visible_child_name(GTK_STACK(view_stack), "icons");
    }
    ui_conn_list_update_header(app);

    GtkWidget *board = ui_find_icon_board(app);
    GtkWidget *list_box = ui_find_list_box(app);
    icon_board_clear(board);
    ui_clear_box_children(list_box);
    if (GTK_IS_FLOW_BOX(board)) {
        double z = app_icon_zoom(app);
        gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(board), (guint)(16.0 * z + 0.5));
        gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(board), (guint)(28.0 * z + 0.5));
    }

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
    char *progress_name = NULL;
    NcsConnState progress_state = NCS_CONN_STATE_UNKNOWN;
    for (guint i = 0; i < list->len; i++) {
        NcsConnInfo *info = g_ptr_array_index(list, i);
        guint uses = ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days,
                                             ncs_now_unix());
        icon_board_append(board, ui_conn_icon_tile(app, info, uses), app);
        gtk_box_append(GTK_BOX(list_box), ui_conn_list_row(app, info, uses));
        if (info->state == NCS_CONN_STATE_ACTIVATING ||
            info->state == NCS_CONN_STATE_DEACTIVATING) {
            g_free(progress_name);
            progress_name = g_strdup(info->id); /* copy before raw list is freed */
            progress_state = info->state;
        }
        shown++;
    }
    g_ptr_array_free(list, TRUE);
    ncs_conn_info_list_free(raw);

    if (progress_state == NCS_CONN_STATE_ACTIVATING && progress_name) {
        char *name = ui_safe_conn_name(progress_name);
        char *msg = g_strdup_printf(_("Connecting to %s..."), name);
        app_show_status(app, msg);
        g_free(msg);
        g_free(name);
    } else if (progress_state == NCS_CONN_STATE_DEACTIVATING && progress_name) {
        char *name = ui_safe_conn_name(progress_name);
        char *msg = g_strdup_printf(_("Disconnecting %s..."), name);
        app_show_status(app, msg);
        g_free(msg);
        g_free(name);
    } else {
        char *msg = g_strdup_printf(_("%u connections"), shown);
        app_show_status(app, msg);
        g_free(msg);
    }
    g_free(progress_name);
}

void ui_connections_reload(AppState *app) {
    if (!app->connections_page) {
        return;
    }
    ui_group_editor_reload(app);
    ui_connections_reload_items(app);
}

GtkWidget *ui_connections_build(AppState *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(page, "ncs-connections-page");
    /* No end margin — scrollbar must sit on the window edge. */
    gtk_widget_set_margin_start(page, 0);
    gtk_widget_set_margin_end(page, 0);
    gtk_widget_set_margin_top(page, 0);
    gtk_widget_set_margin_bottom(page, 0);

    GtkWidget *group_bar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(group_bar, "ncs-group-bar");
    gtk_widget_set_visible(group_bar, FALSE);
    gtk_box_append(GTK_BOX(page), group_bar);

    GtkWidget *view_stack = gtk_stack_new();
    gtk_stack_set_vhomogeneous(GTK_STACK(view_stack), FALSE);
    gtk_stack_set_hhomogeneous(GTK_STACK(view_stack), FALSE);
    gtk_widget_set_vexpand(view_stack, TRUE);
    gtk_widget_set_hexpand(view_stack, TRUE);
    gtk_widget_add_css_class(view_stack, "ncs-content-body");

    /* Icons view — FlowBox flex-row wrap; vertical scroll only. */
    GtkWidget *icon_scroll = gtk_scrolled_window_new();
    gtk_widget_add_css_class(icon_scroll, "ncs-desktop-scroll");
    gtk_widget_set_vexpand(icon_scroll, TRUE);
    gtk_widget_set_hexpand(icon_scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(icon_scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(icon_scroll), FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(icon_scroll), FALSE);

    GtkWidget *board = gtk_flow_box_new();
    gtk_widget_add_css_class(board, "ncs-desktop");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(board), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(board), FALSE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(board), 1);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(board), 64);
    {
        double z = app_icon_zoom(app);
        gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(board), (guint)(16.0 * z + 0.5));
        gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(board), (guint)(28.0 * z + 0.5));
    }
    gtk_widget_set_halign(board, GTK_ALIGN_FILL);
    gtk_widget_set_valign(board, GTK_ALIGN_START);
    gtk_widget_set_hexpand(board, TRUE);
    gtk_widget_set_margin_start(board, 12);
    gtk_widget_set_margin_end(board, 4);
    gtk_widget_set_margin_top(board, 8);
    gtk_widget_set_margin_bottom(board, 16);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(icon_scroll), board);
    {
        /* Ctrl+wheel zooms icon view (does not scroll the board). */
        GtkEventController *wheel =
            gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
        gtk_event_controller_set_propagation_phase(wheel, GTK_PHASE_CAPTURE);
        g_signal_connect(wheel, "scroll", G_CALLBACK(on_icon_view_scroll), app);
        gtk_widget_add_controller(icon_scroll, wheel);
    }
    gtk_stack_add_named(GTK_STACK(view_stack), icon_scroll, "icons");

    gtk_stack_add_named(GTK_STACK(view_stack), ui_conn_list_build(app, page), "list");

    gtk_box_append(GTK_BOX(page), view_stack);

    g_object_set_data(G_OBJECT(page), "icon-board", board);
    g_object_set_data(G_OBJECT(page), "view-stack", view_stack);
    g_object_set_data(G_OBJECT(page), "group-bar", group_bar);
    app->connections_page = page;
    if (!app->selected_group_id) {
        app->selected_group_id = g_strdup("wireless");
    }
    return page;
}
