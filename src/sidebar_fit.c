/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app_sidebar.h"

#include <string.h>

void app_sidebar_tag_fit(GtkWidget *w, const char *key, int prio, int sub, const char *kind,
                         const char *section) {
    if (!w) {
        return;
    }
    if (key) {
        g_object_set_data_full(G_OBJECT(w), "ncs-fit-key", g_strdup(key), g_free);
    }
    g_object_set_data(G_OBJECT(w), "ncs-fit-prio", GINT_TO_POINTER(prio));
    g_object_set_data(G_OBJECT(w), "ncs-fit-sub", GINT_TO_POINTER(sub));
    if (kind) {
        g_object_set_data_full(G_OBJECT(w), "ncs-fit-kind", g_strdup(kind), g_free);
    }
    if (section) {
        g_object_set_data_full(G_OBJECT(w), "ncs-fit-section", g_strdup(section), g_free);
    }
}

static int measure_nat_h(GtkWidget *w, int for_width) {
    int nat = 0;
    if (!w) {
        return 0;
    }
    gtk_widget_measure(w, GTK_ORIENTATION_VERTICAL, for_width > 0 ? for_width : -1, NULL, &nat, NULL,
                       NULL);
    return MAX(nat, 0);
}

static gboolean widget_fit_selected(AppState *app, GtkWidget *w) {
    const char *key = g_object_get_data(G_OBJECT(w), "ncs-fit-key");
    if (!key) {
        return FALSE;
    }
    if (strcmp(key, "exit") == 0) {
        return TRUE;
    }
    const char *page = app->stack ? gtk_stack_get_visible_child_name(app->stack) : NULL;
    if (page && strcmp(page, "scanner") == 0) {
        return strcmp(key, "wifiscan") == 0;
    }
    if (page && strcmp(page, "about") == 0) {
        return strcmp(key, "about") == 0;
    }
    const char *sel = app->selected_group_id ? app->selected_group_id : "wireless";
    if (strcmp(key, sel) == 0) {
        return TRUE;
    }
    if (strcmp(key, "group-child") == 0) {
        const char *id = g_object_get_data(G_OBJECT(w), "nav-id");
        return id && sel && strcmp(id, sel) == 0;
    }
    if (strcmp(key, "groups") == 0) {
        /* Keep Groups header when a user group / ungrouped is selected. */
        static const char *builtins[] = {
            "all",      "wireless", "wired",    "vpn",      "bridge", "bluetooth",
            "other",    "favorites", "frequent", "history", NULL};
        for (int i = 0; builtins[i]; i++) {
            if (strcmp(sel, builtins[i]) == 0) {
                return FALSE;
            }
        }
        return TRUE;
    }
    return FALSE;
}

typedef struct {
    GtkWidget *w;
    int prio;
    int sub;
    int height;
    gboolean selected;
    gboolean keep;
} FitItem;

static int cmp_fit_item(gconstpointer a, gconstpointer b) {
    const FitItem *ia = a;
    const FitItem *ib = b;
    if (ia->prio != ib->prio) {
        return ia->prio - ib->prio;
    }
    if (ia->sub != ib->sub) {
        return ia->sub - ib->sub;
    }
    return 0;
}

