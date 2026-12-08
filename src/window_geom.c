/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "window_geom.h"

#ifdef GDK_WINDOWING_X11
#include <gdk/x11/gdkx.h>
#endif

/* ~1 inch connection tile (incl. margin) from monitor mm + font DPI. */
static double auto_fullscreen_icon_zoom(GtkWindow *window) {
    double ppi = 96.0;
    if (window) {
        GdkDisplay *display = gtk_widget_get_display(GTK_WIDGET(window));
        GdkMonitor *mon = NULL;
        gboolean mon_owned = FALSE;
        GtkNative *native = gtk_widget_get_native(GTK_WIDGET(window));
        if (native) {
            GdkSurface *surface = gtk_native_get_surface(native);
            if (surface) {
                mon = gdk_display_get_monitor_at_surface(display, surface);
            }
        }
        if (!mon) {
            GListModel *list = gdk_display_get_monitors(display);
            if (list && g_list_model_get_n_items(list) > 0) {
                mon = g_list_model_get_item(list, 0);
                mon_owned = mon != NULL;
            }
        }
        if (mon) {
            GdkRectangle geo;
            gdk_monitor_get_geometry(mon, &geo);
            int w_mm = gdk_monitor_get_width_mm(mon);
            if (w_mm > 0 && geo.width > 0) {
                ppi = (double)geo.width / ((double)w_mm / 25.4);
            }
            if (mon_owned) {
                g_object_unref(mon);
            }
        }
        GtkSettings *settings = gtk_settings_get_for_display(display);
        int xft_dpi = 0;
        g_object_get(settings, "gtk-xft-dpi", &xft_dpi, NULL);
        if (xft_dpi > 0) {
            double font_ppi = (double)xft_dpi / 1024.0;
            if (font_ppi > ppi) {
                ppi = font_ppi;
            }
        }
    }
    double zoom = ppi / 112.0;
    if (zoom < 0.85) {
        zoom = 0.85;
    }
    if (zoom > 2.5) {
        zoom = 2.5;
    }
    return zoom;
}

void ncs_window_apply_fullscreen_chrome(AppState *app) {
    if (!app || !app->window) {
        return;
    }
    gboolean fs = gtk_window_is_fullscreen(app->window);
    if (!app->prefs.icon_zoom_user) {
        if (fs) {
            app_set_icon_zoom(app, auto_fullscreen_icon_zoom(app->window), FALSE);
        } else {
            app_set_icon_zoom(app, 1.0, FALSE);
        }
    }
    if (!app->prefs.large_icons_user) {
        app_set_large_icons(app, fs, FALSE);
    }
}

static void on_window_fullscreened(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)obj;
    (void)pspec;
    ncs_window_apply_fullscreen_chrome(user_data);
}

static void persist_window_size(AppState *app) {
    if (!app || !app->window || gtk_window_is_fullscreen(app->window)) {
        return;
    }
    int w = gtk_widget_get_width(GTK_WIDGET(app->window));
    int h = gtk_widget_get_height(GTK_WIDGET(app->window));
    if (w >= 640 && h >= 480) {
        app->prefs.window_width = w;
        app->prefs.window_height = h;
        app_persist_all(app);
    }
}

static gboolean on_window_close_request(GtkWindow *window, gpointer user_data) {
    (void)window;
    persist_window_size(user_data);
    return FALSE;
}

static void center_window_on_monitor(GtkWindow *window) {
    if (!window) {
        return;
    }
    GtkNative *native = gtk_widget_get_native(GTK_WIDGET(window));
    if (!native) {
        return;
    }
    GdkSurface *surface = gtk_native_get_surface(native);
    if (!surface) {
        return;
    }
    GdkDisplay *display = gdk_surface_get_display(surface);
    GdkMonitor *mon = gdk_display_get_monitor_at_surface(display, surface);
    if (!mon) {
        return;
    }
    GdkRectangle geo;
    gdk_monitor_get_geometry(mon, &geo);
    int w = gtk_widget_get_width(GTK_WIDGET(window));
    int h = gtk_widget_get_height(GTK_WIDGET(window));
    if (w <= 1 || h <= 1) {
        gtk_window_get_default_size(window, &w, &h);
    }
    if (w <= 0) {
        w = 1220;
    }
    if (h <= 0) {
        h = 780;
    }
    int x = geo.x + (geo.width - w) / 2;
    int y = geo.y + (geo.height - h) / 2;
#ifdef GDK_WINDOWING_X11
    if (GDK_IS_X11_DISPLAY(display)) {
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        Display *xdpy = gdk_x11_display_get_xdisplay(display);
        Window xid = gdk_x11_surface_get_xid(surface);
        XMoveWindow(xdpy, xid, x, y);
        G_GNUC_END_IGNORE_DEPRECATIONS
        return;
    }
#endif
    (void)x;
    (void)y;
}

static void on_window_map_center(GtkWidget *widget, gpointer user_data) {
    AppState *app = user_data;
    if (g_object_get_data(G_OBJECT(widget), "ncs-centered")) {
        return;
    }
    g_object_set_data(G_OBJECT(widget), "ncs-centered", GINT_TO_POINTER(1));
    if (app && app->fullscreen) {
        return;
    }
    center_window_on_monitor(GTK_WINDOW(widget));
}

void ncs_window_geom_connect(AppState *app) {
    if (!app || !app->window) {
        return;
    }
    g_signal_connect(app->window, "notify::fullscreened", G_CALLBACK(on_window_fullscreened), app);
    g_signal_connect(app->window, "close-request", G_CALLBACK(on_window_close_request), app);
    g_signal_connect(GTK_WIDGET(app->window), "map", G_CALLBACK(on_window_map_center), app);
}
