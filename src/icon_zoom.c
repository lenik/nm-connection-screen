/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "ui_connections_private.h"

static int sidebar_font_em_px(const AppState *app) {
    int px = 16;
    GtkWidget *widget = NULL;
    if (app && app->window) {
        widget = GTK_WIDGET(app->window);
    } else if (app && app->sidebar) {
        widget = app->sidebar;
    }
    if (widget) {
        PangoContext *pc = gtk_widget_get_pango_context(widget);
        if (pc) {
            const PangoFontDescription *fd = pango_context_get_font_description(pc);
            if (fd) {
                int size = pango_font_description_get_size(fd);
                if (size > 0) {
                    double pts = (double)size / PANGO_SCALE;
                    if (!pango_font_description_get_size_is_absolute(fd)) {
                        px = (int)(pts * 96.0 / 72.0 + 0.5);
                    } else {
                        px = (int)(pts + 0.5);
                    }
                }
            }
        }
    }
    if (px < 12) {
        px = 12;
    }
    return px;
}

int app_compact_sidebar_width(const AppState *app) {
    /* Icon-only rail: glyph + modest padding (keep tight so icons read centered). */
    int glyph = app_chrome_icon_size(app, 26);
    return glyph + 20;
}

int app_expanded_sidebar_width(const AppState *app) {
    /* Room for icon + Chinese labels (e.g.「VPN 连接」) + margins. */
    return 16 * sidebar_font_em_px(app);
}

int app_sidebar_max_width(const AppState *app) {
    /* Allow a little extra empty space past the natural menu width. */
    return 20 * sidebar_font_em_px(app);
}

int app_chrome_icon_size(const AppState *app, int base_px) {
    if (base_px < 1) {
        base_px = 1;
    }
    if (app && app->prefs.large_icons) {
        return base_px * 2;
    }
    return base_px;
}

double app_icon_zoom(const AppState *app) {
    if (!app) {
        return 1.0;
    }
    double z = app->prefs.icon_zoom > 0.0 ? app->prefs.icon_zoom : 1.0;
    /* -l/--large is chrome + font; connection tile size uses icon_zoom. */
    if (z < 0.5) {
        return 0.5;
    }
    if (z > 3.0) {
        return 3.0;
    }
    return z;
}

void app_set_icon_zoom(AppState *app, double zoom, gboolean user) {
    if (!app) {
        return;
    }
    if (zoom < 0.5) {
        zoom = 0.5;
    }
    if (zoom > 3.0) {
        zoom = 3.0;
    }
    app->prefs.icon_zoom = zoom;
    if (user) {
        app->prefs.icon_zoom_user = TRUE;
        app_persist_all(app);
    }
    ui_connections_reload_items(app);
}

void app_icon_zoom_step(AppState *app, int dir) {
    if (!app) {
        return;
    }
    if (dir == 0) {
        app_set_icon_zoom(app, 1.0, TRUE);
        return;
    }
    double z = app->prefs.icon_zoom > 0.0 ? app->prefs.icon_zoom : 1.0;
    if (dir > 0) {
        z *= 1.15;
    } else {
        z /= 1.15;
    }
    app_set_icon_zoom(app, z, TRUE);
}

void app_set_large_icons(AppState *app, gboolean large, gboolean user) {
    if (!app) {
        return;
    }
    app->prefs.large_icons = large;
    if (user) {
        app->prefs.large_icons_user = TRUE;
        app_persist_all(app);
    }
    if (app->window) {
        if (large) {
            gtk_widget_add_css_class(GTK_WIDGET(app->window), "ncs-large");
        } else {
            gtk_widget_remove_css_class(GTK_WIDGET(app->window), "ncs-large");
        }
    }
    /* Refresh chrome (sidebar / footer / toolbar); connection tiles unchanged. */
    if (app->sidebar) {
        if (app->sidebar_compact) {
            app->prefs.sidebar_width = app_compact_sidebar_width(app);
            if (app->paned) {
                gtk_paned_set_position(GTK_PANED(app->paned), app->prefs.sidebar_width);
            }
        }
        app_sidebar_apply_mode(app);
    }
}
