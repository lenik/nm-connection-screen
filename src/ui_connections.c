/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "bridge_util.h"
#include "commons.h"
#include "config.h"
#include "conn_props.h"
#include "label_print.h"
#include "qr_util.h"
#include "stock_icons.h"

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

static guint64 conn_recent_ts(AppState *app, const NcsConnInfo *info) {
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
    guint64 ts = conn_recent_ts(app, info);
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

static gboolean conn_matches_filter(AppState *app, const NcsConnInfo *info) {
    const char *sel = app->selected_group_id ? app->selected_group_id : "wireless";
    gboolean favorite = ncs_prefs_is_favorite(&app->prefs, info->uuid);

    if (strcmp(sel, "history") == 0) {
        /* Out-of-range / unavailable only — stale/never-used stay out. */
        return is_historical(info) && !is_stale_unused(app, info);
    }

    /* Never-used / >1mo idle stay hidden unless favorited or "show all" is on.
     * Live stations without a saved profile stay visible. */
    if (!is_synthetic_conn(info) && is_stale_unused(app, info) && !favorite &&
        !app->show_all_unused && strcmp(sel, "favorites") != 0) {
        return FALSE;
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

static void apply_conn_dim_classes(GtkWidget *widget, AppState *app, const NcsConnInfo *info) {
    if (!info->available) {
        gtk_widget_add_css_class(widget, "ncs-state-unavailable");
        gtk_widget_set_tooltip_text(widget, _("No signal — Connect anyway uses the saved profile"));
    }
    if (is_never_used(app, info)) {
        gtk_widget_add_css_class(widget, "ncs-state-never-used");
    }
}

static GHashTable *group_color_providers; /* "RRGGBB" -> GtkCssProvider* */

static const char *color_class_key(const char *hex) {
    if (!hex || hex[0] != '#' || strlen(hex) != 7) {
        return NULL;
    }
    return hex + 1;
}

static char *mix_hex_toward_gray(const char *hex, double toward_gray) {
    unsigned int r = 0, g = 0, b = 0;
    if (!hex || sscanf(hex, "#%02x%02x%02x", &r, &g, &b) != 3) {
        return g_strdup("#9A9A9A");
    }
    const double gr = 0x9A;
    int nr = (int)(r * (1.0 - toward_gray) + gr * toward_gray + 0.5);
    int ng = (int)(g * (1.0 - toward_gray) + gr * toward_gray + 0.5);
    int nb = (int)(b * (1.0 - toward_gray) + gr * toward_gray + 0.5);
    return g_strdup_printf("#%02X%02X%02X", CLAMP(nr, 0, 255), CLAMP(ng, 0, 255), CLAMP(nb, 0, 255));
}

/* Swatch chrome used to live in style.css; keep a tiny provider so colors show
 * even when data/style.css is empty. */
static void ensure_swatch_base_css(void) {
    static gboolean installed;
    if (installed) {
        return;
    }
    installed = TRUE;
    /* GTK CSS has min-width/height only — not max-width/height. */
    const char *css =
        "window.ncs-window button.ncs-color-swatch {\n"
        "  min-width: 32px;\n"
        "  min-height: 32px;\n"
        "  padding: 0;\n"
        "  border-radius: 8px;\n"
        "  border: 1px solid alpha(currentColor, 0.35);\n"
        "}\n"
        "window.ncs-window button.ncs-group-icon-btn {\n"
        "  min-width: 48px;\n"
        "  min-height: 48px;\n"
        "  padding: 4px;\n"
        "}\n";
    GtkCssProvider *prov = gtk_css_provider_new();
    gtk_css_provider_load_from_string(prov, css);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(prov),
                                               GTK_STYLE_PROVIDER_PRIORITY_USER + 90);
    g_object_unref(prov);
}

static void ensure_group_color_css(const char *hex) {
    const char *key = color_class_key(hex);
    if (!key) {
        return;
    }
    ensure_swatch_base_css();
    if (!group_color_providers) {
        group_color_providers =
            g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    }
    if (g_hash_table_contains(group_color_providers, key)) {
        return;
    }
    char *dim = mix_hex_toward_gray(hex, 0.55);
    char *lighter = mix_hex_toward_gray(hex, 0.72);
    /* window.ncs-window + ncs-gc raises specificity above theme state colors. */
    char *css = g_strdup_printf(
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-connected .ncs-desktop-glyph,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-connected .ncs-desktop-label,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-activating .ncs-desktop-glyph,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-activating .ncs-desktop-label,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-disconnected .ncs-desktop-glyph,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-disconnected .ncs-desktop-label,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-state-disconnected .ncs-muted,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s .ncs-desktop-glyph,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s .ncs-desktop-label,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-desktop-selected .ncs-desktop-glyph,\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-desktop-selected .ncs-desktop-label,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s.ncs-state-connected,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s.ncs-state-activating,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s.ncs-state-disconnected,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s.ncs-desktop-selected,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s label,\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s image,\n"
        "window.ncs-window button.ncs-nav-item.ncs-gc-%s,\n"
        "window.ncs-window button.ncs-nav-item.ncs-gc-%s label,\n"
        "window.ncs-window button.ncs-nav-item.ncs-gc-%s image { color: %s; }\n"
        "window.ncs-window .ncs-desktop-icon.ncs-gc-%s.ncs-desktop-selected .ncs-desktop-label {\n"
        "  background: alpha(%s, 0.28); }\n"
        "window.ncs-window .ncs-list-row.ncs-gc-%s.ncs-desktop-selected {\n"
        "  background: alpha(%s, 0.22); }\n"
        "window.ncs-window .ncs-gc-%s.ncs-state-unavailable,\n"
        "window.ncs-window .ncs-gc-%s.ncs-state-unavailable label,\n"
        "window.ncs-window .ncs-gc-%s.ncs-state-unavailable image { color: %s; opacity: 0.72; }\n"
        "window.ncs-window .ncs-gc-%s.ncs-state-never-used,\n"
        "window.ncs-window .ncs-gc-%s.ncs-state-never-used label,\n"
        "window.ncs-window .ncs-gc-%s.ncs-state-never-used image { color: %s; opacity: 0.55; }\n"
        "window.ncs-window button.ncs-color-swatch.ncs-gc-%s {\n"
        "  background-color: %s;\n"
        "  background-image: none;\n"
        "}\n",
        /* 21 keys then color */ key, key, key, key, key, key, key, key, key, key, key, key, key,
        key, key, key, key, key, key, key, key, hex,
        /* selected bg */ key, hex, key, hex,
        /* unavailable / never-used */ key, key, key, dim, key, key, key, lighter,
        /* swatch */ key, hex);
    GtkCssProvider *prov = gtk_css_provider_new();
    gtk_css_provider_load_from_string(prov, css);
    g_free(css);
    g_free(dim);
    g_free(lighter);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(prov),
                                               GTK_STYLE_PROVIDER_PRIORITY_USER + 100);
    g_hash_table_insert(group_color_providers, g_strdup(key), prov);
}

static void apply_group_color_class(GtkWidget *widget, const char *hex) {
    if (!widget || !hex) {
        return;
    }
    ensure_group_color_css(hex);
    const char *key = color_class_key(hex);
    if (!key) {
        return;
    }
    char *cls = g_strdup_printf("ncs-gc-%s", key);
    gtk_widget_add_css_class(widget, cls);
    g_free(cls);
}

static void apply_conn_group_color(GtkWidget *widget, AppState *app, const NcsConnInfo *info) {
    if (!widget || !app || !info) {
        return;
    }
    NcsGroup *g = ncs_groups_primary_for_uuid(&app->groups, info->uuid);
    if (g && g->color && *g->color) {
        apply_group_color_class(widget, g->color);
    }
}

static gboolean conn_is_wifi(const NcsConnInfo *info) {
    return info && info->type &&
           (g_str_has_prefix(info->type, "802-11-wireless") || strcmp(info->type, "wifi") == 0);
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

static void set_card_icon(GtkImage *image, AppState *app, const NcsConnInfo *info) {
    const NcsIconEntry *entry = ncs_icons_get(&app->icons, info->uuid);
    if (entry && entry->path && *entry->path && g_file_test(entry->path, G_FILE_TEST_IS_REGULAR)) {
        ncs_stock_icon_apply(image, NULL, entry->path, ncs_default_icon_for_type(info->type));
        return;
    }
    const char *name = (entry && entry->icon_name) ? entry->icon_name : NULL;
    if (!name) {
        name = conn_is_wifi(info) ? wifi_icon_for_strength(info->available, info->strength)
                                  : ncs_default_icon_for_type(info->type);
    }
    if (name && g_str_has_prefix(name, "tabler:")) {
        ncs_stock_icon_apply(image, name, NULL, ncs_default_icon_for_type(info->type));
        return;
    }
    gtk_image_set_from_icon_name(image, name);
}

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

/* Explicit icon+label rows — GMenu/PopoverMenu often paints no icons for FileIcon SVGs. */
static GtkWidget *ctx_menu_row(const char *label, const char *icon_name, const char *icon_path,
                               const char *action_name, GVariant *target) {
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, "ncs-ctx-item");
    gtk_widget_set_halign(btn, GTK_ALIGN_FILL);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), 18);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, icon_path, "image-missing");
    gtk_box_append(GTK_BOX(row), img);

    GtkWidget *lab = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(lab), 0);
    gtk_widget_set_hexpand(lab, TRUE);
    gtk_box_append(GTK_BOX(row), lab);
    gtk_button_set_child(GTK_BUTTON(btn), row);

    if (action_name && *action_name) {
        gtk_actionable_set_action_name(GTK_ACTIONABLE(btn), action_name);
        if (target) {
            gtk_actionable_set_action_target_value(GTK_ACTIONABLE(btn), target);
        }
    }
    return btn;
}