static void sidebar_fit_apply(AppState *app) {
    if (!app || !app->sidebar || !app->sidebar_rail) {
        return;
    }
    int avail = gtk_widget_get_height(app->sidebar);
    if (avail <= 1) {
        return;
    }
    int for_w = gtk_widget_get_width(app->sidebar_rail);
    if (for_w <= 0) {
        for_w = gtk_widget_get_width(app->sidebar);
    }

    GArray *items = g_array_new(FALSE, FALSE, sizeof(FitItem));
    GPtrArray *sections = g_ptr_array_new();
    GPtrArray *seps = g_ptr_array_new();

    /* Reveal everything first so measures are natural. */
    if (app->sidebar_brand_box && !app->sidebar_compact) {
        gtk_widget_set_visible(app->sidebar_brand_box, TRUE);
    }
    if (app->sidebar_box) {
        for (GtkWidget *c = gtk_widget_get_first_child(app->sidebar_box); c;
             c = gtk_widget_get_next_sibling(c)) {
            gtk_widget_set_visible(c, TRUE);
            const char *kind = g_object_get_data(G_OBJECT(c), "ncs-fit-kind");
            if (kind && strcmp(kind, "section") == 0) {
                g_ptr_array_add(sections, c);
                continue;
            }
            if (kind && strcmp(kind, "sep") == 0) {
                g_ptr_array_add(seps, c);
                continue;
            }
            if (!kind || strcmp(kind, "item") != 0) {
                continue;
            }
            FitItem it = {
                .w = c,
                .prio = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "ncs-fit-prio")),
                .sub = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "ncs-fit-sub")),
                .height = measure_nat_h(c, for_w),
                .selected = widget_fit_selected(app, c),
                .keep = FALSE,
            };
            g_array_append_val(items, it);
        }
    }

    GtkWidget *footer_candidates[] = {app->footer_keys_btn, app->footer_style_btn,
                                      app->footer_exit_btn, NULL};
    for (int i = 0; footer_candidates[i]; i++) {
        GtkWidget *c = footer_candidates[i];
        if (!c) {
            continue;
        }
        gtk_widget_set_visible(c, TRUE);
        FitItem it = {
            .w = c,
            .prio = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "ncs-fit-prio")),
            .sub = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "ncs-fit-sub")),
            .height = measure_nat_h(c, for_w),
            .selected = widget_fit_selected(app, c),
            .keep = FALSE,
        };
        g_array_append_val(items, it);
    }

    if (app->sidebar_brand_box && !app->sidebar_compact) {
        FitItem it = {
            .w = app->sidebar_brand_box,
            .prio = NCS_FIT_BRAND,
            .sub = 0,
            .height = measure_nat_h(app->sidebar_brand_box, for_w),
            .selected = FALSE,
            .keep = FALSE,
        };
        app_sidebar_tag_fit(app->sidebar_brand_box, "brand", NCS_FIT_BRAND, 0, "item", NULL);
        g_array_append_val(items, it);
    }

    int footer_chrome = 0;
    if (app->sidebar_footer) {
        footer_chrome += gtk_widget_get_margin_top(app->sidebar_footer) +
                         gtk_widget_get_margin_bottom(app->sidebar_footer);
    }
    int box_spacing = app->sidebar_box ? gtk_box_get_spacing(GTK_BOX(app->sidebar_box)) : 0;
    int footer_spacing =
        app->sidebar_footer ? gtk_box_get_spacing(GTK_BOX(app->sidebar_footer)) : 0;

    /* Reserve selected + exit first. */
    int used = footer_chrome;
    int kept_nav = 0;
    int kept_footer_tools = 0;
    gboolean kept_exit = FALSE;
    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        if (!it->selected) {
            continue;
        }
        it->keep = TRUE;
        used += it->height;
        const char *key = g_object_get_data(G_OBJECT(it->w), "ncs-fit-key");
        if (key && strcmp(key, "exit") == 0) {
            kept_exit = TRUE;
            used += footer_spacing;
        } else if (it->w == app->footer_style_btn || it->w == app->footer_keys_btn) {
            kept_footer_tools++;
        } else if (it->w != app->sidebar_brand_box) {
            kept_nav++;
        }
    }

    g_array_sort(items, cmp_fit_item);
    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        if (it->keep) {
            continue;
        }
        int extra = it->height;
        const char *key = g_object_get_data(G_OBJECT(it->w), "ncs-fit-key");
        gboolean is_exit = key && strcmp(key, "exit") == 0;
        gboolean is_tool = it->w == app->footer_style_btn || it->w == app->footer_keys_btn;
        gboolean is_brand = it->w == app->sidebar_brand_box;
        if (is_exit && !kept_exit) {
            extra += footer_spacing;
        } else if (is_tool) {
            if (kept_footer_tools == 0 && kept_exit) {
                extra += footer_spacing;
            }
        } else if (!is_brand && kept_nav > 0) {
            extra += box_spacing;
        }
        if (used + extra > avail) {
            continue;
        }
        it->keep = TRUE;
        used += extra;
        if (is_exit) {
            kept_exit = TRUE;
        } else if (is_tool) {
            kept_footer_tools++;
        } else if (!is_brand) {
            kept_nav++;
        }
    }

    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        gtk_widget_set_visible(it->w, it->keep);
    }

    for (guint i = 0; i < sections->len; i++) {
        GtkWidget *sec = sections->pdata[i];
        const char *sid = g_object_get_data(G_OBJECT(sec), "ncs-fit-section");
        gboolean show = FALSE;
        if (sid) {
            for (guint j = 0; j < items->len; j++) {
                FitItem *it = &g_array_index(items, FitItem, j);
                if (!it->keep) {
                    continue;
                }
                const char *isec = g_object_get_data(G_OBJECT(it->w), "ncs-fit-section");
                if (isec && strcmp(isec, sid) == 0) {
                    show = TRUE;
                    break;
                }
            }
        }
        gtk_widget_set_visible(sec, show);
    }

    for (guint i = 0; i < seps->len; i++) {
        GtkWidget *sep = seps->pdata[i];
        gboolean before = FALSE;
        for (GtkWidget *c = gtk_widget_get_first_child(app->sidebar_box); c && c != sep;
             c = gtk_widget_get_next_sibling(c)) {
            if (!gtk_widget_get_visible(c)) {
                continue;
            }
            const char *kind = g_object_get_data(G_OBJECT(c), "ncs-fit-kind");
            if (kind && strcmp(kind, "sep") == 0) {
                continue;
            }
            before = TRUE;
            break;
        }
        gboolean after = FALSE;
        for (GtkWidget *n = gtk_widget_get_next_sibling(sep); n; n = gtk_widget_get_next_sibling(n)) {
            if (!gtk_widget_get_visible(n)) {
                continue;
            }
            const char *kind = g_object_get_data(G_OBJECT(n), "ncs-fit-kind");
            if (kind && strcmp(kind, "sep") == 0) {
                continue;
            }
            after = TRUE;
            break;
        }
        gtk_widget_set_visible(sep, before && after);
    }

    if (app->footer_tools) {
        gtk_widget_set_visible(app->footer_tools, kept_footer_tools > 0);
    }

    g_array_free(items, TRUE);
    g_ptr_array_free(sections, TRUE);
    g_ptr_array_free(seps, TRUE);
}

