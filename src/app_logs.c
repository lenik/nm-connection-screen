/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "app.h"
#include "conn_logs.h"
#include "paths.h"
#include "ui_connections_private.h"

#include <stdio.h>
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

static void log_list_clear(AppState *app) {
    if (!app || !app->right_log_list) {
        return;
    }
    GtkWidget *child = gtk_widget_get_first_child(app->right_log_list);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(GTK_LIST_BOX(app->right_log_list), child);
        child = next;
    }
}

static void log_list_scroll_to_newest(AppState *app) {
    if (!app || !app->right_log_list) {
        return;
    }
    /* Newest rows are prepended — keep the top of the list in view. */
    GtkWidget *row = gtk_widget_get_first_child(app->right_log_list);
    if (row) {
        gtk_widget_grab_focus(row);
    }
}

static gboolean log_list_scroll_idle(gpointer user_data) {
    log_list_scroll_to_newest(user_data);
    return G_SOURCE_REMOVE;
}

/* Parse "YYYY-MM-DD HH:MM:SS  message" → unix time + event text. */
static gboolean parse_log_line(const char *line, guint64 *out_ts, char **out_event) {
    if (!line || !*line) {
        return FALSE;
    }
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
    if (sscanf(line, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &se) == 6) {
        GDateTime *dt = g_date_time_new_local(y, mo, d, h, mi, (double)se);
        if (dt) {
            if (out_ts) {
                *out_ts = (guint64)g_date_time_to_unix(dt);
            }
            g_date_time_unref(dt);
        } else if (out_ts) {
            *out_ts = 0;
        }
        const char *p = line;
        /* Skip timestamp (19 chars) then spaces. */
        if (strlen(line) >= 19) {
            p = line + 19;
            while (*p == ' ' || *p == '\t') {
                p++;
            }
        }
        if (out_event) {
            *out_event = g_strdup(p);
        }
        return TRUE;
    }
    if (out_ts) {
        *out_ts = 0;
    }
    if (out_event) {
        *out_event = g_strdup(line);
    }
    return TRUE;
}

static GtkWidget *log_row_new(AppState *app, guint64 ts, const char *event) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(row, "ncs-log-row");
    gtk_widget_set_margin_start(row, 8);
    gtk_widget_set_margin_end(row, 8);
    gtk_widget_set_margin_top(row, 1);
    gtk_widget_set_margin_bottom(row, 1);

    char *rel = ui_format_last_used(ts, ncs_now_unix());
    GtkWidget *time_l = gtk_label_new(rel);
    g_free(rel);
    gtk_widget_add_css_class(time_l, "ncs-log-time");
    gtk_widget_add_css_class(time_l, "ncs-muted"); /* same size as Time/Event headers */
    gtk_label_set_xalign(GTK_LABEL(time_l), 0);
    gtk_widget_set_valign(time_l, GTK_ALIGN_START);
    gtk_widget_set_hexpand(time_l, FALSE);
    if (app->right_log_time_sg) {
        gtk_size_group_add_widget(app->right_log_time_sg, time_l);
    }

    GtkWidget *event_l = gtk_label_new(event ? event : "");
    gtk_widget_add_css_class(event_l, "ncs-log-event");
    gtk_widget_add_css_class(event_l, "ncs-muted");
    gtk_label_set_xalign(GTK_LABEL(event_l), 0);
    gtk_label_set_wrap(GTK_LABEL(event_l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(event_l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(event_l), TRUE);
    gtk_widget_set_hexpand(event_l, TRUE);
    gtk_widget_set_halign(event_l, GTK_ALIGN_FILL);

    gtk_box_append(GTK_BOX(row), time_l);
    gtk_box_append(GTK_BOX(row), event_l);
    return row;
}

static void log_list_prepend_line(AppState *app, const char *line) {
    if (!app || !app->right_log_list || !line || !*line) {
        return;
    }
    guint64 ts = 0;
    char *event = NULL;
    if (!parse_log_line(line, &ts, &event)) {
        g_free(event);
        return;
    }
    GtkWidget *body = log_row_new(app, ts, event);
    g_free(event);
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), body);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_widget_add_css_class(row, "ncs-log-row");
    gtk_list_box_prepend(GTK_LIST_BOX(app->right_log_list), row);
}

void app_show_conn_log(AppState *app, const char *uuid) {
    if (!app || !app->right_log_list) {
        return;
    }
    log_list_clear(app);
    if (!uuid || !*uuid) {
        return;
    }
    GString *s = conn_log_buf(app, uuid);
    if (!s || s->len == 0) {
        return;
    }
    char **lines = g_strsplit(s->str, "\n", -1);
    /* File is oldest→newest; prepend each so the list reads newest-first. */
    for (guint i = 0; lines[i]; i++) {
        if (lines[i][0]) {
            log_list_prepend_line(app, lines[i]);
        }
    }
    g_strfreev(lines);
    log_list_scroll_to_newest(app);
    g_idle_add(log_list_scroll_idle, app);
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
    if (app->right_log_list && app->selected_uuid && strcmp(app->selected_uuid, uuid) == 0) {
        char *trim = g_strdup(line);
        g_strchomp(trim);
        log_list_prepend_line(app, trim);
        g_free(trim);
        log_list_scroll_to_newest(app);
        g_idle_add(log_list_scroll_idle, app);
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