static GtkWidget *ctx_menu_separator(void) {
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_margin_top(sep, 4);
    gtk_widget_set_margin_bottom(sep, 4);
    return sep;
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
static GtkWidget *make_icon_with_badges(GtkWidget *icon, gboolean autoconnect, gboolean favorite,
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

static void cancel_draft_new_group(AppState *app) {
    if (!app) {
        return;
    }
    app->draft_new_group = FALSE;
    g_clear_pointer(&app->draft_new_group_member_uuid, g_free);
}

static void commit_draft_new_group(AppState *app, const char *name) {
    if (!app || !name) {
        return;
    }
    char *trimmed = g_strdup(name);
    g_strstrip(trimmed);
    if (!*trimmed) {
        g_free(trimmed);
        return;
    }
    char *member = g_strdup(app->draft_new_group_member_uuid);
    cancel_draft_new_group(app);
    NcsGroup *g = ncs_groups_add(&app->groups, trimmed);
    g_free(trimmed);
    if (member && *member) {
        ncs_group_add_member(g, member);
    }
    g_free(member);
    app_persist_all(app);
    g_free(app->selected_group_id);
    app->selected_group_id = g_strdup(g->id);
    app->groups_nav_expanded = TRUE;
    ui_sidebar_reload(app);
    ui_connections_reload(app);
    app_show_status(app, _("Group created"));
}

static void begin_draft_new_group(AppState *app, const char *uuid) {
    if (!app) {
        return;
    }
    app->groups_nav_expanded = TRUE;
    app->draft_new_group = TRUE;
    g_free(app->draft_new_group_member_uuid);
    app->draft_new_group_member_uuid = (uuid && *uuid) ? g_strdup(uuid) : NULL;
    ui_sidebar_reload(app);
    GtkWidget *entry = g_object_get_data(G_OBJECT(app->sidebar_box), "draft-group-entry");
    if (entry) {
        gtk_widget_grab_focus(entry);
    }
}

static void on_draft_group_activate(GtkEntry *entry, gpointer user_data) {
    commit_draft_new_group(user_data, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

static gboolean on_draft_group_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
                                   GdkModifierType state, gpointer user_data) {
    (void)controller;
    (void)keycode;
    (void)state;
    AppState *app = user_data;
    if (keyval == GDK_KEY_Escape) {
        cancel_draft_new_group(app);
        ui_sidebar_reload(app);
        return TRUE;
    }
    return FALSE;
}

static gboolean focus_draft_group_entry_idle(gpointer user_data) {
    GtkWidget *entry = user_data;
    if (GTK_IS_WIDGET(entry)) {
        gtk_widget_grab_focus(entry);
    }
    return G_SOURCE_REMOVE;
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

static void on_ctx_action_toggle_favorite(GSimpleAction *action, GVariant *param,
                                         gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    gboolean on = !ncs_prefs_is_favorite(&app->prefs, st->uuid);
    ncs_prefs_set_favorite(&app->prefs, st->uuid, on);
    app_persist_all(app);
    popdown_ctx_popover(st);
    ui_connections_reload(app);
    app_show_status(app, on ? _("Added to favorites") : _("Removed from favorites"));
}

static void on_ctx_action_new_group(GSimpleAction *action, GVariant *param, gpointer user_data) {
    (void)action;
    (void)param;
    CtxMenuState *st = user_data;
    AppState *app = st->app;
    char *uuid = g_strdup(st->uuid);
    popdown_ctx_popover(st);
    begin_draft_new_group(app, uuid);
    g_free(uuid);
}

static gboolean ctx_popover_unparent_idle(gpointer data) {
    GtkWidget *popover = data;
    if (!GTK_IS_WIDGET(popover)) {
        return G_SOURCE_REMOVE;
    }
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
        {"toggle-favorite", on_ctx_action_toggle_favorite, NULL, NULL, NULL, {0}},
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

    gboolean connected =
        ctx->state == NCS_CONN_STATE_ACTIVATED || ctx->state == NCS_CONN_STATE_ACTIVATING;
    gboolean is_fav = ncs_prefs_is_favorite(&ctx->app->prefs, ctx->uuid);
    const char *connect_label = _("Connect");
    if (connected) {
        connect_label = _("Disconnect");
    } else if (!ctx->available) {
        connect_label = _("Connect anyway");
    }

    AppState *app = ctx->app;
    ncs_groups_sort_by_order(&app->groups);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(box, "ncs-ctx-menu");
    gtk_box_append(GTK_BOX(box),
                   ctx_menu_row(connect_label, connected ? "tabler:network-off" : "tabler:link",
                                NULL, "ctx.connect", NULL));
    gtk_box_append(GTK_BOX(box),
                   ctx_menu_row(_("Details…"), "tabler:info-circle", NULL, "ctx.details", NULL));
    if (ncs_nm_backend_conn_is_wifi(ctx->app->nm, ctx->uuid) ||
        (ctx->type && (g_str_has_prefix(ctx->type, "802-11-wireless") ||
                       strcmp(ctx->type, "wifi") == 0))) {
        gtk_box_append(GTK_BOX(box),
                       ctx_menu_row(_("Show QR code"), "tabler:qrcode", NULL, "ctx.show-qr", NULL));
    }
    gtk_box_append(GTK_BOX(box),
                   ctx_menu_row(is_fav ? _("Remove from favorites") : _("Add to favorites"),
                                is_fav ? "tabler:star-off" : "tabler:star", NULL,
                                "ctx.toggle-favorite", NULL));
    gtk_box_append(GTK_BOX(box),
                   ctx_menu_row(_("Set icon…"), "tabler:photo", NULL, "ctx.set-icon", NULL));
    gtk_box_append(GTK_BOX(box),
                   ctx_menu_row(_("Reset icon"), "tabler:photo-off", NULL, "ctx.clear-icon", NULL));

    gtk_box_append(GTK_BOX(box), ctx_menu_separator());

    /* Groups cascade as a nested popover (submenu). */
    GtkWidget *groups_btn = gtk_button_new();
    gtk_widget_add_css_class(groups_btn, "flat");
    gtk_widget_add_css_class(groups_btn, "ncs-ctx-item");
    GtkWidget *grow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *gimg = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(gimg), 18);
    ncs_stock_icon_apply(GTK_IMAGE(gimg), "tabler:folders", NULL, "folder-symbolic");
    gtk_box_append(GTK_BOX(grow), gimg);
    GtkWidget *glab = gtk_label_new(_("Groups"));
    gtk_label_set_xalign(GTK_LABEL(glab), 0);
    gtk_widget_set_hexpand(glab, TRUE);
    gtk_box_append(GTK_BOX(grow), glab);
    GtkWidget *gchev = gtk_label_new("›");
    gtk_widget_add_css_class(gchev, "ncs-muted");
    gtk_box_append(GTK_BOX(grow), gchev);
    gtk_button_set_child(GTK_BUTTON(groups_btn), grow);

    GtkWidget *sub_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(sub_box, "ncs-ctx-menu");
    if (app->groups.groups->len == 0) {
        GtkWidget *empty =
            ctx_menu_row(_("No groups yet"), "tabler:folder", NULL, "ctx.noop", NULL);
        gtk_widget_set_sensitive(empty, FALSE);
        gtk_box_append(GTK_BOX(sub_box), empty);
    } else {
        for (guint i = 0; i < app->groups.groups->len; i++) {
            NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
            gboolean in = ncs_group_has_member(g, ctx->uuid);
            char *label = in ? g_strdup_printf("✓ %s", g->name) : g_strdup(g->name);
            GVariant *target = g_variant_new_string(g->id);
            gtk_box_append(GTK_BOX(sub_box),
                           ctx_menu_row(label,
                                        g->icon_name && *g->icon_name ? g->icon_name : "folder",
                                        g->icon_path, "ctx.toggle-group", target));
            g_free(label);
        }
    }
    GtkWidget *sub = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(sub), sub_box);
    gtk_popover_set_position(GTK_POPOVER(sub), GTK_POS_RIGHT);
    gtk_popover_set_has_arrow(GTK_POPOVER(sub), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(sub), TRUE);
    gtk_widget_set_parent(sub, groups_btn);
    gtk_widget_insert_action_group(sub, "ctx", G_ACTION_GROUP(actions));
    g_signal_connect_swapped(groups_btn, "clicked", G_CALLBACK(gtk_popover_popup), sub);
    gtk_box_append(GTK_BOX(box), groups_btn);

    gtk_box_append(GTK_BOX(box), ctx_menu_separator());
    gtk_box_append(GTK_BOX(box), ctx_menu_row(_("Add to new group…"), "tabler:folder-plus", NULL,
                                              "ctx.new-group", NULL));

    GtkWidget *popover = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(popover), box);
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "ctx-state", st, ctx_menu_state_free);
    g_object_set_data_full(G_OBJECT(popover), "ctx-actions", actions, g_object_unref);

    gtk_widget_insert_action_group(popover, "ctx", G_ACTION_GROUP(actions));
    /* Parent to the window — not the tile — so list/icon reload cannot
     * finalize the anchor while the popover is still a child (Gtk CRITICAL). */
    GtkWidget *root = GTK_WIDGET(app->window);
    gtk_widget_set_parent(popover, root ? root : anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(popover), TRUE);
    {
        graphene_point_t local = GRAPHENE_POINT_INIT((float)x, (float)y);
        graphene_point_t in_root;
        GdkRectangle rect = {(int)x, (int)y, 1, 1};
        if (root && gtk_widget_compute_point(anchor, root, &local, &in_root)) {
            rect.x = (int)in_root.x;
            rect.y = (int)in_root.y;
        }
        gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    }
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
    apply_conn_dim_classes(tile, app, info);
    apply_conn_group_color(tile, app, info);
    if (app->selected_uuid && info->uuid && strcmp(app->selected_uuid, info->uuid) == 0) {
        gtk_widget_add_css_class(tile, "ncs-desktop-selected");
    }
    gtk_widget_set_size_request(tile, 120, -1);

    GtkWidget *icon = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 48);
    gtk_widget_add_css_class(icon, "ncs-desktop-glyph");
    set_card_icon(GTK_IMAGE(icon), app, info);
    gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);

    gboolean favorite = ncs_prefs_is_favorite(&app->prefs, info->uuid);
    GtkWidget *glyph = make_icon_with_badges(icon, info->autoconnect, favorite, 12);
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
    if (info->detail && *info->detail) {
        GtkWidget *detail = gtk_label_new(info->detail);
        gtk_widget_add_css_class(detail, "ncs-muted");
        gtk_label_set_justify(GTK_LABEL(detail), GTK_JUSTIFY_CENTER);
        gtk_label_set_wrap(GTK_LABEL(detail), TRUE);
        gtk_label_set_wrap_mode(GTK_LABEL(detail), PANGO_WRAP_WORD_CHAR);
        gtk_label_set_max_width_chars(GTK_LABEL(detail), 14);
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
    case NCS_SORT_TYPE:
        r = g_strcmp0(a->type, b->type);
        break;
    case NCS_SORT_SCOPE:
        r = g_ascii_strcasecmp(a->scope ? a->scope : "", b->scope ? b->scope : "");
        break;
    case NCS_SORT_STATE:
        r = conn_status_rank(a->state) - conn_status_rank(b->state);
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

/* Shared list column widths so headers and cells line up. */
enum {
    NCS_LIST_ICON_W = 36,
    NCS_LIST_TYPE_W = 140,
    NCS_LIST_SCOPE_W = 110,
    NCS_LIST_STATE_W = 110,
    NCS_LIST_SIGNAL_W = 56,
    NCS_LIST_PHY_W = 72,
    NCS_LIST_RATE_W = 88,
    NCS_LIST_RECENT_W = 100,
    NCS_LIST_USES_W = 56,
    NCS_LIST_COL_GAP = 10,
};

static gboolean show_scope_column(AppState *app) {
    const char *sel = app && app->selected_group_id ? app->selected_group_id : "";
    return strcmp(sel, "bridge") == 0;
}

static char *format_rate_kbps(guint32 rate_kbps) {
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
    apply_conn_dim_classes(row, app, info);
    apply_conn_group_color(row, app, info);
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
    set_card_icon(GTK_IMAGE(icon), app, info);
    gboolean favorite = ncs_prefs_is_favorite(&app->prefs, info->uuid);
    GtkWidget *glyph = make_icon_with_badges(icon, info->autoconnect, favorite, 10);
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

    if (show_scope_column(app)) {
        const char *scope = (info->scope && *info->scope) ? info->scope : "—";
        GtkWidget *scope_l = gtk_label_new(scope);
        list_fixed_col(scope_l, NCS_LIST_SCOPE_W);
        gtk_box_append(GTK_BOX(row), scope_l);
    }

    GtkWidget *state = gtk_label_new(ncs_state_label(info->state));
    list_fixed_col(state, NCS_LIST_STATE_W);
    gtk_box_append(GTK_BOX(row), state);

    {
        char *sig = NULL;
        if (conn_is_wifi(info) && info->available) {
            sig = g_strdup_printf("%u%%", (unsigned)info->strength);
        } else {
            sig = g_strdup("—");
        }
        GtkWidget *sig_l = gtk_label_new(sig);
        list_fixed_col(sig_l, NCS_LIST_SIGNAL_W);
        g_free(sig);
        gtk_box_append(GTK_BOX(row), sig_l);
    }

    {
        const char *phy = (conn_is_wifi(info) && info->wifi_std && *info->wifi_std) ? info->wifi_std
                                                                                    : "—";
        GtkWidget *phy_l = gtk_label_new(phy);
        list_fixed_col(phy_l, NCS_LIST_PHY_W);
        gtk_box_append(GTK_BOX(row), phy_l);
    }

    char *rate = format_rate_kbps(info->rate_kbps);
    GtkWidget *rate_l = gtk_label_new(rate);
    list_fixed_col(rate_l, NCS_LIST_RATE_W);
    g_free(rate);
    gtk_box_append(GTK_BOX(row), rate_l);

    char *ago = format_last_used(conn_recent_ts(app, info), ncs_now_unix());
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

static void fill_sort_header(AppState *app, GtkWidget *header);

static void apply_sort_header_state(AppState *app, GtkWidget *header) {
    for (GtkWidget *c = gtk_widget_get_first_child(header); c; c = gtk_widget_get_next_sibling(c)) {
        const char *base = g_object_get_data(G_OBJECT(c), "sort-base");
        GtkWidget *arrow = g_object_get_data(G_OBJECT(c), "sort-arrow");
        if (!base || !arrow || !GTK_IS_LABEL(arrow)) {
            continue;
        }
        NcsSortColumn col = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "sort-col"));
        if (col == app->sort_column) {
            /* Small filled triangles — cleaner than ASCII ^ / v. */
            gtk_label_set_text(GTK_LABEL(arrow), app->sort_asc ? "▴" : "▾");
            gtk_widget_set_visible(arrow, TRUE);
            gtk_widget_add_css_class(c, "ncs-sort-active");
        } else {
            gtk_label_set_text(GTK_LABEL(arrow), "");
            gtk_widget_set_visible(arrow, FALSE);
            gtk_widget_remove_css_class(c, "ncs-sort-active");
        }
    }
}

