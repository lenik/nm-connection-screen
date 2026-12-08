/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bridge_util.h"
#include "conn_props.h"

#include <bas/locale/i18n.h>

#include <ctype.h>
#include <string.h>

static GHashTable *docker_net_by_prefix; /* "32b3c0598c1a" -> "cicc_default" */
static gint64 docker_cache_mono;

static gboolean is_hex12(const char *s) {
    if (!s || strlen(s) != 12) {
        return FALSE;
    }
    for (int i = 0; i < 12; i++) {
        if (!isxdigit((unsigned char)s[i])) {
            return FALSE;
        }
    }
    return TRUE;
}

static void refresh_docker_network_cache(void) {
    gint64 now = g_get_monotonic_time();
    if (docker_net_by_prefix && (now - docker_cache_mono) < 30 * G_TIME_SPAN_SECOND) {
        return;
    }
    if (!docker_net_by_prefix) {
        docker_net_by_prefix = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    } else {
        g_hash_table_remove_all(docker_net_by_prefix);
    }
    docker_cache_mono = now;

    gchar *out = NULL;
    gchar *err = NULL;
    gint status = 0;
    if (!g_spawn_command_line_sync("docker network ls --format '{{.ID}}\\t{{.Name}}'", &out, &err,
                                   &status, NULL) ||
        status != 0 || !out) {
        g_free(out);
        g_free(err);
        return;
    }
    char **lines = g_strsplit(out, "\n", -1);
    for (guint i = 0; lines[i]; i++) {
        char *line = g_strstrip(lines[i]);
        if (!*line) {
            continue;
        }
        char *tab = strchr(line, '\t');
        if (!tab) {
            continue;
        }
        *tab = '\0';
        const char *id = line;
        const char *name = tab + 1;
        if (strlen(id) >= 12) {
            char *prefix = g_strndup(id, 12);
            g_hash_table_insert(docker_net_by_prefix, prefix, g_strdup(name));
        }
    }
    g_strfreev(lines);
    g_free(out);
    g_free(err);
}

static const char *docker_network_name(const char *iface) {
    if (!iface || !g_str_has_prefix(iface, "br-") || !is_hex12(iface + 3)) {
        return NULL;
    }
    refresh_docker_network_cache();
    if (!docker_net_by_prefix) {
        return NULL;
    }
    return g_hash_table_lookup(docker_net_by_prefix, iface + 3);
}

static char *list_brif_ports(const char *iface, guint *out_n) {
    if (out_n) {
        *out_n = 0;
    }
    char *path = g_build_filename("/sys/class/net", iface, "brif", NULL);
    GDir *dir = g_dir_open(path, 0, NULL);
    g_free(path);
    if (!dir) {
        return NULL;
    }
    GString *ports = g_string_new(NULL);
    guint n = 0;
    const char *name;
    while ((name = g_dir_read_name(dir)) != NULL) {
        if (n > 0) {
            g_string_append(ports, ", ");
        }
        g_string_append(ports, name);
        n++;
    }
    g_dir_close(dir);
    if (out_n) {
        *out_n = n;
    }
    if (n == 0) {
        g_string_free(ports, TRUE);
        return NULL;
    }
    return g_string_free(ports, FALSE);
}

static char *read_sys_net(const char *iface, const char *leaf) {
    char *path = g_build_filename("/sys/class/net", iface, "bridge", leaf, NULL);
    char *text = NULL;
    if (!g_file_get_contents(path, &text, NULL, NULL) || !text) {
        g_free(path);
        g_free(text);
        return NULL;
    }
    g_free(path);
    g_strstrip(text);
    return text;
}

gboolean ncs_conn_type_is_bridge(const char *conn_type) {
    if (!conn_type || !*conn_type) {
        return FALSE;
    }
    return g_str_has_prefix(conn_type, "bridge") || g_str_has_prefix(conn_type, "ovs-bridge");
}

