/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Palettes from worldman/themes (Minor / Vibe / Country).
 */

#include "theme.h"

#include <string.h>

#include "theme_data.inc"

const NcsTheme *ncs_themes(guint *n_out) {
    if (n_out) {
        *n_out = G_N_ELEMENTS(k_themes);
    }
    return k_themes;
}

const char *ncs_theme_group_label(NcsThemeGroup group) {
    switch (group) {
    case NCS_THEME_GROUP_MINOR:
        return "Minor";
    case NCS_THEME_GROUP_VIBE:
        return "Vibe";
    case NCS_THEME_GROUP_COUNTRY:
        return "Country";
    default:
        return "Other";
    }
}

char *ncs_theme_normalize(const char *name) {
    if (!name || !*name) {
        return g_strdup("light-morandi");
    }
    /* Legacy aliases from earlier builds. */
    if (g_ascii_strcasecmp(name, "morandi") == 0) {
        return g_strdup("light-morandi");
    }
    if (g_ascii_strcasecmp(name, "girl") == 0 || g_ascii_strcasecmp(name, "lady") == 0) {
        return g_strdup("light-lady");
    }
    if (g_ascii_strcasecmp(name, "maiden") == 0) {
        return g_strdup("light-maiden");
    }
    if (g_ascii_strcasecmp(name, "msdos") == 0 || g_ascii_strcasecmp(name, "dos") == 0) {
        return g_strdup("ms-dos");
    }
    if (g_ascii_strcasecmp(name, "github") == 0) {
        return g_strdup("dark-x-files");
    }
    if (g_ascii_strcasecmp(name, "light") == 0) {
        return g_strdup("innocent");
    }
    if (g_ascii_strcasecmp(name, "dark") == 0) {
        return g_strdup("dark-innocent");
    }
    if (g_ascii_strcasecmp(name, "ios") == 0 || g_ascii_strcasecmp(name, "windows") == 0) {
        return g_strdup("country-usa");
    }
    return g_ascii_strdown(name, -1);
}

const NcsTheme *ncs_theme_find(const char *id) {
    char *norm = ncs_theme_normalize(id);
    const NcsTheme *found = NULL;
    for (guint i = 0; i < G_N_ELEMENTS(k_themes); i++) {
        if (strcmp(k_themes[i].id, norm) == 0) {
            found = &k_themes[i];
            break;
        }
        if (!found && strcmp(k_themes[i].id, "light-morandi") == 0) {
            found = &k_themes[i];
        }
    }
    if (!found) {
        found = &k_themes[0];
    }
    g_free(norm);
    return found;
}

