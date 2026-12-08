/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "config.h"
#include "stock_icons.h"
#include "ui_connections_private.h"

#include <bas/locale/i18n.h>

#include <string.h>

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
    GtkWidget *img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), 18);
    ncs_stock_icon_apply(GTK_IMAGE(img), icon, NULL, "image-missing-symbolic");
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
    ui_prepare_themed_dialog(dialog);
    gtk_window_set_transient_for(GTK_WINDOW(dialog), app->window);
    gtk_window_set_modal(GTK_WINDOW(dialog), FALSE);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), TRUE);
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
        {"tabler:logout", "Ctrl+Q", N_("Quit")},
        {"tabler:refresh", "F5 / Ctrl+R", N_("Refresh")},
        {"tabler:device-desktop", "F11", N_("Toggle fullscreen")},
        {"tabler:zoom-in", "Ctrl++ / Ctrl+Wheel", N_("Zoom icon view in")},
        {"tabler:zoom-out", "Ctrl+- / Ctrl+Wheel", N_("Zoom icon view out")},
        {"tabler:zoom-reset", "Ctrl+0", N_("Reset icon zoom")},
        {"tabler:keyboard", "Ctrl+/", N_("This shortcuts window")},
        {"tabler:color-swatch", "Ctrl+,", N_("Style list")},
        {"tabler:color-swatch", "Ctrl+Shift+PgUp/PgDn", N_("Cycle theme")},
        {"tabler:menu-2", "F1", N_("Toggle menu labels")},
        {"tabler:list-details", "F2", N_("Toggle properties pane")},
        {"tabler:info-circle", "F3", N_("About")},
        {"tabler:arrows-maximize", "F4", N_("Toggle large UI")},
        {"tabler:layout-grid", "Ctrl+1", N_("Icons view")},
        {"tabler:list", "Ctrl+2", N_("List view")},
        {"tabler:wifi", "Ctrl+S", N_("Wi-Fi scanner")},
        {"tabler:wifi", "Ctrl+W", N_("Wireless")},
        {"tabler:plug", "Ctrl+E", N_("Wired")},
        {"tabler:cloud-network", "Ctrl+V", N_("VPN")},
        {"tabler:building-bridge", "Ctrl+B", N_("Bridge")},
        {"tabler:bluetooth", "Ctrl+T", N_("Bluetooth")},
        {"tabler:network", "Ctrl+O", N_("System")},
        {"tabler:list", "Ctrl+A", N_("All connections")},
        {"tabler:star", "Ctrl+Y", N_("Favorites")},
        {"tabler:arrows-split", "Ctrl+F", N_("Frequent")},
        {"tabler:history", "Ctrl+H", N_("History")},
        {"tabler:eye", "Ctrl+U", N_("Toggle show unused / hidden")},
        {"tabler:arrows-split", "Ctrl+G", N_("Toggle grouping")},
        {"tabler:plug-connected", "Enter", N_("Connect / disconnect selected")},
        {"tabler:eye-off", "Del", N_("Hide / unhide selected")},
        {"tabler:x", "Esc", N_("Clear selection")},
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
    ui_prepare_themed_dialog(dialog);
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

static gboolean locale_is_zh(void) {
    const gchar *const *langs = g_get_language_names();
    for (int i = 0; langs && langs[i]; i++) {
        if (g_str_has_prefix(langs[i], "zh")) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Parse debian/changelog: join hard-wrapped bullet continuations into soft lines. */
static char *load_changelog_formatted(void) {
    char *path = NULL;
    if (locale_is_zh()) {
        const char *extra_zh[] = {"../../debian/changelog-zh_CN",
                                  "/usr/share/doc/nm-connection-screen/changelog-zh_CN", NULL};
        path = find_data_file("debian/changelog-zh_CN", extra_zh);
    }
    if (!path) {
        const char *extra[] = {"../../debian/changelog",
                               "/usr/share/doc/nm-connection-screen/changelog", NULL};
        path = find_data_file("debian/changelog", extra);
    }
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
    ui_prepare_themed_dialog(dialog);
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
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_hexpand(scroll, TRUE);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), FALSE);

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

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), page);
    app->about_page = page;
    return scroll;
}