static void update_sort_headers(AppState *app) {
    GtkWidget *header = find_sort_header(app);
    if (!header) {
        return;
    }
    /* Rebuild when Scope visibility changes with the selected group. */
    gboolean want_scope = show_scope_column(app);
    gboolean has_scope = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(header), "has-scope"));
    if (want_scope != has_scope) {
        clear_box_children(header);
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

static GtkWidget *make_sort_label(AppState *app, const char *base, NcsSortColumn col, int width,
                                  gboolean expand) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(row, "ncs-sort-label");
    if (expand) {
        gtk_widget_set_hexpand(row, TRUE);
        gtk_widget_set_halign(row, GTK_ALIGN_FILL);
    } else {
        list_fixed_col(row, width);
    }

    GtkWidget *title = gtk_label_new(base);
    gtk_widget_add_css_class(title, "ncs-sort-title");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(row), title);

    GtkWidget *arrow = gtk_label_new("");
    gtk_widget_add_css_class(arrow, "ncs-sort-arrow");
    gtk_label_set_xalign(GTK_LABEL(arrow), 0.5);
    gtk_widget_set_halign(arrow, GTK_ALIGN_END);
    gtk_widget_set_valign(arrow, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(arrow, FALSE);
    gtk_box_append(GTK_BOX(row), arrow);

    g_object_set_data(G_OBJECT(row), "sort-col", GINT_TO_POINTER(col));
    g_object_set_data_full(G_OBJECT(row), "sort-base", g_strdup(base), g_free);
    g_object_set_data(G_OBJECT(row), "sort-arrow", arrow);
    gtk_widget_set_cursor_from_name(row, "pointer");
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(on_sort_pressed), app);
    gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(click));
    return row;
}