gboolean ncs_iface_looks_like_bridge(const char *iface) {
    if (!iface || !*iface) {
        return FALSE;
    }
    if (strcmp(iface, "docker0") == 0) {
        return TRUE;
    }
    if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
        return TRUE;
    }
    char *uevent = NULL;
    char *path = g_build_filename("/sys/class/net", iface, "uevent", NULL);
    if (g_file_get_contents(path, &uevent, NULL, NULL) && uevent &&
        strstr(uevent, "DEVTYPE=bridge")) {
        g_free(uevent);
        g_free(path);
        return TRUE;
    }
    g_free(uevent);
    g_free(path);
    return FALSE;
}

static const char *bridge_kind(const char *iface) {
    if (!iface) {
        return NULL;
    }
    if (strcmp(iface, "docker0") == 0) {
        return "docker-default";
    }
    if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
        return "docker-network";
    }
    if (ncs_iface_looks_like_bridge(iface)) {
        return "linux";
    }
    return NULL;
}

char *ncs_bridge_describe_short(const char *iface) {
    if (!iface || !*iface) {
        return NULL;
    }
    const char *dnet = docker_network_name(iface);
    if (strcmp(iface, "docker0") == 0) {
        return g_strdup(_("Docker default"));
    }
    if (dnet && *dnet) {
        return g_strdup_printf(_("Docker · %s"), dnet);
    }
    if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
        return g_strdup(_("Container bridge"));
    }
    if (ncs_iface_looks_like_bridge(iface)) {
        return g_strdup(_("Linux bridge"));
    }
    return NULL;
}

/* Compose often names the network "<project>_default"; prefer project as instance. */
static char *docker_instance_label(const char *dnet) {
    if (!dnet || !*dnet) {
        return NULL;
    }
    if (g_str_has_suffix(dnet, "_default")) {
        return g_strndup(dnet, strlen(dnet) - strlen("_default"));
    }
    return g_strdup(dnet);
}

char *ncs_bridge_scope(const char *iface) {
    if (!iface || !*iface) {
        return NULL;
    }
    if (strcmp(iface, "docker0") == 0) {
        return g_strdup("docker/default");
    }
    const char *dnet = docker_network_name(iface);
    if (dnet && *dnet) {
        char *inst = docker_instance_label(dnet);
        char *scope = g_strdup_printf("docker/%s", inst ? inst : dnet);
        g_free(inst);
        return scope;
    }
    if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
        return g_strdup_printf("docker/%s", iface + 3);
    }
    return NULL;
}

char *ncs_bridge_describe(const char *iface) {
    if (!iface || !*iface) {
        return NULL;
    }

    guint nports = 0;
    char *ports = list_brif_ports(iface, &nports);
    const char *dnet = docker_network_name(iface);

    char *base = NULL;
    if (strcmp(iface, "docker0") == 0) {
        base = g_strdup(_("Docker default bridge"));
    } else if (dnet && *dnet) {
        base = g_strdup_printf(_("Docker network “%s”"), dnet);
    } else if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
        base = g_strdup(_("Container / Docker bridge"));
    } else if (ncs_iface_looks_like_bridge(iface)) {
        base = g_strdup(_("Linux bridge"));
    }

    if (!base) {
        g_free(ports);
        return NULL;
    }

    if (ports && nports > 0) {
        char *msg = g_strdup_printf(
            ngettext("%s · %u port: %s", "%s · %u ports: %s", nports), base, nports, ports);
        g_free(base);
        g_free(ports);
        return msg;
    }
    if (nports == 0 && ncs_iface_looks_like_bridge(iface)) {
        char *msg = g_strdup_printf(_("%s · no ports"), base);
        g_free(base);
        g_free(ports);
        return msg;
    }
    g_free(ports);
    return base;
}

static void bridge_row_free(gpointer p) {
    NcsPropRow *r = p;
    if (!r) {
        return;
    }
    g_free(r->key);
    g_free(r->value);
    g_free(r);
}

static void add_bridge_row(GPtrArray *rows, const char *key, const char *value) {
    if (!rows || !key || !value || !*value) {
        return;
    }
    NcsPropRow *r = g_new0(NcsPropRow, 1);
    r->key = g_strdup(key);
    r->value = g_strdup(value);
    g_ptr_array_add(rows, r);
}

