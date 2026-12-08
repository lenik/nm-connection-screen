/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define _POSIX_C_SOURCE 200809L

#include "app.h"
#include "config.h"

#include <bas/locale/i18n.h>
#include <bas/log/deflog.h>
#include <bas/proc/env.h>

#include <getopt.h>
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

define_logger();

enum {
    OPT_VERSION = 256,
};

/* GTK4 paned/scrollbar troughs sometimes report slider min size -2; ignore that noise. */
static GLogWriterOutput ncs_log_writer(GLogLevelFlags log_level, const GLogField *fields,
                                       gsize n_fields, gpointer user_data) {
    (void)user_data;
    const char *domain = NULL;
    const char *message = NULL;
    for (gsize i = 0; i < n_fields; i++) {
        if (!fields[i].key || !fields[i].value) {
            continue;
        }
        if (strcmp(fields[i].key, "GLIB_DOMAIN") == 0) {
            domain = fields[i].value;
        } else if (strcmp(fields[i].key, "MESSAGE") == 0) {
            message = fields[i].value;
        }
    }
    if (domain && message && strcmp(domain, "Gtk") == 0 && strstr(message, "GtkGizmo") &&
        strstr(message, "slider") && strstr(message, "-2")) {
        return G_LOG_WRITER_HANDLED;
    }
    return g_log_writer_default(log_level, fields, n_fields, user_data);
}

static void usage(FILE *out) {
    fputs(_("Usage: nm-connection-screen [OPTION]...\n"
            "Touchscreen-friendly NetworkManager connection manager.\n"),
          out);
    fputs("\n", out);
    fputs("  -f, --fullscreen         ", out);
    fputs(_("start in fullscreen mode\n"), out);
    fputs("  -c, --compact            ", out);
    fputs(_("start with icon-only menu pane\n"), out);
    fputs("  -l, --large              ", out);
    fputs(_("larger UI font and chrome icons\n"), out);
    fputs("  -1, --once               ", out);
    fputs(_("connect once, then exit when connected\n"), out);
    fputs("  -g, --group=GROUP        ", out);
    fputs(_("show only GROUP at startup\n"), out);
    fputs("                           ", out);
    fputs(_("GROUP: all, wireless|wifi, wired|ethernet,\n"), out);
    fputs("                           ", out);
    fputs(_("vpn, bridge, bluetooth, other, favorites, frequent, ungrouped\n"), out);
    fputs("  -v, --verbose            ", out);
    fputs(_("repeat for more verbose loggings\n"), out);
    fputs("  -q, --quiet              ", out);
    fputs(_("show less logging messages\n"), out);
    fputs("  -h, --help               ", out);
    fputs(_("display this help and exit\n"), out);
    fputs("      --version            ", out);
    fputs(_("output version information and exit\n"), out);
    fputs("\n", out);
    fprintf(out, _("Report bugs to: <%s>\n"), PROJECT_EMAIL);
}

int main(int argc, char **argv) {
    g_log_set_writer_func(ncs_log_writer, NULL, NULL);

    const char *exe = self_exe();
    const char *build_root = getenv("MESON_BUILD_ROOT");
    if (build_root && *build_root) {
        char podir[4096];
        snprintf(podir, sizeof(podir), "%s/po", build_root);
        init_i18n(LOCALEDIR, podir);
    } else {
        init_i18n(LOCALEDIR);
    }
    AppRunOpts opts = {0};
    char *group = NULL;

    static const struct option long_opts[] = {
        {"fullscreen", no_argument, NULL, 'f'},
        {"compact", no_argument, NULL, 'c'},
        {"large", no_argument, NULL, 'l'},
        {"large-icon", no_argument, NULL, 'l'}, /* compat alias */
        {"once", no_argument, NULL, '1'},
        {"group", required_argument, NULL, 'g'},
        {"verbose", no_argument, NULL, 'v'},
        {"quiet", no_argument, NULL, 'q'},
        {"help", no_argument, NULL, 'h'},
        {"version", no_argument, NULL, OPT_VERSION},
        {NULL, 0, NULL, 0},
    };

    for (;;) {
        int c = getopt_long(argc, argv, "fcl1g:vqh", long_opts, NULL);
        if (c == -1) {
            break;
        }
        switch (c) {
        case 'f':
            opts.fullscreen = TRUE;
            break;
        case 'c':
            opts.compact = TRUE;
            break;
        case 'l':
            opts.large_icons = TRUE;
            break;
        case '1':
            opts.once = TRUE;
            break;
        case 'g':
            g_free(group);
            group = g_strdup(optarg);
            break;
        case 'v':
            log_more();
            break;
        case 'q':
            log_less();
            break;
        case 'h':
            usage(stdout);
            g_free(group);
            return 0;
        case OPT_VERSION:
            printf("nm-connection-screen %s\n", PROJECT_VERSION);
            printf(_("Copyright (C) %d %s\n"), PROJECT_YEAR, PROJECT_AUTHOR);
            fputs(_("License AGPL-3.0-or-later: <https://www.gnu.org/licenses/agpl-3.0.html>\n"),
                  stdout);
            fputs(_("This is free software: you are free to change and redistribute it.\n"),
                  stdout);
            fputs(_("This project opposes AI exploitation and AI hegemony.\n"), stdout);
            fputs(_("This project rejects mindless MIT-style licensing and politically naive "
                    "BSD-style licensing.\n"),
                  stdout);
            fputs(_("There is NO WARRANTY, to the extent permitted by law.\n"), stdout);
            g_free(group);
            return 0;
        default:
            usage(stderr);
            g_free(group);
            return 1;
        }
    }

    (void)exe;
    opts.group = group;
    int status = app_run(1, argv, &opts);
    g_free(group);
    return status;
}