static void fill_sort_header(AppState *app, GtkWidget *header) {
    gboolean with_scope = show_scope_column(app);
    g_object_set_data(G_OBJECT(header), "has-scope", GINT_TO_POINTER(with_scope));

    GtkWidget *pad = gtk_label_new("");
    list_fixed_col(pad, NCS_LIST_ICON_W);
    gtk_box_append(GTK_BOX(header), pad);
    gtk_box_append(GTK_BOX(header), make_sort_label(app, _("Name"), NCS_SORT_NAME, 0, TRUE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Type"), NCS_SORT_TYPE, NCS_LIST_TYPE_W, FALSE));
    if (with_scope) {
        gtk_box_append(GTK_BOX(header),
                       make_sort_label(app, _("Scope"), NCS_SORT_SCOPE, NCS_LIST_SCOPE_W, FALSE));
    }
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("State"), NCS_SORT_STATE, NCS_LIST_STATE_W, FALSE));
    {
        GtkWidget *sig_h = gtk_label_new(_("Signal"));
        gtk_widget_add_css_class(sig_h, "ncs-sort-label");
        list_fixed_col(sig_h, NCS_LIST_SIGNAL_W);
        gtk_box_append(GTK_BOX(header), sig_h);
    }
    {
        GtkWidget *phy_h = gtk_label_new(_("802.11"));
        gtk_widget_add_css_class(phy_h, "ncs-sort-label");
        list_fixed_col(phy_h, NCS_LIST_PHY_W);
        gtk_box_append(GTK_BOX(header), phy_h);
    }
    {
        GtkWidget *rate_h = gtk_label_new(_("Bandwidth"));
        gtk_widget_add_css_class(rate_h, "ncs-sort-label");
        list_fixed_col(rate_h, NCS_LIST_RATE_W);
        gtk_box_append(GTK_BOX(header), rate_h);
    }
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Recent"), NCS_SORT_RECENT, NCS_LIST_RECENT_W, FALSE));
    gtk_box_append(GTK_BOX(header),
                   make_sort_label(app, _("Uses"), NCS_SORT_USES, NCS_LIST_USES_W, FALSE));

    apply_sort_header_state(app, header);
}

static void on_sidebar_item(GtkButton *btn, gpointer user_data) {
    AppState *app = user_data;
    const char *id = g_object_get_data(G_OBJECT(btn), "nav-id");
    const char *page = g_object_get_data(G_OBJECT(btn), "nav-page");
    if (page && strcmp(page, "scanner") == 0) {
        app_show_page(app, "scanner");
        return;
    }
    if (page && strcmp(page, "about") == 0) {
        app_show_page(app, "about");
        return;
    }
    if (id) {
        g_free(app->selected_group_id);
        app->selected_group_id = g_strdup(id);
    }
    app_show_page(app, "connections");
}

static void on_sidebar_new_group(GtkButton *btn, gpointer user_data) {
    (void)btn;
    begin_draft_new_group(user_data, NULL);
}

static const char *nav_icon_for(const char *id, const char *page) {
    if (page && strcmp(page, "scanner") == 0) {
        return "network-wireless-symbolic";
    }
    if (page && strcmp(page, "about") == 0) {
        return "help-about-symbolic";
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
    if (strcmp(id, "bridge") == 0) {
        return "network-workgroup-symbolic";
    }
    if (strcmp(id, "bluetooth") == 0) {
        /* Breeze has network-bluetooth; bluetooth-active-symbolic is Adwaita-only. */
        return "network-bluetooth";
    }
    if (strcmp(id, "other") == 0) {
        return "applications-system-symbolic";
    }
    if (strcmp(id, "favorites") == 0) {
        return "starred-symbolic";
    }
    if (strcmp(id, "frequent") == 0) {
        /* Ranked by reuse — distinct from Favorites' star. */
        return "view-sort-descending-symbolic";
    }
    if (strcmp(id, "history") == 0) {
        return "document-open-recent-symbolic";
    }
    if (strcmp(id, "ungrouped") == 0) {
        return "folder-symbolic";
    }
    return "folder-symbolic";
}

static void set_nav_image(GtkWidget *img, AppState *app, const char *icon_name,
                          const char *icon_path) {
    gtk_image_set_pixel_size(GTK_IMAGE(img), app->sidebar_compact ? 26 : 18);
    if (icon_path && *icon_path && g_file_test(icon_path, G_FILE_TEST_IS_REGULAR)) {
        ncs_stock_icon_apply(GTK_IMAGE(img), NULL, icon_path, "folder-symbolic");
        return;
    }
    if (icon_name && g_str_has_prefix(icon_name, "tabler:")) {
        ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "folder-symbolic");
        return;
    }
    gtk_image_set_from_icon_name(GTK_IMAGE(img),
                                 icon_name && *icon_name ? icon_name : "folder-symbolic");
}

static GtkWidget *make_nav_btn_ex(AppState *app, const char *id, const char *label, const char *page,
                                  gboolean active, gboolean indent, const char *icon_name,
                                  const char *icon_path, const char *color) {
    GtkWidget *btn = gtk_button_new();
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    const char *iname = icon_name ? icon_name : nav_icon_for(id, page);
    GtkWidget *img;
    /* Match tmp: themed icons via from_icon_name. Tabler/file only when that item
     * explicitly has a custom icon (group picker), not for the whole sidebar. */
    if ((icon_path && *icon_path && g_file_test(icon_path, G_FILE_TEST_IS_REGULAR)) ||
        (iname && g_str_has_prefix(iname, "tabler:"))) {
        img = gtk_image_new();
        set_nav_image(img, app, iname, icon_path);
    } else {
        img = gtk_image_new_from_icon_name(iname && *iname ? iname : "folder-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(img), app->sidebar_compact ? 26 : 18);
    }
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
    if (color && *color) {
        apply_group_color_class(btn, color);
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

static GtkWidget *make_nav_btn(AppState *app, const char *id, const char *label, const char *page,
                               gboolean active, gboolean indent) {
    return make_nav_btn_ex(app, id, label, page, active, indent, NULL, NULL, NULL);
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
    gboolean on_scanner = page && strcmp(page, "scanner") == 0;
    gboolean on_about = page && strcmp(page, "about") == 0;
    const char *sel = app->selected_group_id ? app->selected_group_id : "wireless";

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
                   make_nav_btn(app, "bridge", _("Bridge"), "connections",
                                on_conn && strcmp(sel, "bridge") == 0, TRUE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "bluetooth", _("Bluetooth"), "connections",
                                on_conn && strcmp(sel, "bluetooth") == 0, TRUE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "other", _("Other system"), "connections",
                                on_conn && strcmp(sel, "other") == 0, TRUE));

    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("SMART")));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "favorites", _("Favorites"), "connections",
                                on_conn && strcmp(sel, "favorites") == 0, FALSE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "frequent", _("Frequent"), "connections",
                                on_conn && strcmp(sel, "frequent") == 0, FALSE));
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "history", _("History"), "connections",
                                on_conn && strcmp(sel, "history") == 0, FALSE));

    /* Same section header typography/spacing as CONNECTIONS / SMART (tmp). */
    gtk_box_append(GTK_BOX(app->sidebar_box), make_nav_section(app, _("GROUPS")));
    ncs_groups_sort_by_order(&app->groups);
    for (guint i = 0; i < app->groups.groups->len; i++) {
        NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
        gtk_box_append(GTK_BOX(app->sidebar_box),
                       make_nav_btn_ex(app, g->id, g->name, "connections",
                                       on_conn && strcmp(sel, g->id) == 0, TRUE, g->icon_name,
                                       g->icon_path, g->color));
    }
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, "ungrouped", _("Ungrouped"), "connections",
                                on_conn && strcmp(sel, "ungrouped") == 0, TRUE));

    if (app->draft_new_group) {
        GtkWidget *draft = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_widget_add_css_class(draft, "ncs-nav-item");
        gtk_widget_set_margin_start(draft, app->sidebar_compact ? 0 : 12);
        GtkWidget *gimg = gtk_image_new_from_icon_name("folder-new-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(gimg), app->sidebar_compact ? 26 : 18);
        gtk_box_append(GTK_BOX(draft), gimg);
        GtkWidget *entry = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(entry), _("Group name"));
        gtk_widget_add_css_class(entry, "ncs-draft-group-entry");
        gtk_widget_set_hexpand(entry, TRUE);
        gtk_widget_set_tooltip_text(entry, _("Enter to create · Esc to cancel"));
        g_signal_connect(entry, "activate", G_CALLBACK(on_draft_group_activate), app);
        GtkEventController *keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(on_draft_group_key), app);
        gtk_widget_add_controller(entry, keys);
        gtk_box_append(GTK_BOX(draft), entry);
        g_object_set_data(G_OBJECT(app->sidebar_box), "draft-group-entry", entry);
        gtk_box_append(GTK_BOX(app->sidebar_box), draft);
        g_idle_add(focus_draft_group_entry_idle, entry);
    } else {
        g_object_set_data(G_OBJECT(app->sidebar_box), "draft-group-entry", NULL);
        GtkWidget *add_group = gtk_button_new();
        GtkWidget *agrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget *gimg = gtk_image_new_from_icon_name("folder-new-symbolic");
        gtk_image_set_pixel_size(GTK_IMAGE(gimg), app->sidebar_compact ? 26 : 18);
        gtk_box_append(GTK_BOX(agrow), gimg);
        if (!app->sidebar_compact) {
            GtkWidget *glab = gtk_label_new(_("New group…"));
            gtk_label_set_xalign(GTK_LABEL(glab), 0);
            gtk_box_append(GTK_BOX(agrow), glab);
        }
        gtk_button_set_child(GTK_BUTTON(add_group), agrow);
        gtk_widget_set_tooltip_text(add_group, _("New group…"));
        gtk_widget_add_css_class(add_group, "ncs-nav-item");
        if (!app->sidebar_compact) {
            gtk_widget_add_css_class(add_group, "ncs-nav-indent");
        }
        g_signal_connect(add_group, "clicked", G_CALLBACK(on_sidebar_new_group), app);
        gtk_box_append(GTK_BOX(app->sidebar_box), add_group);
    }

    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(app->sidebar_box), sep);
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, NULL, _("Wi-Fi Scan"), "scanner", on_scanner, FALSE));

    GtkWidget *sep2 = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(app->sidebar_box), sep2);
    gtk_box_append(GTK_BOX(app->sidebar_box),
                   make_nav_btn(app, NULL, _("About"), "about", on_about, FALSE));
}

