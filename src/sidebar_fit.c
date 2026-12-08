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
    gboolean is_exit;
    gboolean is_tool;
    gboolean is_brand;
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

static GtkWidget *section_widget_for(GPtrArray *sections, const char *sid) {
    if (!sections || !sid) {
        return NULL;
    }
    for (guint i = 0; i < sections->len; i++) {
        GtkWidget *sec = sections->pdata[i];
        const char *id = g_object_get_data(G_OBJECT(sec), "ncs-fit-section");
        if (id && strcmp(id, sid) == 0) {
            return sec;
        }
    }
    return NULL;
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
                .is_exit = FALSE,
                .is_tool = FALSE,
                .is_brand = FALSE,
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
        const char *key = g_object_get_data(G_OBJECT(c), "ncs-fit-key");
        FitItem it = {
            .w = c,
            .prio = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "ncs-fit-prio")),
            .sub = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(c), "ncs-fit-sub")),
            .height = measure_nat_h(c, for_w),
            .selected = widget_fit_selected(app, c),
            .keep = FALSE,
            .is_exit = key && strcmp(key, "exit") == 0,
            .is_tool = (c == app->footer_style_btn || c == app->footer_keys_btn),
            .is_brand = FALSE,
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
            .is_exit = FALSE,
            .is_tool = FALSE,
            .is_brand = TRUE,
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

    /* Exit is pinned: always reserve it (and footer chrome) before anything else. */
    int exit_h = 0;
    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        if (it->is_exit) {
            it->keep = TRUE;
            exit_h = it->height;
            break;
        }
    }
    int budget = avail - footer_chrome - exit_h;
    if (budget < 0) {
        budget = 0;
    }

    int used = 0;
    int kept_nav = 0;
    int kept_footer_tools = 0;
    /* Keys are stable "ncs-fit-section" strings owned by the widgets. */
    GHashTable *paid_sections = g_hash_table_new(g_str_hash, g_str_equal);

    /* Selected nav (not exit) always kept — charged against the exit-reserved budget. */
    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        if (it->is_exit || !it->selected) {
            continue;
        }
        int extra = it->height;
        const char *isec = g_object_get_data(G_OBJECT(it->w), "ncs-fit-section");
        if (isec && !g_hash_table_contains(paid_sections, isec)) {
            GtkWidget *sec = section_widget_for(sections, isec);
            if (sec) {
                extra += measure_nat_h(sec, for_w);
            }
        }
        if (it->is_tool) {
            if (kept_footer_tools == 0) {
                extra += footer_spacing;
            }
        } else if (!it->is_brand && kept_nav > 0) {
            extra += box_spacing;
        }
        it->keep = TRUE;
        used += extra;
        if (isec) {
            g_hash_table_add(paid_sections, (gpointer)isec);
        }
        if (it->is_tool) {
            kept_footer_tools++;
        } else if (!it->is_brand) {
            kept_nav++;
        }
    }
    if (used > budget) {
        used = budget; /* remaining optional items get nothing */
    }

    g_array_sort(items, cmp_fit_item);
    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        if (it->keep || it->is_exit) {
            continue;
        }
        int extra = it->height;
        const char *isec = g_object_get_data(G_OBJECT(it->w), "ncs-fit-section");
        if (isec && !g_hash_table_contains(paid_sections, isec)) {
            GtkWidget *sec = section_widget_for(sections, isec);
            if (sec) {
                extra += measure_nat_h(sec, for_w);
            }
        }
        if (it->is_tool) {
            if (kept_footer_tools == 0) {
                extra += footer_spacing;
            }
        } else if (!it->is_brand && kept_nav > 0) {
            extra += box_spacing;
        }
        if (used + extra > budget) {
            continue;
        }
        it->keep = TRUE;
        used += extra;
        if (isec) {
            g_hash_table_add(paid_sections, (gpointer)isec);
        }
        if (it->is_tool) {
            kept_footer_tools++;
        } else if (!it->is_brand) {
            kept_nav++;
        }
    }

    /* Apply item visibility — exit always on. */
    for (guint i = 0; i < items->len; i++) {
        FitItem *it = &g_array_index(items, FitItem, i);
        gtk_widget_set_visible(it->w, it->is_exit ? TRUE : it->keep);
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
    if (app->footer_exit_btn) {
        gtk_widget_set_visible(app->footer_exit_btn, TRUE);
    }
    if (app->sidebar_footer) {
        gtk_widget_set_visible(app->sidebar_footer, TRUE);
        gtk_widget_set_valign(app->sidebar_footer, GTK_ALIGN_END);
    }

    g_hash_table_destroy(paid_sections);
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
    int w = gtk_widget_get_width(widget);
    int prev_h = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), "ncs-fit-last-h"));
    int prev_w = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), "ncs-fit-last-w"));
    if (h > 1 && h != prev_h) {
        g_object_set_data(G_OBJECT(widget), "ncs-fit-last-h", GINT_TO_POINTER(h));
        app_sidebar_queue_fit(app);
    }
    if (app && app->sidebar_compact && w > 1 && w != prev_w) {
        g_object_set_data(G_OBJECT(widget), "ncs-fit-last-w", GINT_TO_POINTER(w));
        /* Compact rail must match sash width or icons sit left of center. */
        app->prefs.sidebar_width = w;
        app_sidebar_sync_rail_width(app);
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
