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
        ".ncs-pane-caption-label,\n"
        "window.ncs-window:backdrop .ncs-pane-caption-label { color: %s; opacity: 1; }\n"
        ".ncs-log-list, .ncs-log-row, .ncs-log-header,\n"
        "window.ncs-window:backdrop .ncs-log-list,\n"
        "window.ncs-window:backdrop .ncs-log-row,\n"
        "window.ncs-window:backdrop .ncs-log-header {\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  outline: none;\n"
        "}\n"
        ".ncs-log-list > row, .ncs-log-list > row:hover,\n"
        ".ncs-log-list > row:selected, .ncs-log-list > row:active,\n"
        ".ncs-log-list > row:focus, .ncs-log-list > row:focus-within,\n"
        "window.ncs-window:backdrop .ncs-log-list > row,\n"
        "window.ncs-window:backdrop .ncs-log-list > row:hover,\n"
        "window.ncs-window:backdrop .ncs-log-list > row:selected {\n"
        "  background: transparent;\n"
        "  background-color: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  outline: none;\n"
        "}\n"
        ".ncs-log-time, .ncs-log-event, .ncs-log-header label,\n"
        "window.ncs-window:backdrop .ncs-log-time,\n"
        "window.ncs-window:backdrop .ncs-log-event,\n"
        "window.ncs-window:backdrop .ncs-log-header label {\n"
        "  color: %s;\n"
        "}\n"
        "window.ncs-window paned > separator,\n"
        "window.ncs-window:backdrop paned > separator {\n"
        "  background: %s;\n"
        "  background-color: %s;\n"
        "  min-width: 5px;\n"
        "  min-height: 5px;\n"
        "}\n"
        ".ncs-brand, window.ncs-window:backdrop .ncs-brand { color: %s; }\n"
        ".ncs-nav-section, window.ncs-window:backdrop .ncs-nav-section { color: %s; }\n"
        "button.ncs-nav-item, button.ncs-nav-item label, button.ncs-nav-item image,\n"
        "window.ncs-window:backdrop button.ncs-nav-item,\n"
        "window.ncs-window:backdrop button.ncs-nav-item label,\n"
        "window.ncs-window:backdrop button.ncs-nav-item image {\n"
        "  background: transparent;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "}\n"
        "button.ncs-nav-item:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        "button.ncs-nav-item.ncs-nav-item-active,\n"
        "window.ncs-window:backdrop button.ncs-nav-item.ncs-nav-item-active {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "button.ncs-nav-item.ncs-nav-item-active label,\n"
        "button.ncs-nav-item.ncs-nav-item-active image,\n"
        "window.ncs-window:backdrop button.ncs-nav-item.ncs-nav-item-active label,\n"
        "window.ncs-window:backdrop button.ncs-nav-item.ncs-nav-item-active image {\n"
        "  background: transparent;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        /* Compact: force centered icon-only chrome (overrides Adwaita side padding). */
        ".ncs-sidebar-compact button.ncs-nav-item,\n"
        ".ncs-sidebar-compact button.ncs-footer-btn,\n"
        ".ncs-sidebar-compact button.ncs-exit-btn,\n"
        "window.ncs-window:backdrop .ncs-sidebar-compact button.ncs-nav-item,\n"
        "window.ncs-window:backdrop .ncs-sidebar-compact button.ncs-footer-btn,\n"
        "window.ncs-window:backdrop .ncs-sidebar-compact button.ncs-exit-btn {\n"
        "  padding: 6px 0;\n"
        "  margin: 0;\n"
        "  min-width: 0;\n"
        "}\n"
        ".ncs-sidebar-compact button.ncs-nav-item.ncs-nav-item-active,\n"
        "window.ncs-window:backdrop .ncs-sidebar-compact button.ncs-nav-item.ncs-nav-item-active {\n"
        "  margin-left: 6px;\n"
        "  margin-right: 6px;\n"
        "  border-radius: 8px;\n"
        "}\n"
        ".ncs-header {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "}\n"
        ".ncs-header .ncs-tool-sep,\n"
        "window.ncs-window:backdrop .ncs-header .ncs-tool-sep {\n"
        "  background: alpha(%s, 0.35);\n"
        "  min-width: 1px;\n"
        "  margin-left: 6px;\n"
        "  margin-right: 6px;\n"
        "  opacity: 1;\n"
        "}\n"
        "button.ncs-view-btn, button.ncs-toolbar-btn,\n"
        "button.ncs-view-btn image, button.ncs-toolbar-btn image,\n"
        "window.ncs-window:backdrop button.ncs-view-btn,\n"
        "window.ncs-window:backdrop button.ncs-toolbar-btn,\n"
        "window.ncs-window:backdrop button.ncs-view-btn image,\n"
        "window.ncs-window:backdrop button.ncs-toolbar-btn image {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "button.ncs-view-btn:hover, button.ncs-toolbar-btn:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        "button.ncs-view-btn.ncs-nav-active,\n"
        "window.ncs-window:backdrop button.ncs-view-btn.ncs-nav-active {\n"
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
        ".ncs-desktop-icon.ncs-state-connected .ncs-desktop-label,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-connected .ncs-desktop-glyph,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-connected .ncs-desktop-label {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-state-activating .ncs-desktop-glyph,\n"
        ".ncs-desktop-icon.ncs-state-activating .ncs-desktop-label,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-activating .ncs-desktop-glyph,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-activating .ncs-desktop-label {\n"
        "  color: %s;\n" /* accent2 */
        "  opacity: 1;\n"
        "}\n"
        ".ncs-desktop-icon.ncs-state-disconnected .ncs-desktop-glyph,\n"
        ".ncs-desktop-icon.ncs-state-disconnected .ncs-desktop-label,\n"
        ".ncs-desktop-icon.ncs-state-disconnected .ncs-muted,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-disconnected .ncs-desktop-glyph,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-disconnected .ncs-desktop-label,\n"
        "window.ncs-window:backdrop .ncs-desktop-icon.ncs-state-disconnected .ncs-muted {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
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
        ".ncs-list-row, .ncs-list-row label,\n"
        "window.ncs-window:backdrop .ncs-list-row,\n"
        "window.ncs-window:backdrop .ncs-list-row label {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        ".ncs-list-row.ncs-state-connected,\n"
        ".ncs-list-row.ncs-state-connected label,\n"
        "window.ncs-window:backdrop .ncs-list-row.ncs-state-connected,\n"
        "window.ncs-window:backdrop .ncs-list-row.ncs-state-connected label { color: %s; }\n"
        ".ncs-list-row.ncs-state-activating,\n"
        ".ncs-list-row.ncs-state-activating label,\n"
        "window.ncs-window:backdrop .ncs-list-row.ncs-state-activating,\n"
        "window.ncs-window:backdrop .ncs-list-row.ncs-state-activating label { color: %s; }\n" /* accent2 */
        ".ncs-list-row.ncs-state-disconnected,\n"
        ".ncs-list-row.ncs-state-disconnected label,\n"
        "window.ncs-window:backdrop .ncs-list-row.ncs-state-disconnected,\n"
        "window.ncs-window:backdrop .ncs-list-row.ncs-state-disconnected label { color: %s; }\n"
        ".ncs-list-row.ncs-desktop-selected {\n"
        "  background: alpha(%s, 0.22);\n"
        "}\n"
        ".ncs-list-row.ncs-desktop-selected.ncs-state-connected,\n"
        ".ncs-list-row.ncs-desktop-selected.ncs-state-connected label { color: %s; }\n"
        ".ncs-panel, .ncs-text-dialog-frame {\n"
        "  background: alpha(%s, 0.96);\n"
        "  border: 1px solid %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-status, .ncs-muted, .ncs-status-bar,\n"
        "window.ncs-window:backdrop .ncs-status,\n"
        "window.ncs-window:backdrop .ncs-muted,\n"
        "window.ncs-window:backdrop .ncs-status-bar {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        ".ncs-sort-header,\n"
        "window.ncs-window:backdrop .ncs-sort-header {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  border-bottom: 1px solid %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-sort-label, .ncs-sort-label label, .ncs-sort-title, .ncs-sort-arrow,\n"
        "window.ncs-window:backdrop .ncs-sort-label,\n"
        "window.ncs-window:backdrop .ncs-sort-label label,\n"
        "window.ncs-window:backdrop .ncs-sort-title,\n"
        "window.ncs-window:backdrop .ncs-sort-arrow {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        ".ncs-sort-label.ncs-sort-active, .ncs-sort-label.ncs-sort-active label,\n"
        ".ncs-sort-label.ncs-sort-active .ncs-sort-title,\n"
        "window.ncs-window:backdrop .ncs-sort-label.ncs-sort-active,\n"
        "window.ncs-window:backdrop .ncs-sort-label.ncs-sort-active label,\n"
        "window.ncs-window:backdrop .ncs-sort-label.ncs-sort-active .ncs-sort-title {\n"
        "  color: %s;\n"
        "}\n"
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
        "button.ncs-footer-btn, button.ncs-footer-btn image,\n"
        "window.ncs-window:backdrop button.ncs-footer-btn,\n"
        "window.ncs-window:backdrop button.ncs-footer-btn image {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "button.ncs-footer-btn:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        ".ncs-text-dialog-title, .ncs-panel-title,\n"
        "window.ncs-window:backdrop .ncs-text-dialog-title,\n"
        "window.ncs-window:backdrop .ncs-panel-title { color: %s; opacity: 1; }\n"
        "textview.ncs-text-dialog-body, textview.ncs-text-dialog-body text {\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-badge, window.ncs-window:backdrop .ncs-badge {\n"
        "  background: alpha(%s, 0.18);\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "  border-radius: 4px;\n"
        "  padding: 1px 6px;\n"
        "}\n"
        ".ncs-fav-badge, window.ncs-window:backdrop .ncs-fav-badge { color: %s; }\n"
        ".ncs-auto-badge, window.ncs-window:backdrop .ncs-auto-badge { color: %s; }\n"
        ".ncs-empty-hint, window.ncs-window:backdrop .ncs-empty-hint {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        ".ncs-props-panel label, .ncs-prop-value,\n"
        "window.ncs-window:backdrop .ncs-props-panel label,\n"
        "window.ncs-window:backdrop .ncs-prop-value {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        ".ncs-props-panel label.ncs-muted,\n"
        "window.ncs-window:backdrop .ncs-props-panel label.ncs-muted {\n"
        "  color: %s;\n"
        "}\n"
        "button.ncs-nav-section-btn,\n"
        "button.ncs-nav-section-btn label,\n"
        "window.ncs-window:backdrop button.ncs-nav-section-btn,\n"
        "window.ncs-window:backdrop button.ncs-nav-section-btn label {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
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
        ".ncs-props-panel scrolledwindow,\n"
        ".ncs-props-panel scrolledwindow > viewport,\n"
        ".ncs-props-panel .ncs-props-body,\n"
        ".ncs-log-panel scrolledwindow,\n"
        ".ncs-log-panel scrolledwindow > viewport,\n"
        "window.ncs-window:backdrop .ncs-props-panel scrolledwindow,\n"
        "window.ncs-window:backdrop .ncs-props-panel scrolledwindow > viewport,\n"
        "window.ncs-window:backdrop .ncs-props-panel .ncs-props-body,\n"
        "window.ncs-window:backdrop .ncs-log-panel scrolledwindow,\n"
        "window.ncs-window:backdrop .ncs-log-panel scrolledwindow > viewport {\n"
        "  background: %s;\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "}\n"
        /* Scanner chrome + group bar + stock picker */
        ".ncs-chip-bar, .ncs-chip-bar label, .ncs-scanner-bands label,\n"
        ".ncs-scanner-legend, .ncs-scanner-legend label,\n"
        "window.ncs-window:backdrop .ncs-chip-bar,\n"
        "window.ncs-window:backdrop .ncs-chip-bar label,\n"
        "window.ncs-window:backdrop .ncs-scanner-bands label,\n"
        "window.ncs-window:backdrop .ncs-scanner-legend,\n"
        "window.ncs-window:backdrop .ncs-scanner-legend label {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "checkbutton.ncs-check, checkbutton.ncs-check label,\n"
        "window.ncs-window:backdrop checkbutton.ncs-check,\n"
        "window.ncs-window:backdrop checkbutton.ncs-check label {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "button.ncs-chart-btn, button.ncs-chart-btn label, button.ncs-chart-btn image,\n"
        "window.ncs-window:backdrop button.ncs-chart-btn,\n"
        "window.ncs-window:backdrop button.ncs-chart-btn label,\n"
        "window.ncs-window:backdrop button.ncs-chart-btn image {\n"
        "  background: transparent;\n"
        "  border: none;\n"
        "  box-shadow: none;\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "button.ncs-chart-btn:hover {\n"
        "  background: alpha(%s, 0.18);\n"
        "}\n"
        "button.ncs-chart-btn.ncs-nav-active,\n"
        "button.ncs-chart-btn.ncs-nav-active label,\n"
        "button.ncs-chart-btn.ncs-nav-active image,\n"
        "window.ncs-window:backdrop button.ncs-chart-btn.ncs-nav-active,\n"
        "window.ncs-window:backdrop button.ncs-chart-btn.ncs-nav-active label,\n"
        "window.ncs-window:backdrop button.ncs-chart-btn.ncs-nav-active image {\n"
        "  background: alpha(%s, 0.28);\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-group-bar, .ncs-group-edit, .ncs-group-name-label,\n"
        ".ncs-group-bar label, .ncs-group-edit label,\n"
        "window.ncs-window:backdrop .ncs-group-bar,\n"
        "window.ncs-window:backdrop .ncs-group-edit,\n"
        "window.ncs-window:backdrop .ncs-group-name-label,\n"
        "window.ncs-window:backdrop .ncs-group-bar label,\n"
        "window.ncs-window:backdrop .ncs-group-edit label {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "popover.ncs-stock-popover, popover.ncs-stock-popover > contents,\n"
        "window.ncs-window:backdrop popover.ncs-stock-popover,\n"
        "window.ncs-window:backdrop popover.ncs-stock-popover > contents {\n"
        "  background: %s;\n"
        "  background-color: %s;\n"
        "  color: %s;\n"
        "  border: 1px solid %s;\n"
        "}\n"
        "popover.ncs-stock-popover label, popover.ncs-stock-popover entry,\n"
        "popover.ncs-stock-popover button, popover.ncs-stock-popover image,\n"
        "window.ncs-window:backdrop popover.ncs-stock-popover label,\n"
        "window.ncs-window:backdrop popover.ncs-stock-popover entry,\n"
        "window.ncs-window:backdrop popover.ncs-stock-popover button,\n"
        "window.ncs-window:backdrop popover.ncs-stock-popover image {\n"
        "  color: %s;\n"
        "  opacity: 1;\n"
        "}\n"
        "image.ncs-stock-icon, window.ncs-window:backdrop image.ncs-stock-icon {\n"
        "  opacity: 1;\n"
        "}\n"
        /* Surfaces: give content / chrome distinct theme layers */
        ".ncs-content, .ncs-connections-page, .ncs-desktop, .ncs-desktop-scroll,\n"
        ".ncs-list-scroll, window.ncs-window:backdrop .ncs-content,\n"
        "window.ncs-window:backdrop .ncs-connections-page,\n"
        "window.ncs-window:backdrop .ncs-desktop,\n"
        "window.ncs-window:backdrop .ncs-desktop-scroll {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-status-bar, window.ncs-window:backdrop .ncs-status-bar {\n"
        "  background: %s;\n"
        "  border-top: 1px solid %s;\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-header, window.ncs-window:backdrop .ncs-header {\n"
        "  border-bottom: 1px solid alpha(%s, 0.55);\n"
        "}\n"
        ".ncs-sidebar-footer, window.ncs-window:backdrop .ncs-sidebar-footer {\n"
        "  border-top: 1px solid alpha(%s, 0.45);\n"
        "  background: alpha(%s, 0.35);\n"
        "}\n"
        ".ncs-brand-box, window.ncs-window:backdrop .ncs-brand-box {\n"
        "  border-bottom: 1px solid alpha(%s, 0.35);\n"
        "}\n"
        "button.ncs-about-action, window.ncs-window:backdrop button.ncs-about-action {\n"
        "  background: alpha(%s, 0.16);\n"
        "  color: %s;\n"
        "  border: 1px solid %s;\n"
        "  border-radius: 6px;\n"
        "}\n"
        "button.ncs-about-action:hover {\n"
        "  background: alpha(%s, 0.28);\n"
        "}\n"
        ".ncs-about-version, window.ncs-window:backdrop .ncs-about-version {\n"
        "  color: %s;\n"
        "}\n"
        ".ncs-group-bar, window.ncs-window:backdrop .ncs-group-bar {\n"
        "  background: %s;\n"
        "  border-bottom: 1px solid %s;\n"
        "}\n"
        ".ncs-chip-bar, window.ncs-window:backdrop .ncs-chip-bar {\n"
        "  background: alpha(%s, 0.55);\n"
        "  border-bottom: 1px solid alpha(%s, 0.5);\n"
        "}\n"
        "button.suggested-action {\n"
        "  background: %s;\n"
        "  color: %s;\n"
        "  border: none;\n"
        "}\n"
        "button.suggested-action:hover {\n"
        "  background: %s;\n"
        "}\n"
        ".ncs-status-work, window.ncs-window:backdrop .ncs-status-work {\n"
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
        /* nav default, hover, active bg+fg, active child fg */ theme->ink, theme->accent,
        theme->accent, on_accent, on_accent,
        /* tool sep + view/toolbar btn */ theme->ink, theme->ink, theme->accent, theme->accent,
        theme->accent,
        /* stars / badges color */ theme->accent,
        /* star btn hover */ theme->accent,
        /* group icon btn */ theme->surface2, theme->border, theme->ink, theme->accent,
        /* desktop */ theme->ink, theme->ok, theme->accent2, theme->muted, theme->accent,
        theme->accent, on_accent, theme->accent,
        /* list */ theme->ink, theme->ok, theme->accent2, theme->muted, theme->accent, theme->ok,
        /* panel */ theme->surface, theme->border, theme->ink, theme->muted,
        /* sort header border+color, labels, active */ theme->border, theme->ink, theme->ink,
        theme->accent,
        /* theme rows */ theme->ink, theme->accent, theme->accent,
        /* footer */ theme->ink, theme->accent,
        /* dialog titles */ theme->ink,
        /* dialog body */ theme->bg, theme->ink,
        /* badge bg+fg, fav, auto */ theme->accent, theme->accent, theme->accent, theme->accent2,
        /* empty hint */ theme->muted,
        /* props labels */ theme->ink, theme->muted,
        /* groups header btn */ theme->muted, theme->accent,
        /* popover */ theme->surface, theme->surface, theme->ink, theme->border,
        /* menu items */ theme->ink, theme->accent,
        /* props/log scroll viewports */ theme->surface, theme->surface, theme->ink,
        /* scanner chrome */ theme->ink, theme->ink,
        /* chart btns */ theme->ink, theme->accent, theme->accent, theme->ink,
        /* group bar labels */ theme->ink,
        /* stock popover */ theme->surface, theme->surface, theme->ink, theme->border, theme->ink,
        /* content surfaces */ theme->surface, theme->ink,
        /* status bar */ theme->surface2, theme->border, theme->muted,
        /* header / footer / brand borders */ theme->border, theme->border, theme->sidebar,
        theme->accent,
        /* about actions */ theme->accent, theme->ink, theme->accent, theme->accent,
        /* about version */ theme->accent2,
        /* group bar bg */ theme->surface2, theme->border,
        /* chip bar */ theme->surface2, theme->border,
        /* suggested-action */ theme->accent, on_accent, theme->accent2,
        /* status work */ theme->accent);
}