static GtkWidget *find_group_bar(AppState *app) {
    return GTK_WIDGET(g_object_get_data(G_OBJECT(app->connections_page), "group-bar"));
}

typedef struct {
    AppState *app;
    char *group_id;
} GroupEditCtx;

static void group_edit_ctx_free(gpointer p) {
    GroupEditCtx *ctx = p;
    if (!ctx) {
        return;
    }
    g_free(ctx->group_id);
    g_free(ctx);
}

static void refresh_group_icon_widgets(GroupEditCtx *ctx) {
    if (!ctx || !ctx->app) {
        return;
    }
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g) {
        return;
    }
    GtkWidget *bar = find_group_bar(ctx->app);
    GtkWidget *preview = bar ? g_object_get_data(G_OBJECT(bar), "icon-preview") : NULL;
    if (preview && GTK_IS_IMAGE(preview)) {
        gtk_image_set_pixel_size(GTK_IMAGE(preview), 36);
        ncs_stock_icon_apply(GTK_IMAGE(preview), g->icon_name, g->icon_path, "folder-symbolic");
    }
    ui_sidebar_reload(ctx->app);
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

static void reload_connection_items(AppState *app);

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
    reload_connection_items(ctx->app);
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
        ctx_menu_row(_("Clear"), "tabler:eraser", NULL, "swatch.clear", NULL);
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
    GtkWidget *bar = find_group_bar(ctx->app);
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

static void on_group_stock_icon(GtkButton *btn, gpointer user_data) {
    GroupEditCtx *ctx = user_data;
    const char *icon = g_object_get_data(G_OBJECT(btn), "icon-name");
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g || !icon) {
        return;
    }
    g_free(g->icon_name);
    g_free(g->icon_path);
    g->icon_name = g_strdup_printf("%s%s", NCS_TABLER_PREFIX, icon);
    g->icon_path = NULL;
    app_persist_all(ctx->app);
    refresh_group_icon_widgets(ctx);
    app_show_status(ctx->app, _("Group icon updated"));
    GtkWidget *pop = g_object_get_data(G_OBJECT(btn), "popover");
    if (pop) {
        gtk_popover_popdown(GTK_POPOVER(pop));
    }
}

static void on_group_icon_file(GObject *source, GAsyncResult *res, gpointer user_data) {
    GroupEditCtx *ctx = user_data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (error) {
        if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
            app_show_status(ctx->app, error->message);
        }
        g_error_free(error);
        group_edit_ctx_free(ctx);
        return;
    }
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (g && file) {
        char *path = g_file_get_path(file);
        g_free(g->icon_path);
        g_free(g->icon_name);
        g->icon_path = path;
        g->icon_name = NULL;
        app_persist_all(ctx->app);
        refresh_group_icon_widgets(ctx);
        app_show_status(ctx->app, _("Group icon updated"));
    }
    if (file) {
        g_object_unref(file);
    }
    group_edit_ctx_free(ctx);
}

static void on_group_upload_icon(GroupEditCtx *ctx) {
    GroupEditCtx *copy = g_new0(GroupEditCtx, 1);
    copy->app = ctx->app;
    copy->group_id = g_strdup(ctx->group_id);
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Choose group icon"));
    gtk_file_dialog_open(dialog, ctx->app->window, NULL, on_group_icon_file, copy);
    g_object_unref(dialog);
}

static void on_group_clear_icon(GroupEditCtx *ctx) {
    NcsGroup *g = ncs_groups_find(&ctx->app->groups, ctx->group_id);
    if (!g) {
        return;
    }
    g_clear_pointer(&g->icon_name, g_free);
    g_clear_pointer(&g->icon_path, g_free);
    app_persist_all(ctx->app);
    refresh_group_icon_widgets(ctx);
}

static void clear_stock_icon_popover(GtkWidget *bar) {
    if (!bar) {
        return;
    }
    GtkWidget *pop = g_object_get_data(G_OBJECT(bar), "stock-popover");
    if (GTK_IS_WIDGET(pop)) {
        gtk_widget_unparent(pop);
    }
    g_object_set_data(G_OBJECT(bar), "stock-popover", NULL);
}

typedef struct {
    GroupEditCtx *ctx;
    GtkWidget *flow;
    GtkWidget *popover;
    GtkWidget *status;
    guint search_source;
} StockPickerState;

static void stock_picker_fill(StockPickerState *st, const char *keyword) {
    if (!st || !st->flow) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(st->flow);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(GTK_FLOW_BOX(st->flow), child);
        child = next;
    }

    GPtrArray *names = ncs_stock_icon_search(keyword, 240);
    for (guint i = 0; i < names->len; i++) {
        const char *n = g_ptr_array_index(names, i);
        const char *path = ncs_stock_icon_path(n);
        GtkWidget *b = gtk_button_new();
        gtk_widget_add_css_class(b, "ncs-view-btn");
        gtk_widget_add_css_class(b, "flat");
        gtk_widget_set_tooltip_text(b, n);
        GtkWidget *img = gtk_image_new();
        gtk_image_set_pixel_size(GTK_IMAGE(img), 26);
        if (path) {
            gtk_image_set_from_file(GTK_IMAGE(img), path);
        } else {
            gtk_image_set_from_icon_name(GTK_IMAGE(img), "image-missing-symbolic");
        }
        gtk_button_set_child(GTK_BUTTON(b), img);
        g_object_set_data_full(G_OBJECT(b), "icon-name", g_strdup(n), g_free);
        g_object_set_data(G_OBJECT(b), "popover", st->popover);
        g_signal_connect(b, "clicked", G_CALLBACK(on_group_stock_icon), st->ctx);
        gtk_flow_box_append(GTK_FLOW_BOX(st->flow), b);
    }
    if (st->status) {
        const GPtrArray *all = ncs_stock_icon_catalog();
        char *msg = g_strdup_printf(_("Showing %u of %u — type to filter"), names->len, all->len);
        gtk_label_set_text(GTK_LABEL(st->status), msg);
        g_free(msg);
    }
    g_ptr_array_free(names, TRUE);
}

static gboolean stock_picker_search_idle(gpointer user_data) {
    StockPickerState *st = user_data;
    st->search_source = 0;
    GtkWidget *entry = g_object_get_data(G_OBJECT(st->popover), "search-entry");
    const char *q = entry ? gtk_editable_get_text(GTK_EDITABLE(entry)) : "";
    stock_picker_fill(st, q);
    return G_SOURCE_REMOVE;
}

static void on_stock_search_changed(GtkEditable *editable, gpointer user_data) {
    (void)editable;
    StockPickerState *st = user_data;
    if (st->search_source) {
        g_source_remove(st->search_source);
    }
    st->search_source = g_timeout_add(120, stock_picker_search_idle, st);
}

static void stock_picker_state_free(gpointer p) {
    StockPickerState *st = p;
    if (!st) {
        return;
    }
    if (st->search_source) {
        g_source_remove(st->search_source);
    }
    g_free(st);
}

