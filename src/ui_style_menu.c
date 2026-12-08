/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "ui_connections_private.h"
#include "stock_icons.h"

#include <bas/locale/i18n.h>

#include <stdio.h>
#include <string.h>

static GHashTable *group_color_providers; /* "RRGGBB" -> GtkCssProvider* */
static gboolean group_colors_dark;

static const char *color_class_key(const char *hex) {
    if (!hex || hex[0] != '#' || strlen(hex) != 7) {
        return NULL;
    }
    return hex + 1;
}

static char *mix_hex_toward(const char *hex, double toward, double amount) {
    unsigned int r = 0, g = 0, b = 0;
    if (!hex || sscanf(hex, "#%02x%02x%02x", &r, &g, &b) != 3) {
        return g_strdup("#9A9A9A");
    }
    amount = CLAMP(amount, 0.0, 1.0);
    int nr = (int)(r * (1.0 - amount) + toward * amount + 0.5);
    int ng = (int)(g * (1.0 - amount) + toward * amount + 0.5);
    int nb = (int)(b * (1.0 - amount) + toward * amount + 0.5);
    return g_strdup_printf("#%02X%02X%02X", CLAMP(nr, 0, 255), CLAMP(ng, 0, 255), CLAMP(nb, 0, 255));
}

static char *mix_hex_toward_gray(const char *hex, double toward_gray) {
    return mix_hex_toward(hex, 0x9A, toward_gray);
}

/* Text/icon tint from a group swatch: darker on light themes, lighter on dark. */
static char *adapt_group_ink(const char *hex, gboolean dark) {
    return mix_hex_toward(hex, dark ? 255.0 : 0.0, dark ? 0.42 : 0.36);
}

static void drop_group_color_provider(gpointer key, gpointer value, gpointer user_data) {
    (void)key;
    (void)user_data;
    gtk_style_context_remove_provider_for_display(gdk_display_get_default(),
                                                  GTK_STYLE_PROVIDER(value));
}

void ui_group_colors_retheme(AppState *app) {
    const NcsTheme *theme = ncs_theme_find(app && app->prefs.theme ? app->prefs.theme : NULL);
    gboolean dark = theme && theme->dark;
    if (group_color_providers) {
        g_hash_table_foreach(group_color_providers, drop_group_color_provider, NULL);
        g_hash_table_remove_all(group_color_providers);
    }
    group_colors_dark = dark;
    if (!app || !app->groups.groups) {
        return;
    }
    for (guint i = 0; i < app->groups.groups->len; i++) {
        NcsGroup *g = g_ptr_array_index(app->groups.groups, i);
        if (g && g->color && *g->color) {
            ui_apply_group_color_class(NULL, g->color); /* ensure CSS only */
        }
    }
}

/* Swatch chrome used to live in style.css; keep a tiny provider so colors show
 * even when data/style.css is empty. */
void ui_prepare_themed_dialog(GtkWidget *dialog) {
    if (!dialog) {
        return;
    }
    gtk_widget_add_css_class(dialog, "ncs-window");
}

static void on_btn_destroy_unparent_popover(GtkWidget *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *pop = user_data;
    if (GTK_IS_WIDGET(pop) && gtk_widget_get_parent(pop)) {
        gtk_widget_unparent(pop);
    }
}

void ui_ensure_swatch_base_css(void) {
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
        "}\n"
        "window.ncs-window .ncs-col-resize {\n"
        "  min-width: 6px;\n"
        "  opacity: 0.35;\n"
        "  border-left: 1px solid alpha(currentColor, 0.45);\n"
        "}\n"
        "window.ncs-window .ncs-col-resize:hover {\n"
        "  opacity: 0.9;\n"
        "  background: alpha(currentColor, 0.12);\n"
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
    ui_ensure_swatch_base_css();
    if (!group_color_providers) {
        group_color_providers =
            g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    }
    if (g_hash_table_contains(group_color_providers, key)) {
        return;
    }
    char *ink = adapt_group_ink(hex, group_colors_dark);
    char *dim = mix_hex_toward_gray(ink, 0.45);
    char *lighter = mix_hex_toward_gray(ink, 0.65);
    /* window.ncs-window + ncs-gc raises specificity above theme state colors.
     * Swatch keeps the vivid pick; labels/icons use adapted ink. */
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
        /* 21 keys then adapted ink */ key, key, key, key, key, key, key, key, key, key, key, key,
        key, key, key, key, key, key, key, key, key, ink,
        /* selected bg uses vivid pick */ key, hex, key, hex,
        /* unavailable / never-used */ key, key, key, dim, key, key, key, lighter,
        /* swatch keeps vivid */ key, hex);
    GtkCssProvider *prov = gtk_css_provider_new();
    gtk_css_provider_load_from_string(prov, css);
    g_free(css);
    g_free(ink);
    g_free(dim);
    g_free(lighter);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(prov),
                                               GTK_STYLE_PROVIDER_PRIORITY_USER + 100);
    g_hash_table_insert(group_color_providers, g_strdup(key), prov);
}

void ui_apply_group_color_class(GtkWidget *widget, const char *hex) {
    if (!hex) {
        return;
    }
    ensure_group_color_css(hex);
    if (!widget) {
        return;
    }
    const char *key = color_class_key(hex);
    if (!key) {
        return;
    }
    char *cls = g_strdup_printf("ncs-gc-%s", key);
    gtk_widget_add_css_class(widget, cls);
    g_free(cls);
}

void ui_apply_conn_group_color(GtkWidget *widget, AppState *app, const NcsConnInfo *info) {
    if (!widget || !app || !info) {
        return;
    }
    NcsGroup *g = ncs_groups_primary_for_uuid(&app->groups, info->uuid);
    if (g && g->color && *g->color) {
        ui_apply_group_color_class(widget, g->color);
    }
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
    gtk_widget_add_css_class(sub, "ncs-menu-popover");
    gtk_popover_set_child(GTK_POPOVER(sub), sub_box);
    gtk_popover_set_position(GTK_POPOVER(sub), GTK_POS_RIGHT);
    gtk_popover_set_has_arrow(GTK_POPOVER(sub), FALSE);
    gtk_popover_set_autohide(GTK_POPOVER(sub), TRUE);
    gtk_widget_set_parent(sub, btn);
    gtk_widget_insert_action_group(sub, "theme", actions);
    g_signal_connect(btn, "destroy", G_CALLBACK(on_btn_destroy_unparent_popover), sub);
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
    gtk_box_append(GTK_BOX(box), ui_ctx_menu_separator());
    gtk_box_append(GTK_BOX(box), theme_submenu_button(_("Vibe (light)"), "tabler:palette",
                                                      vibe_light, cur_norm, ag));
    gtk_box_append(GTK_BOX(box),
                   theme_submenu_button(_("Vibe (dark)"), "tabler:droplet", vibe_dark, cur_norm, ag));
    gtk_box_append(GTK_BOX(box), ui_ctx_menu_separator());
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
    gtk_widget_add_css_class(popover, "ncs-menu-popover");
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