GPtrArray *ncs_bridge_prop_rows(const char *iface, gboolean include_stp_timing) {
    GPtrArray *rows = g_ptr_array_new_with_free_func(bridge_row_free);
    if (!iface || !*iface || !ncs_iface_looks_like_bridge(iface)) {
        return rows;
    }

    char *scope = ncs_bridge_scope(iface);
    if (scope && *scope) {
        add_bridge_row(rows, _("Scope"), scope);
    }
    g_free(scope);

    const char *kind = bridge_kind(iface);
    if (kind && strcmp(kind, "docker-default") == 0) {
        add_bridge_row(rows, _("Bridge kind"), _("Docker default"));
    } else if (kind && strcmp(kind, "docker-network") == 0) {
        add_bridge_row(rows, _("Bridge kind"), _("Docker network"));
    } else if (kind) {
        add_bridge_row(rows, _("Bridge kind"), _("Linux bridge"));
    }

    const char *dnet = docker_network_name(iface);
    if (dnet && *dnet) {
        add_bridge_row(rows, _("Docker network"), dnet);
    }
    if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
        add_bridge_row(rows, _("Network ID"), iface + 3);
    }

    /* Docker instances (containers) attached to this network. */
    {
        const char *net_ref = NULL;
        char *owned_ref = NULL;
        if (strcmp(iface, "docker0") == 0) {
            net_ref = "bridge";
        } else if (dnet && *dnet) {
            net_ref = dnet;
        } else if (g_str_has_prefix(iface, "br-") && is_hex12(iface + 3)) {
            owned_ref = g_strndup(iface + 3, 12);
            net_ref = owned_ref;
        }
        if (net_ref) {
            char *cmd = g_strdup_printf(
                "docker network inspect -f '{{range $id, $c := .Containers}}"
                "{{$id}}\\t{{$c.Name}}\\n{{end}}' %s",
                net_ref);
            gchar *out = NULL;
            gint status = 0;
            if (g_spawn_command_line_sync(cmd, &out, NULL, &status, NULL) && status == 0 && out) {
                char **lines = g_strsplit(out, "\n", -1);
                for (guint i = 0; lines[i]; i++) {
                    char *line = g_strstrip(lines[i]);
                    if (!*line) {
                        continue;
                    }
                    char *tab = strchr(line, '\t');
                    char *cid = line;
                    char *cname = NULL;
                    if (tab) {
                        *tab = '\0';
                        cname = tab + 1;
                        g_strstrip(cname);
                    }
                    char *label = NULL;
                    if (cname && *cname) {
                        label = g_strdup_printf(_("Container “%s”"), cname);
                    } else if (cid && *cid) {
                        char short_id[13];
                        g_snprintf(short_id, sizeof(short_id), "%.12s", cid);
                        label = g_strdup_printf(_("Container %s"), short_id);
                    }
                    if (label) {
                        add_bridge_row(rows, _("Docker instance"), label);
                        g_free(label);
                    }
                }
                g_strfreev(lines);
            }
            g_free(out);
            g_free(cmd);
        }
        g_free(owned_ref);
    }

    guint nports = 0;
    char *ports = list_brif_ports(iface, &nports);
    if (nports == 0) {
        add_bridge_row(rows, _("Ports"), _("none attached"));
    } else {
        char *summary = g_strdup_printf("%u: %s", nports, ports ? ports : "");
        add_bridge_row(rows, _("Ports"), summary);
        g_free(summary);
    }
    g_free(ports);

    if (include_stp_timing) {
        char *stp = read_sys_net(iface, "stp_state");
        if (stp) {
            add_bridge_row(rows, _("STP (sys)"),
                           strcmp(stp, "1") == 0 ? _("enabled") : _("disabled"));
            g_free(stp);
        }
        char *fd = read_sys_net(iface, "forward_delay");
        if (fd) {
            add_bridge_row(rows, _("Forward delay"), fd);
            g_free(fd);
        }
        char *hello = read_sys_net(iface, "hello_time");
        if (hello) {
            add_bridge_row(rows, _("Hello time"), hello);
            g_free(hello);
        }
        char *age = read_sys_net(iface, "max_age");
        if (age) {
            add_bridge_row(rows, _("Max age"), age);
            g_free(age);
        }
    }

    return rows;
}