static void show_stock_icon_popover(GtkWidget *anchor, GroupEditCtx *ctx) {
    GtkWidget *bar = find_group_bar(ctx->app);
    clear_stock_icon_popover(bar);

    GtkWidget *popover = gtk_popover_new();
    gtk_widget_set_parent(popover, bar ? bar : anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), TRUE);
    if (bar) {
        g_object_set_data(G_OBJECT(bar), "stock-popover", popover);
    }

    StockPickerState *st = g_new0(StockPickerState, 1);
    st->ctx = ctx;
    st->popover = popover;
    g_object_set_data_full(G_OBJECT(popover), "picker-state", st, stock_picker_state_free);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(outer, 10);
    gtk_widget_set_margin_bottom(outer, 10);
    gtk_widget_set_margin_start(outer, 10);
    gtk_widget_set_margin_end(outer, 10);

    GtkWidget *search = gtk_search_entry_new();
    gtk_editable_set_width_chars(GTK_EDITABLE(search), 28);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(search),
                                          _("Search icons (wifi, server, …)"));
    g_object_set_data(G_OBJECT(popover), "search-entry", search);
    g_signal_connect(search, "search-changed", G_CALLBACK(on_stock_search_changed), st);
    gtk_box_append(GTK_BOX(outer), search);

    st->status = gtk_label_new("");
    gtk_widget_add_css_class(st->status, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(st->status), 0);
    gtk_box_append(GTK_BOX(outer), st->status);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_size_request(scroll, 320, 260);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);

    st->flow = gtk_flow_box_new();
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(st->flow), 6);
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(st->flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(st->flow), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), st->flow);
    gtk_box_append(GTK_BOX(outer), scroll);

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *upload = gtk_button_new_with_label(_("Upload…"));
    GtkWidget *reset = gtk_button_new_with_label(_("Reset"));
    g_signal_connect_swapped(upload, "clicked", G_CALLBACK(on_group_upload_icon), ctx);
    g_signal_connect_swapped(reset, "clicked", G_CALLBACK(on_group_clear_icon), ctx);
    g_signal_connect_swapped(upload, "clicked", G_CALLBACK(gtk_popover_popdown), popover);
    g_signal_connect_swapped(reset, "clicked", G_CALLBACK(gtk_popover_popdown), popover);
    gtk_box_append(GTK_BOX(actions), upload);
    gtk_box_append(GTK_BOX(actions), reset);
    gtk_box_append(GTK_BOX(outer), actions);

    stock_picker_fill(st, "");

    gtk_popover_set_child(GTK_POPOVER(popover), outer);
    if (bar && anchor && gtk_widget_get_parent(anchor)) {
        graphene_rect_t bounds;
        if (gtk_widget_compute_bounds(anchor, bar, &bounds)) {
            GdkRectangle rect = {
                .x = (int)bounds.origin.x,
                .y = (int)bounds.origin.y,
                .width = (int)bounds.size.width,
                .height = (int)bounds.size.height,
            };
            gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
        }
    }
    gtk_popover_popup(GTK_POPOVER(popover));
    gtk_widget_grab_focus(search);
}

static void on_group_icon_clicked(GtkButton *btn, gpointer user_data) {
    show_stock_icon_popover(GTK_WIDGET(btn), user_data);
}

static void reload_group_bar(AppState *app) {
    GtkWidget *bar = find_group_bar(app);
    if (!bar) {
        return;
    }
    clear_stock_icon_popover(bar);
    clear_box_children(bar);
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
    g_object_set_data_full(G_OBJECT(bar), "edit-ctx", ctx, group_edit_ctx_free);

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
    ensure_swatch_base_css();
    gtk_widget_set_size_request(color_btn, 32, 32);
    gtk_widget_set_halign(color_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(color_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(color_btn, FALSE);
    gtk_widget_set_vexpand(color_btn, FALSE);
    gtk_widget_set_tooltip_text(color_btn, _("Group color (right-click to clear)"));
    if (g->color && *g->color) {
        apply_group_color_class(color_btn, g->color);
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

static void reload_connection_items(AppState *app) {
    if (!app || !app->connections_page) {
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
    char *progress_name = NULL;
    NcsConnState progress_state = NCS_CONN_STATE_UNKNOWN;
    for (guint i = 0; i < list->len; i++) {
        NcsConnInfo *info = g_ptr_array_index(list, i);
        guint uses = ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days,
                                             ncs_now_unix());
        icon_board_append(board, make_desktop_icon_fixed(app, info, uses));
        gtk_box_append(GTK_BOX(list_box), make_list_row(app, info, uses));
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
    g_free(progress_name);
}

void ui_connections_reload(AppState *app) {
    if (!app->connections_page) {
        return;
    }
    reload_group_bar(app);
    reload_connection_items(app);
}

GtkWidget *ui_connections_build(AppState *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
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
    fill_sort_header(app, header);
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
    g_object_set_data(G_OBJECT(page), "group-bar", group_bar);
    app->connections_page = page;
    if (!app->selected_group_id) {
        app->selected_group_id = g_strdup("wireless");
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
        gtk_box_append(GTK_BOX(gbox), gtk_label_new(_("No groups yet — use New group… in the sidebar.")));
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
    if (!GTK_IS_WIDGET(popover)) {
        return G_SOURCE_REMOVE;
    }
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

static int cmp_theme_ptr_label(gconstpointer a, gconstpointer b) {
    const NcsTheme *ta = *(const NcsTheme *const *)a;
    const NcsTheme *tb = *(const NcsTheme *const *)b;
    return g_ascii_strcasecmp(ta->label ? ta->label : "", tb->label ? tb->label : "");
}

static GtkWidget *theme_color_chip(const char *hex) {
    GtkWidget *chip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(chip, "ncs-theme-chip");
    gtk_widget_set_size_request(chip, 14, 14);
    if (hex && *hex) {
        ensure_group_color_css(hex);
        const char *key = color_class_key(hex);
        if (key) {
            /* Reuse group swatch paint for the accent chip. */
            char *cls = g_strdup_printf("ncs-gc-%s", key);
            gtk_widget_add_css_class(chip, cls);
            gtk_widget_add_css_class(chip, "ncs-color-swatch");
            g_free(cls);
        }
    }
    return chip;
}

static GtkWidget *theme_menu_row(const NcsTheme *theme, const char *cur_id) {
    gboolean cur = cur_id && theme->id && strcmp(theme->id, cur_id) == 0;
    char *label = g_strdup_printf("%s%s", theme->label ? theme->label : theme->id,
                                  cur ? " *" : "");
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, "ncs-ctx-item");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_append(GTK_BOX(row), theme_color_chip(theme->accent));
    GtkWidget *lab = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(lab), 0);
    gtk_widget_set_hexpand(lab, TRUE);
    gtk_box_append(GTK_BOX(row), lab);
    gtk_button_set_child(GTK_BUTTON(btn), row);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(btn), "theme.set");
    gtk_actionable_set_action_target_value(GTK_ACTIONABLE(btn), g_variant_new_string(theme->id));
    g_free(label);
    return btn;
}

static GtkWidget *theme_submenu_button(const char *title, const char *icon_name, GPtrArray *list,
                                       const char *cur_id, GActionGroup *actions) {
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, "ncs-ctx-item");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), 18);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon_name, NULL, "preferences-color-symbolic");
    gtk_box_append(GTK_BOX(row), img);
    GtkWidget *lab = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(lab), 0);
    gtk_widget_set_hexpand(lab, TRUE);
    gtk_box_append(GTK_BOX(row), lab);
    GtkWidget *chev = gtk_label_new("›");
    gtk_widget_add_css_class(chev, "ncs-muted");
    gtk_box_append(GTK_BOX(row), chev);
    gtk_button_set_child(GTK_BUTTON(btn), row);

    GtkWidget *sub_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(sub_box, "ncs-ctx-menu");
    g_ptr_array_sort(list, cmp_theme_ptr_label);
    for (guint i = 0; i < list->len; i++) {
        const NcsTheme *t = g_ptr_array_index(list, i);
        gtk_box_append(GTK_BOX(sub_box), theme_menu_row(t, cur_id));
    }
    GtkWidget *sub = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(sub), sub_box);
    gtk_popover_set_position(GTK_POPOVER(sub), GTK_POS_RIGHT);
    gtk_popover_set_has_arrow(GTK_POPOVER(sub), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(sub), TRUE);
    gtk_widget_set_parent(sub, btn);
    gtk_widget_insert_action_group(sub, "theme", actions);
    g_signal_connect_swapped(btn, "clicked", G_CALLBACK(gtk_popover_popup), sub);
    return btn;
}

