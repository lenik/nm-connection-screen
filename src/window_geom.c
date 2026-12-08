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

static void prefs_size_for_mode(const NcsPrefs *p, gboolean compact, int *w_out, int *h_out) {
    int w = compact ? p->window_width_compact : p->window_width;
    int h = compact ? p->window_height_compact : p->window_height;
    if (w <= 0) {
        w = compact ? 1000 : 1220;
    }
    if (h <= 0) {
        h = compact ? 700 : 780;
    }
    if (w < 200) {
        w = 200;
    }
    if (h < 100) {
        h = 100;
    }
    if (w_out) {
        *w_out = w;
    }
    if (h_out) {
        *h_out = h;
    }
}

static void prefs_store_size_for_mode(NcsPrefs *p, gboolean compact, int w, int h) {
    if (w < 200 || h < 100) {
        return;
    }
    if (compact) {
        p->window_width_compact = w;
        p->window_height_compact = h;
    } else {
        p->window_width = w;
        p->window_height = h;
    }
}

void ncs_window_geom_capture(AppState *app) {
    if (!app || !app->window || gtk_window_is_fullscreen(app->window)) {
        return;
    }
    int w = gtk_widget_get_width(GTK_WIDGET(app->window));
    int h = gtk_widget_get_height(GTK_WIDGET(app->window));
    if (w <= 1 || h <= 1) {
        gtk_window_get_default_size(app->window, &w, &h);
    }
    prefs_store_size_for_mode(&app->prefs, app->sidebar_compact, w, h);
}

typedef struct {
    GtkWindow *window;
    int w;
    int h;
} PendingResize;

static gboolean clear_temp_size_request(gpointer data) {
    GtkWindow *window = data;
    if (GTK_IS_WINDOW(window)) {
        /* Soft floor — matches app_window startup request. */
        gtk_widget_set_size_request(GTK_WIDGET(window), 200, 100);
    }
    return G_SOURCE_REMOVE;
}

static gboolean pending_resize_idle(gpointer data) {
    PendingResize *pr = data;
    if (!pr) {
        return G_SOURCE_REMOVE;
    }
    GtkWindow *window = pr->window;
    int w = pr->w;
    int h = pr->h;
    g_free(pr);
    if (!GTK_IS_WINDOW(window) || w < 200 || h < 100) {
        return G_SOURCE_REMOVE;
    }
    if (gtk_window_is_maximized(window)) {
        gtk_window_unmaximize(window);
    }
    gtk_window_set_default_size(window, w, h);
    if (!gtk_widget_get_mapped(GTK_WIDGET(window))) {
        return G_SOURCE_REMOVE;
    }
    GtkNative *native = gtk_widget_get_native(GTK_WIDGET(window));
    if (!native) {
        return G_SOURCE_REMOVE;
    }
    GdkSurface *surface = gtk_native_get_surface(native);
    if (!surface) {
        return G_SOURCE_REMOVE;
    }
#ifdef GDK_WINDOWING_X11
    GdkDisplay *display = gdk_surface_get_display(surface);
    if (GDK_IS_X11_DISPLAY(display)) {
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        Display *xdpy = gdk_x11_display_get_xdisplay(display);
        Window xid = gdk_x11_surface_get_xid(surface);
        XResizeWindow(xdpy, xid, (unsigned)w, (unsigned)h);
        XFlush(xdpy);
        G_GNUC_END_IGNORE_DEPRECATIONS
        return G_SOURCE_REMOVE;
    }
#endif
    /* Non-X11: temporarily pin size-request so the compositor accepts the size. */
    gtk_widget_set_size_request(GTK_WIDGET(window), w, h);
    g_timeout_add(120, clear_temp_size_request, window);
    (void)surface;
    return G_SOURCE_REMOVE;
}

static void resize_mapped_window(GtkWindow *window, int w, int h) {
    if (!window || w < 200 || h < 100) {
        return;
    }
    gtk_window_set_default_size(window, w, h);
    if (!gtk_widget_get_mapped(GTK_WIDGET(window))) {
        return;
    }
    /* Defer so F1 paned/layout updates settle before the WM resize. */
    PendingResize *pr = g_new(PendingResize, 1);
    pr->window = window;
    pr->w = w;
    pr->h = h;
    g_idle_add(pending_resize_idle, pr);
}

void ncs_window_geom_apply(AppState *app) {
    if (!app || !app->window) {
        return;
    }
    int w = 0, h = 0;
    prefs_size_for_mode(&app->prefs, app->sidebar_compact, &w, &h);
    resize_mapped_window(app->window, w, h);
}

void ncs_window_geom_on_mode_change(AppState *app, gboolean was_compact, gboolean now_compact) {
    if (!app || was_compact == now_compact) {
        return;
    }
    /* Save the size belonging to the mode we are leaving. */
    if (app->window && !gtk_window_is_fullscreen(app->window)) {
        int w = gtk_widget_get_width(GTK_WIDGET(app->window));
        int h = gtk_widget_get_height(GTK_WIDGET(app->window));
        if (w <= 1 || h <= 1) {
            gtk_window_get_default_size(app->window, &w, &h);
        }
        prefs_store_size_for_mode(&app->prefs, was_compact, w, h);
    }
    int w = 0, h = 0;
    prefs_size_for_mode(&app->prefs, now_compact, &w, &h);
    if (app->window) {
        resize_mapped_window(app->window, w, h);
    }
}

static gboolean on_window_close_request(GtkWindow *window, gpointer user_data) {
    (void)window;
    AppState *app = user_data;
    ncs_window_geom_capture(app);
    app_persist_all(app);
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