char *ncs_theme_css(const NcsTheme *theme) {
    if (!theme) {
        theme = ncs_theme_find("light-morandi");
    }
    const char *on_accent = theme->dark ? theme->bg : "#FFFFFF";
    /* Pair focused + :backdrop so Adwaita does not wash out ink when unfocused. */
    return g_strdup_printf(
        "window.ncs-window, window.ncs-window:backdrop {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-main, window.ncs-window:backdrop .ncs-main {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-sidebar, window.ncs-window:backdrop .ncs-sidebar {\n"
        "  background: %s;\n"
        "  border-right: 1px solid %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-right-pane, window.ncs-window:backdrop .ncs-right-pane {\n"
        "  background: %s;\n"
        "  border-left: 1px solid %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-props-panel, .ncs-log-panel,\n"
        "window.ncs-window:backdrop .ncs-props-panel,\n"
        "window.ncs-window:backdrop .ncs-log-panel {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-pane-caption, window.ncs-window:backdrop .ncs-pane-caption {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "  border-bottom: 1px solid %s;\n"
        "}\n"
        ".ncs-pane-caption-label { color: %s; }\n"
        "textview.ncs-log-view, textview.ncs-log-view text,\n"
        "window.ncs-window:backdrop textview.ncs-log-view,\n"
        "window.ncs-window:backdrop textview.ncs-log-view text {\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "  caret-color: %s;\n"
        "}\n"
        "window.ncs-window paned > separator,\n"
        "window.ncs-window:backdrop paned > separator {\n"
        "  background: %s;\n"
        "  background-color: %s;\n"
        "  min-width: 5px;\n"
        "  min-height: 5px;\n"
        "}\n"
        ".ncs-brand { color: %s; }\n"
        ".ncs-nav-section { color: %s; }\n"
        "button.ncs-nav-item {\n"
        "  background: transparent;\n"
        "  color: %s;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "}\n"
        "button.ncs-nav-item:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        "button.ncs-nav-item.ncs-nav-item-active {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-header {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "}\n"
        "button.ncs-view-btn, button.ncs-toolbar-btn {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-view-btn:hover, button.ncs-toolbar-btn:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        "button.ncs-view-btn.ncs-nav-active {\n"
        "  background: alpha(%s, 0.28);\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-group-icon-btn, button.ncs-star-btn,\n"
        "button.ncs-group-icon-btn image, button.ncs-star-btn image,\n"
        ".ncs-fav-badge, .ncs-auto-badge {\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-star-btn {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  padding: 2px;\n"
        "}\n"
        "button.ncs-star-btn:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        "button.ncs-group-icon-btn {\n"
        "  background: alpha(%s, 0.10);\n"
        "  border: 1px solid %s;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-group-icon-btn:hover {\n"
        "  background: alpha(%s, 0.22);\n"
        "}\n"
        ".ncs-desktop-icon {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-state-connected .ncs-desktop-glyph,\n"
        ".ncs-desktop-icon.ncs-state-connected .ncs-desktop-label {\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-state-activating .ncs-desktop-glyph,\n"
        ".ncs-desktop-icon.ncs-state-activating .ncs-desktop-label {\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-state-disconnected .ncs-desktop-glyph,\n"
        ".ncs-desktop-icon.ncs-state-disconnected .ncs-desktop-label,\n"
        ".ncs-desktop-icon.ncs-state-disconnected .ncs-muted {\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-desktop-hover .ncs-desktop-label {\n"
        "  background: alpha(%s, 0.22);\n"
        "}\n"
        ".ncs-desktop-icon.ncs-desktop-selected .ncs-desktop-label {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-desktop-selected .ncs-desktop-glyph {\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-list-row {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-list-row.ncs-state-connected { color: %s; }\n"
        ".ncs-list-row.ncs-state-activating { color: %s; }\n"
        ".ncs-list-row.ncs-state-disconnected { color: %s; }\n"
        ".ncs-list-row.ncs-desktop-selected {\n"
        "  background: alpha(%s, 0.22);\n"
        "}\n"
        ".ncs-list-row.ncs-desktop-selected.ncs-state-connected { color: %s; }\n"
        ".ncs-panel, .ncs-text-dialog-frame {\n"
        "  background: alpha(%s, 0.96);\n"
        "  border: 1px solid %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-status, .ncs-muted, .ncs-status-bar,\n"
        "window.ncs-window:backdrop .ncs-status,\n"
        "window.ncs-window:backdrop .ncs-muted,\n"
        "window.ncs-window:backdrop .ncs-status-bar { color: %s; }\n"
        ".ncs-sort-header {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  border-bottom: 1px solid %s;\n"
        "}\n"
        ".ncs-sort-label.ncs-sort-active { color: %s; }\n"
        "button.ncs-theme-row {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-theme-row:hover {\n"
        "  background: alpha(%s, 0.16);\n"
        "}\n"
        "button.ncs-theme-row.ncs-theme-row-active {\n"
        "  background: alpha(%s, 0.28);\n"
        "}\n"
        "button.ncs-footer-btn {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-footer-btn:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        ".ncs-text-dialog-title, .ncs-panel-title { color: %s; }\n"
        "textview.ncs-text-dialog-body, textview.ncs-text-dialog-body text {\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-badge {\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-empty-hint, window.ncs-window:backdrop .ncs-empty-hint {\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-nav-section-btn {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "  padding: 2px 0;\n"
        "}\n"
        "button.ncs-nav-section-btn:hover {\n"
        "  background: alpha(%s, 0.12);\n"
        "}\n"
        "popover.background, popover > contents,\n"
        "popover.ncs-menu-popover, popover.ncs-menu-popover > contents,\n"
        "window.ncs-window:backdrop popover.background,\n"
        "window.ncs-window:backdrop popover > contents {\n"
        "  background: %s;\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "  border: 1px solid %s;\n"
        "}\n"
        ".ncs-ctx-menu, .ncs-ctx-menu label, .ncs-ctx-menu image,\n"
        "button.ncs-ctx-item, button.ncs-ctx-item label, button.ncs-ctx-item image,\n"
        "button.ncs-theme-row, button.ncs-theme-row label, button.ncs-theme-row image,\n"
        "popover.ncs-menu-popover label, popover.ncs-menu-popover image,\n"
        "window.ncs-window:backdrop .ncs-ctx-menu label,\n"
        "window.ncs-window:backdrop .ncs-ctx-menu image,\n"
        "window.ncs-window:backdrop button.ncs-ctx-item,\n"
        "window.ncs-window:backdrop button.ncs-ctx-item label,\n"
        "window.ncs-window:backdrop button.ncs-ctx-item image,\n"
        "window.ncs-window:backdrop button.ncs-theme-row,\n"
        "window.ncs-window:backdrop button.ncs-theme-row label,\n"
        "window.ncs-window:backdrop button.ncs-theme-row image,\n"
        "window.ncs-window:backdrop popover.ncs-menu-popover label,\n"
        "window.ncs-window:backdrop popover.ncs-menu-popover image {\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-ctx-item {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "}\n"
        "button.ncs-ctx-item:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        ".ncs-props-panel scrolledwindow, .ncs-log-panel scrolledwindow,\n"
        "window.ncs-window:backdrop .ncs-props-panel,\n"
        "window.ncs-window:backdrop .ncs-log-panel {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n",
        /* window */ theme->bg, theme->ink,
        /* main */ theme->bg, theme->ink,
        /* sidebar */ theme->sidebar, theme->border, theme->ink,
        /* right pane */ theme->surface, theme->border, theme->ink,
        /* props/log panels */ theme->surface, theme->ink,
        /* pane caption */ theme->surface2, theme->ink, theme->border, theme->ink,
        /* log view */ theme->bg, theme->ink, theme->ink,
        /* sash */ theme->border, theme->border,
        /* brand / section */ theme->accent, theme->muted,
        /* nav */ theme->ink, theme->accent, theme->accent, on_accent,
        /* view/toolbar btn */ theme->ink, theme->accent, theme->accent, theme->accent,
        /* stars / badges */ theme->accent,
        /* star btn hover */ theme->accent,
        /* group icon btn */ theme->surface2, theme->border, theme->ink, theme->accent,
        /* desktop */ theme->ink, theme->ok, theme->accent, theme->muted, theme->accent,
        theme->accent, on_accent, theme->accent,
        /* list */ theme->ink, theme->ok, theme->accent, theme->muted, theme->accent, theme->ok,
        /* panel */ theme->surface, theme->border, theme->ink, theme->muted, theme->border,
        theme->accent,
        /* theme rows */ theme->ink, theme->accent, theme->accent,
        /* footer */ theme->ink, theme->accent,
        /* dialog titles */ theme->ink,
        /* dialog body */ theme->bg, theme->ink,
        /* badge */ theme->ink,
        /* empty hint */ theme->muted,
        /* groups header btn */ theme->muted, theme->accent,
        /* popover */ theme->surface, theme->surface, theme->ink, theme->border,
        /* menu items */ theme->ink, theme->accent,
        /* empty panes */ theme->surface, theme->ink);
}