void ui_style_settings_open(AppState *app) {
    ThemeMenuState *st = g_new0(ThemeMenuState, 1);
    st->app = app;

    GSimpleActionGroup *actions = g_simple_action_group_new();
    const GActionEntry entries[] = {
        {"set", on_theme_menu_set, "s", NULL, NULL, {0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(actions), entries, G_N_ELEMENTS(entries), st);

    guint n = 0;
    const NcsTheme *themes = ncs_themes(&n);
    char *cur_norm = ncs_theme_normalize(app->prefs.theme);

    GPtrArray *minor_light = g_ptr_array_new();
    GPtrArray *minor_dark = g_ptr_array_new();
    GPtrArray *vibe_light = g_ptr_array_new();
    GPtrArray *vibe_dark = g_ptr_array_new();
    GPtrArray *country_light = g_ptr_array_new();
    GPtrArray *country_dark = g_ptr_array_new();

    for (guint i = 0; i < n; i++) {
        GPtrArray *dest = NULL;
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
        g_ptr_array_add(dest, (gpointer)&themes[i]);
    }

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(box, "ncs-ctx-menu");
    GActionGroup *ag = G_ACTION_GROUP(actions);
    gtk_box_append(GTK_BOX(box), theme_submenu_button(_("Minor (light)"), "tabler:sun", minor_light,
                                                      cur_norm, ag));
    gtk_box_append(GTK_BOX(box), theme_submenu_button(_("Minor (dark)"), "tabler:moon", minor_dark,
                                                      cur_norm, ag));
    gtk_box_append(GTK_BOX(box), ctx_menu_separator());
    gtk_box_append(GTK_BOX(box), theme_submenu_button(_("Vibe (light)"), "tabler:palette",
                                                      vibe_light, cur_norm, ag));
    gtk_box_append(GTK_BOX(box),
                   theme_submenu_button(_("Vibe (dark)"), "tabler:droplet", vibe_dark, cur_norm, ag));
    gtk_box_append(GTK_BOX(box), ctx_menu_separator());
    gtk_box_append(GTK_BOX(box), theme_submenu_button(_("Country (light)"), "tabler:flag",
                                                      country_light, cur_norm, ag));
    gtk_box_append(GTK_BOX(box), theme_submenu_button(_("Country (dark)"), "tabler:map-pin",
                                                      country_dark, cur_norm, ag));

    g_ptr_array_unref(minor_light);
    g_ptr_array_unref(minor_dark);
    g_ptr_array_unref(vibe_light);
    g_ptr_array_unref(vibe_dark);
    g_ptr_array_unref(country_light);
    g_ptr_array_unref(country_dark);
    g_free(cur_norm);

    GtkWidget *popover = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(popover), box);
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
    gtk_window_set_default_size(GTK_WINDOW(dialog), 720, 520);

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
        {"view-refresh-symbolic", "F5 / Ctrl+R", N_("Refresh")},
        {"input-keyboard-symbolic", "Ctrl+/", N_("This shortcuts window")},
        {"applications-graphics-symbolic", "Ctrl+,", N_("Style list")},
        {"open-menu-symbolic", "F1", N_("Toggle menu labels")},
        {"document-properties-symbolic", "F2", N_("Toggle properties pane")},
        {"help-about-symbolic", "F3", N_("About")},
        {"view-grid-symbolic", "Ctrl+1", N_("Icons view")},
        {"view-list-symbolic", "Ctrl+2", N_("List view")},
        {"network-wireless-symbolic", "Ctrl+S", N_("Wi-Fi scanner")},
        {"network-wireless-symbolic", "Ctrl+W", N_("Wireless")},
        {"network-wired-symbolic", "Ctrl+E", N_("Wired")},
        {"network-vpn-symbolic", "Ctrl+V", N_("VPN")},
        {"network-wired-symbolic", "Ctrl+B", N_("Bridge")},
        {"bluetooth-symbolic", "Ctrl+T", N_("Bluetooth")},
        {"applications-system-symbolic", "Ctrl+O", N_("Other system")},
        {"view-list-symbolic", "Ctrl+A", N_("All connections")},
        {"emblem-favorite-symbolic", "Ctrl+Y", N_("Favorites")},
        {"view-sort-descending-symbolic", "Ctrl+F", N_("Frequent")},
        {"document-open-recent-symbolic", "Ctrl+H", N_("History")},
        {"view-more-symbolic", "Ctrl+U", N_("Toggle show unused")},
        {"object-select-symbolic", "Ctrl+G", N_("Toggle grouping")},
        {"media-playback-start-symbolic", "Enter", N_("Connect / disconnect selected")},
        {"window-close-symbolic", "Esc", N_("Clear selection")},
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

static char *find_data_file(const char *rel, const char *const *extra) {
    const char *srcdir = g_getenv("MESON_SOURCE_ROOT");
    if (srcdir) {
        char *p = g_build_filename(srcdir, rel, NULL);
        if (g_file_test(p, G_FILE_TEST_IS_REGULAR)) {
            return p;
        }
        g_free(p);
    }
    if (g_file_test(rel, G_FILE_TEST_IS_REGULAR)) {
        return g_strdup(rel);
    }
    char *up = g_build_filename("..", rel, NULL);
    if (g_file_test(up, G_FILE_TEST_IS_REGULAR)) {
        return up;
    }
    g_free(up);
    if (extra) {
        for (int i = 0; extra[i]; i++) {
            if (g_file_test(extra[i], G_FILE_TEST_IS_REGULAR)) {
                return g_strdup(extra[i]);
            }
        }
    }
    return NULL;
}

/* Parse debian/changelog: join hard-wrapped bullet continuations into soft lines. */
static char *load_changelog_formatted(void) {
    const char *extra[] = {"../../debian/changelog",
                           "/usr/share/doc/nm-connection-screen/changelog", NULL};
    char *path = find_data_file("debian/changelog", extra);
    GString *out = g_string_new(NULL);
    char *text = NULL;
    if (path) {
        g_file_get_contents(path, &text, NULL, NULL);
    }
    g_free(path);
    if (!text || !*text) {
        g_free(text);
        g_string_append_printf(out, "nm-connection-screen %s\n", PROJECT_VERSION);
        return g_string_free(out, FALSE);
    }

    char **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    GString *bullet = NULL;
    int versions = 0;
    for (int i = 0; lines[i]; i++) {
        const char *line = lines[i];
        /* Header: pkg (ver) dist; urgency=… */
        if (line[0] && line[0] != ' ' && line[0] != '\t' && strchr(line, '(') &&
            strchr(line, ')')) {
            if (bullet) {
                g_string_append(out, "• ");
                g_string_append(out, bullet->str);
                g_string_append_c(out, '\n');
                g_string_free(bullet, TRUE);
                bullet = NULL;
            }
            if (versions >= 12) {
                break;
            }
            const char *open = strchr(line, '(');
            const char *close = strchr(open, ')');
            char *ver = g_strndup(open + 1, (gsize)(close - open - 1));
            const char *dist_start = close + 1;
            while (*dist_start == ' ') {
                dist_start++;
            }
            char *dist = g_strdup(dist_start);
            char *semi = strchr(dist, ';');
            if (semi) {
                *semi = '\0';
            }
            g_strstrip(dist);
            if (out->len > 0) {
                g_string_append_c(out, '\n');
            }
            g_string_append_printf(out, "%s", ver);
            if (dist && *dist) {
                g_string_append_printf(out, "  ·  %s", dist);
            }
            g_string_append(out, "\n\n");
            g_free(ver);
            g_free(dist);
            versions++;
            continue;
        }
        /* Trailer */
        if (g_str_has_prefix(line, " -- ")) {
            if (bullet) {
                g_string_append(out, "• ");
                g_string_append(out, bullet->str);
                g_string_append_c(out, '\n');
                g_string_free(bullet, TRUE);
                bullet = NULL;
            }
            continue;
        }
        /* New bullet */
        if (g_str_has_prefix(line, "  * ") || g_str_has_prefix(line, "  - ")) {
            if (bullet) {
                g_string_append(out, "• ");
                g_string_append(out, bullet->str);
                g_string_append_c(out, '\n');
                g_string_free(bullet, TRUE);
            }
            bullet = g_string_new(line + 4);
            g_strstrip(bullet->str);
            bullet->len = strlen(bullet->str);
            continue;
        }
        /* Continuation of a hard-wrapped bullet */
        if (bullet && (g_str_has_prefix(line, "    ") || g_str_has_prefix(line, "\t"))) {
            const char *p = line;
            while (*p == ' ' || *p == '\t') {
                p++;
            }
            if (*p) {
                g_string_append_c(bullet, ' ');
                g_string_append(bullet, p);
            }
            continue;
        }
    }
    if (bullet) {
        g_string_append(out, "• ");
        g_string_append(out, bullet->str);
        g_string_append_c(out, '\n');
        g_string_free(bullet, TRUE);
    }
    g_strfreev(lines);
    if (out->len == 0) {
        g_string_append_printf(out, "nm-connection-screen %s\n", PROJECT_VERSION);
    }
    return g_string_free(out, FALSE);
}

static char *load_license_text(void) {
    const char *extra[] = {"/usr/share/doc/nm-connection-screen/LICENSE",
                           "/usr/share/doc/nm-connection-screen/copyright", NULL};
    char *path = find_data_file("LICENSE", extra);
    char *text = NULL;
    if (path) {
        g_file_get_contents(path, &text, NULL, NULL);
        g_free(path);
    }
    if (!text) {
        return g_strdup(_("AGPL-3.0-or-later — see LICENSE in the package documentation."));
    }
    return text;
}

static gboolean on_text_dialog_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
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

static void on_text_dialog_map(GtkWidget *dialog, gpointer user_data) {
    (void)dialog;
    GtkTextView *view = GTK_TEXT_VIEW(user_data);
    GtkTextBuffer *buf = gtk_text_view_get_buffer(view);
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(buf, &start);
    gtk_text_buffer_place_cursor(buf, &start);
    gtk_text_buffer_select_range(buf, &start, &start);
}

static void show_centered_text_dialog(AppState *app, const char *title, const char *body,
                                      gboolean monospace) {
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_title(GTK_WINDOW(dialog), title);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 620, 560);
    gtk_window_set_resizable(GTK_WINDOW(dialog), TRUE);
    gtk_widget_add_css_class(dialog, "ncs-text-dialog");

    GtkWidget *frame = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(frame, TRUE);
    gtk_widget_set_vexpand(frame, TRUE);
    gtk_widget_add_css_class(frame, "ncs-text-dialog-frame");

    GtkWidget *hdr = gtk_label_new(title);
    gtk_widget_add_css_class(hdr, "ncs-text-dialog-title");
    gtk_label_set_xalign(GTK_LABEL(hdr), 0.5);
    gtk_widget_set_margin_top(hdr, 18);
    gtk_widget_set_margin_bottom(hdr, 8);
    gtk_widget_set_margin_start(hdr, 20);
    gtk_widget_set_margin_end(hdr, 20);
    gtk_box_append(GTK_BOX(frame), hdr);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_widget_set_hexpand(scroll, TRUE);
    gtk_widget_set_margin_start(scroll, 12);
    gtk_widget_set_margin_end(scroll, 12);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);

    GtkWidget *view = gtk_text_view_new();
    gtk_widget_add_css_class(view, "ncs-text-dialog-body");
    if (monospace) {
        gtk_widget_add_css_class(view, "ncs-text-dialog-mono");
    }
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view), 10);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view), 10);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view), 6);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(view), 12);
    gtk_widget_set_hexpand(view, TRUE);
    gtk_widget_set_vexpand(view, TRUE);

    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    gtk_text_buffer_set_text(buf, body ? body : "", -1);
    /* Avoid focus selecting the whole buffer on open. */
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(buf, &start);
    gtk_text_buffer_place_cursor(buf, &start);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);
    gtk_box_append(GTK_BOX(frame), scroll);

    GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_halign(btn_row, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(btn_row, 12);
    gtk_widget_set_margin_bottom(btn_row, 16);
    GtkWidget *close = gtk_button_new_with_label(_("Close"));
    gtk_widget_add_css_class(close, "suggested-action");
    gtk_widget_set_size_request(close, 120, -1);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
    gtk_box_append(GTK_BOX(btn_row), close);
    gtk_box_append(GTK_BOX(frame), btn_row);

    gtk_window_set_child(GTK_WINDOW(dialog), frame);

    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_text_dialog_key), dialog);
    gtk_widget_add_controller(dialog, keys);
    g_signal_connect(dialog, "map", G_CALLBACK(on_text_dialog_map), view);

    gtk_window_present(GTK_WINDOW(dialog));
}