static gboolean sidebar_fit_idle(gpointer user_data) {
    AppState *app = user_data;
    if (app && app->sidebar) {
        g_object_set_data(G_OBJECT(app->sidebar), "ncs-fit-idle", NULL);
    }
    sidebar_fit_apply(app);
    return G_SOURCE_REMOVE;
}

void app_sidebar_queue_fit(AppState *app) {
    if (!app || !app->sidebar) {
        return;
    }
    if (g_object_get_data(G_OBJECT(app->sidebar), "ncs-fit-idle")) {
        return;
    }
    guint id = g_idle_add(sidebar_fit_idle, app);
    g_object_set_data(G_OBJECT(app->sidebar), "ncs-fit-idle", GUINT_TO_POINTER(id));
}

static gboolean on_sidebar_fit_tick(GtkWidget *widget, GdkFrameClock *clock, gpointer user_data) {
    (void)clock;
    AppState *app = user_data;
    int h = gtk_widget_get_height(widget);
    int prev = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), "ncs-fit-last-h"));
    if (h > 1 && h != prev) {
        g_object_set_data(G_OBJECT(widget), "ncs-fit-last-h", GINT_TO_POINTER(h));
        app_sidebar_queue_fit(app);
    }
    return G_SOURCE_CONTINUE;
}

void app_sidebar_install_fit_watch(AppState *app) {
    if (!app || !app->sidebar) {
        return;
    }
    if (g_object_get_data(G_OBJECT(app->sidebar), "ncs-fit-tick")) {
        return;
    }
    gtk_widget_add_tick_callback(app->sidebar, on_sidebar_fit_tick, app, NULL);
    g_object_set_data(G_OBJECT(app->sidebar), "ncs-fit-tick", GINT_TO_POINTER(1));
}
