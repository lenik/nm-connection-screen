/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "conn_logs.h"

#include <string.h>

static void free_log_string(gpointer p) {
    g_string_free(p, TRUE);
}

static void ensure_conn_logs(AppState *app) {
    if (!app->conn_logs) {
        app->conn_logs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_log_string);
    }
}

static GString *conn_log_buf(AppState *app, const char *uuid) {
    if (!app || !uuid || !*uuid) {
        return NULL;
    }
    ensure_conn_logs(app);
    GString *s = g_hash_table_lookup(app->conn_logs, uuid);
    if (!s) {
        s = ncs_conn_log_load(uuid);
        g_hash_table_insert(app->conn_logs, g_strdup(uuid), s);
    }
    return s;
}

static void log_view_scroll_to_bottom(AppState *app) {
    if (!app || !app->right_log_view) {
        return;
    }
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->right_log_view));
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    GtkTextMark *mark = gtk_text_buffer_create_mark(buf, NULL, &end, FALSE);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(app->right_log_view), mark, 0.0, TRUE, 0.0, 1.0);
    gtk_text_buffer_delete_mark(buf, mark);
}

static gboolean log_view_scroll_idle(gpointer user_data) {
    log_view_scroll_to_bottom(user_data);
    return G_SOURCE_REMOVE;
}

void app_show_conn_log(AppState *app, const char *uuid) {
    if (!app || !app->right_log_view) {
        return;
    }
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->right_log_view));
    gtk_text_buffer_set_text(buf, "", -1);
    if (!uuid || !*uuid) {
        return;
    }
    GString *s = conn_log_buf(app, uuid);
    if (s && s->len > 0) {
        gtk_text_buffer_set_text(buf, s->str, (int)s->len);
        log_view_scroll_to_bottom(app);
        g_idle_add(log_view_scroll_idle, app);
    }
}

void app_log_line_for(AppState *app, const char *uuid, const char *msg) {
    if (!app || !msg || !uuid || !*uuid) {
        return;
    }
    GDateTime *now = g_date_time_new_now_local();
    char *ts = g_date_time_format(now, "%Y-%m-%d %H:%M:%S");
    g_date_time_unref(now);
    char *valid = g_utf8_make_valid(msg, -1);
    char *line = g_strdup_printf("%s  %s\n", ts ? ts : "----/--/-- --:--:--", valid);
    g_free(ts);
    g_free(valid);

    GString *s = conn_log_buf(app, uuid);
    if (s) {
        g_string_append(s, line);
    }
    ncs_conn_log_append_file(uuid, line);

    /* Mirror into the view only when this connection is selected. */
    if (app->right_log_view && app->selected_uuid && strcmp(app->selected_uuid, uuid) == 0) {
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->right_log_view));
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(buf, &end);
        gtk_text_buffer_insert(buf, &end, line, -1);
        log_view_scroll_to_bottom(app);
        g_idle_add(log_view_scroll_idle, app);
    }
    g_free(line);
}

void app_log_line(AppState *app, const char *msg) {
    if (!app || !msg) {
        return;
    }
    if (app->selected_uuid && *app->selected_uuid) {
        app_log_line_for(app, app->selected_uuid, msg);
    }
}