static void on_about_history(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    char *text = load_changelog_formatted();
    show_centered_text_dialog(app, _("Version history"), text, FALSE);
    g_free(text);
}

static void on_about_license(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = user_data;
    char *text = load_license_text();
    show_centered_text_dialog(app, _("License"), text, TRUE);
    g_free(text);
}

void ui_about_reload(AppState *app) {
    if (!app || !app->about_page) {
        return;
    }
    app_show_status(app, _("About"));
}

void ui_about_show(AppState *app) {
    app_show_page(app, "about");
}

GtkWidget *ui_about_build(AppState *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_top(page, 36);
    gtk_widget_set_margin_bottom(page, 24);
    gtk_widget_set_margin_start(page, 24);
    gtk_widget_set_margin_end(page, 24);
    gtk_widget_set_halign(page, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(page, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(page, "ncs-about-page");
    gtk_widget_set_hexpand(page, FALSE);

    GtkWidget *logo = gtk_image_new_from_icon_name("network-workgroup-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(logo), 80);
    gtk_widget_add_css_class(logo, "ncs-about-logo");
    gtk_widget_set_halign(logo, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(page), logo);

    GtkWidget *name = gtk_label_new(_("NM Connection Screen"));
    gtk_widget_add_css_class(name, "ncs-panel-title");
    gtk_label_set_xalign(GTK_LABEL(name), 0.5);
    gtk_box_append(GTK_BOX(page), name);

    char *ver = g_strdup_printf(_("Version %s"), PROJECT_VERSION);
    GtkWidget *ver_l = gtk_label_new(ver);
    gtk_widget_add_css_class(ver_l, "ncs-about-version");
    gtk_label_set_xalign(GTK_LABEL(ver_l), 0.5);
    g_free(ver);
    gtk_box_append(GTK_BOX(page), ver_l);

    char *author = g_strdup_printf(_("Author: %s <%s>"), PROJECT_AUTHOR, PROJECT_EMAIL);
    GtkWidget *author_l = gtk_label_new(author);
    gtk_label_set_xalign(GTK_LABEL(author_l), 0.5);
    g_free(author);
    gtk_box_append(GTK_BOX(page), author_l);

    GtkWidget *alias = gtk_label_new(_("Command alias: nmcs"));
    gtk_widget_add_css_class(alias, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(alias), 0.5);
    gtk_box_append(GTK_BOX(page), alias);

    GtkWidget *btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(btns, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(btns, 12);
    GtkWidget *hist_btn = gtk_button_new_with_label(_("Version history…"));
    GtkWidget *lic_btn = gtk_button_new_with_label(_("License…"));
    gtk_widget_add_css_class(hist_btn, "ncs-about-action");
    gtk_widget_add_css_class(lic_btn, "ncs-about-action");
    g_signal_connect(hist_btn, "clicked", G_CALLBACK(on_about_history), app);
    g_signal_connect(lic_btn, "clicked", G_CALLBACK(on_about_license), app);
    gtk_box_append(GTK_BOX(btns), hist_btn);
    gtk_box_append(GTK_BOX(btns), lic_btn);
    gtk_box_append(GTK_BOX(page), btns);

    app->about_page = page;
    return page;
}

static void inspector_add_row(GtkWidget *box, const char *key, const char *value) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *k = gtk_label_new(key);
    gtk_widget_add_css_class(k, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(k), 0);
    gtk_label_set_width_chars(GTK_LABEL(k), 14);
    gtk_label_set_ellipsize(GTK_LABEL(k), PANGO_ELLIPSIZE_END);
    GtkWidget *v = gtk_label_new(value ? value : "");
    gtk_label_set_xalign(GTK_LABEL(v), 0);
    gtk_label_set_wrap(GTK_LABEL(v), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(v), PANGO_WRAP_WORD_CHAR);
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
    if (info->scope && *info->scope) {
        inspector_add_row(app->right_props_box, _("Scope"), info->scope);
    }
    inspector_add_row(app->right_props_box, _("State"), ncs_state_label(info->state));
    inspector_add_row(app->right_props_box, _("UUID"), info->uuid ? info->uuid : "");
    if (info->iface && *info->iface) {
        inspector_add_row(app->right_props_box, _("Interface"), info->iface);
    }
    if (info->ssid && *info->ssid) {
        inspector_add_row(app->right_props_box, _("SSID"), info->ssid);
    }
    inspector_add_row(app->right_props_box, _("Autoconnect"),
                      info->autoconnect ? _("Yes") : _("No"));
    {
        char *rate = format_rate_kbps(info->rate_kbps);
        inspector_add_row(app->right_props_box, _("Bandwidth"), rate);
        g_free(rate);
    }

    guint uses =
        ncs_history_count_since(&app->history, info->uuid, app->prefs.frequent_days, ncs_now_unix());
    char *uses_s = g_strdup_printf("%u / %u d", uses, app->prefs.frequent_days);
    inspector_add_row(app->right_props_box, _("Uses"), uses_s);
    g_free(uses_s);

    char *ago = format_last_used(ncs_history_last_used(&app->history, info->uuid), ncs_now_unix());
    inspector_add_row(app->right_props_box, _("Recent"), ago);
    g_free(ago);

    if (info->iface || (info->id && ncs_iface_looks_like_bridge(info->id))) {
        const char *br_iface = info->iface && *info->iface ? info->iface : info->id;
        char *full = ncs_bridge_describe(br_iface);
        if (full && *full) {
            inspector_add_row(app->right_props_box, _("Purpose"), full);
        }
        g_free(full);
    } else if (info->detail && *info->detail) {
        inspector_add_row(app->right_props_box, _("Purpose"), info->detail);
    }

    GPtrArray *extra = ncs_conn_props_collect(app->nm, info);
    for (guint i = 0; i < extra->len; i++) {
        NcsPropRow *r = g_ptr_array_index(extra, i);
        inspector_add_row(app->right_props_box, r->key, r->value);
    }
    ncs_prop_rows_free(extra);
}

GtkWidget *ui_inspector_build(AppState *app) {
    GtkWidget *pane = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(pane, "ncs-right-pane");
    gtk_widget_set_size_request(pane, 320, -1);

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
