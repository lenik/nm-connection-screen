/*
 * Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "stock_icons.h"
#include "config.h"

#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

static const char *const stock_names[] = {
    "network",
    "arrows-split",
    "arrows-maximize",
    "wifi",
    "wifi-0",
    "wifi-1",
    "wifi-2",
    "wifi-off",
    "access-point",
    "router",
    "server",
    "cloud",
    "world",
    "home",
    "star",
    "folder",
    "device-desktop",
    "device-laptop",
    "cpu",
    "robot",
    "bluetooth",
    "shield-lock",
    "lock",
    "key",
    "building-bridge",
    "share",
    "link",
    "database",
    "box",
    "apps",
    "users",
    "heart",
    "bookmark",
    "flag",
    "map-pin",
    "antenna",
    "plug",
    "plug-connected",
    "topology-star",
    "topology-ring",
    "cloud-network",
    "world-www",
    "bolt",
    "refresh",
    NULL,
};

static GPtrArray *catalog; /* char* basenames, sorted */

/* Bundled subset first, then optional system tabler-icons, then source tree. */
static const char *const *outline_dir_candidates(void) {
    static const char *dirs[8];
    static gboolean ready;
    if (ready) {
        return dirs;
    }
    guint n = 0;
    dirs[n++] = NCS_TABLER_BUNDLED_OUTLINE_DIR;
    dirs[n++] = NCS_TABLER_SYSTEM_OUTLINE_DIR;
    dirs[n++] = NCS_SOURCE_TABLER_OUTLINE_DIR;
    const char *src = g_getenv("NCS_SOURCE_ROOT");
    if (src && *src) {
        static char *from_env;
        g_free(from_env);
        from_env = g_build_filename(src, "data", "tabler-icons", "outline", NULL);
        dirs[n++] = from_env;
    }
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe) {
        static char *from_exe;
        char *dir = g_path_get_dirname(exe);
        g_free(from_exe);
        /* build/nm-connection-screen → ../data/tabler-icons/outline */
        from_exe = g_build_filename(dir, "..", "data", "tabler-icons", "outline", NULL);
        g_free(dir);
        g_free(exe);
        dirs[n++] = from_exe;
    }
    dirs[n] = NULL;
    ready = TRUE;
    return dirs;
}

static gboolean scan_outline_dir(const char *dirpath, GPtrArray *out, GHashTable *seen) {
    if (!dirpath || !*dirpath || !g_file_test(dirpath, G_FILE_TEST_IS_DIR)) {
        return FALSE;
    }
    GDir *dir = g_dir_open(dirpath, 0, NULL);
    if (!dir) {
        return FALSE;
    }
    const char *name;
    gboolean any = FALSE;
    while ((name = g_dir_read_name(dir)) != NULL) {
        if (!g_str_has_suffix(name, ".svg")) {
            continue;
        }
        char *base = g_strndup(name, strlen(name) - 4);
        if (seen && g_hash_table_contains(seen, base)) {
            g_free(base);
            continue;
        }
        if (seen) {
            g_hash_table_add(seen, g_strdup(base));
        }
        g_ptr_array_add(out, base);
        any = TRUE;
    }
    g_dir_close(dir);
    return any;
}

const char *const *ncs_stock_icon_names(void) {
    return stock_names;
}

const char *ncs_stock_icon_basename(const char *icon_name) {
    if (!icon_name || !*icon_name) {
        return "";
    }
    if (g_str_has_prefix(icon_name, NCS_TABLER_PREFIX)) {
        return icon_name + strlen(NCS_TABLER_PREFIX);
    }
    return icon_name;
}

const GPtrArray *ncs_stock_icon_catalog(void) {
    if (catalog) {
        return catalog;
    }
    catalog = g_ptr_array_new_with_free_func(g_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    /* Prefer the optional system package for the full picker set. */
    if (!scan_outline_dir(NCS_TABLER_SYSTEM_OUTLINE_DIR, catalog, seen)) {
        const char *const *dirs = outline_dir_candidates();
        for (guint i = 0; dirs[i]; i++) {
            if (g_strcmp0(dirs[i], NCS_TABLER_SYSTEM_OUTLINE_DIR) == 0) {
                continue;
            }
            scan_outline_dir(dirs[i], catalog, seen);
        }
    }
    g_hash_table_unref(seen);
    if (catalog->len == 0) {
        for (guint i = 0; stock_names[i]; i++) {
            g_ptr_array_add(catalog, g_strdup(stock_names[i]));
        }
    }
    g_ptr_array_sort_values(catalog, (GCompareFunc)strcmp);
    return catalog;
}

GPtrArray *ncs_stock_icon_search(const char *keyword, guint limit) {
    const GPtrArray *all = ncs_stock_icon_catalog();
    GPtrArray *out = g_ptr_array_new();
    char *needle = NULL;
    if (keyword && *keyword) {
        needle = g_utf8_strdown(keyword, -1);
        g_strstrip(needle);
    }

    if (!needle || !*needle) {
        GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
        for (guint i = 0; stock_names[i] && out->len < limit; i++) {
            g_ptr_array_add(out, (gpointer)stock_names[i]);
            g_hash_table_add(seen, (gpointer)stock_names[i]);
        }
        for (guint i = 0; i < all->len && out->len < limit; i++) {
            const char *n = g_ptr_array_index(all, i);
            if (g_hash_table_contains(seen, n)) {
                continue;
            }
            g_ptr_array_add(out, (gpointer)n);
        }
        g_hash_table_unref(seen);
        g_free(needle);
        return out;
    }

    for (guint i = 0; i < all->len && out->len < limit; i++) {
        const char *n = g_ptr_array_index(all, i);
        char *low = g_utf8_strdown(n, -1);
        gboolean hit = strstr(low, needle) != NULL;
        g_free(low);
        if (hit) {
            g_ptr_array_add(out, (gpointer)n);
        }
    }
    g_free(needle);
    return out;
}

gboolean ncs_stock_icon_is_ref(const char *icon_name) {
    if (!icon_name || !*icon_name) {
        return FALSE;
    }
    if (g_str_has_prefix(icon_name, NCS_TABLER_PREFIX)) {
        return TRUE;
    }
    for (guint i = 0; stock_names[i]; i++) {
        if (strcmp(icon_name, stock_names[i]) == 0) {
            return TRUE;
        }
    }
    return ncs_stock_icon_path(icon_name) != NULL;
}

const char *ncs_stock_icon_path(const char *name) {
    static GHashTable *cache;
    if (!name || !*name) {
        return NULL;
    }
    const char *base = ncs_stock_icon_basename(name);
    if (!*base) {
        return NULL;
    }
    if (!cache) {
        cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    }
    const char *hit = g_hash_table_lookup(cache, base);
    if (hit) {
        return *hit ? hit : NULL;
    }
    char *file = g_strdup_printf("%s.svg", base);
    const char *const *dirs = outline_dir_candidates();
    for (guint i = 0; dirs[i]; i++) {
        char *path = g_build_filename(dirs[i], file, NULL);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            g_free(file);
            g_hash_table_insert(cache, g_strdup(base), path);
            return path;
        }
        g_free(path);
    }
    g_free(file);
    g_hash_table_insert(cache, g_strdup(base), g_strdup(""));
    return NULL;
}

/*
 * Gtk only remaps SVG currentColor when the basename ends with -symbolic.
 * Symlink the package outline SVG from $XDG_RUNTIME_DIR (not ~/.cache) so
 * CSS color: still tints toolbar / list / group icons.
 */
static const char *symbolic_svg_alias(const char *src_path) {
    static GHashTable *aliases;
    if (!src_path || !*src_path) {
        return NULL;
    }
    if (!aliases) {
        aliases = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    }
    const char *hit = g_hash_table_lookup(aliases, src_path);
    if (hit) {
        return *hit ? hit : src_path;
    }
    char *base = g_path_get_basename(src_path);
    if (g_str_has_suffix(base, "-symbolic.svg") || g_str_has_suffix(base, "-symbolic.SVG")) {
        g_free(base);
        g_hash_table_insert(aliases, g_strdup(src_path), g_strdup(src_path));
        return src_path;
    }
    char *stem = NULL;
    if (g_str_has_suffix(base, ".svg") || g_str_has_suffix(base, ".SVG")) {
        stem = g_strndup(base, strlen(base) - 4);
    } else {
        stem = g_strdup(base);
    }
    g_free(base);
    char *dir =
        g_build_filename(g_get_user_runtime_dir(), "nm-connection-screen", "tabler-symbolic", NULL);
    g_mkdir_with_parents(dir, 0700);
    char *dest_name = g_strdup_printf("%s-symbolic.svg", stem);
    char *dest = g_build_filename(dir, dest_name, NULL);
    g_free(stem);
    g_free(dest_name);
    g_free(dir);
    if (!g_file_test(dest, G_FILE_TEST_EXISTS)) {
        if (symlink(src_path, dest) != 0) {
            /* Runtime FS without symlink support — fall back to package path. */
            g_free(dest);
            g_hash_table_insert(aliases, g_strdup(src_path), g_strdup(src_path));
            return src_path;
        }
    }
    g_hash_table_insert(aliases, g_strdup(src_path), dest);
    return dest;
}

/* Prefer GtkIconPaintable so SVG stays sharp on HiDPI (avoid blurry raster). */
static void image_set_from_svg_file(GtkImage *image, const char *path) {
    int px = gtk_image_get_pixel_size(image);
    if (px <= 0) {
        px = 16;
    }
    int scale = gtk_widget_get_scale_factor(GTK_WIDGET(image));
    if (scale < 1) {
        scale = 1;
    }
    const char *load_path = symbolic_svg_alias(path);
    GFile *file = g_file_new_for_path(load_path);
    GtkIconPaintable *paint = gtk_icon_paintable_new_for_file(file, px, scale);
    g_object_unref(file);
    if (paint) {
        gtk_image_set_from_paintable(image, GDK_PAINTABLE(paint));
        g_object_unref(paint);
        return;
    }
    gtk_image_set_from_file(image, path);
}

static void apply_named_icon(GtkImage *image, const char *name) {
    if (!name || !*name) {
        gtk_image_set_from_icon_name(image, "folder-symbolic");
        return;
    }
    const char *path = ncs_stock_icon_path(name);
    if (path) {
        image_set_from_svg_file(image, path);
        return;
    }
    gtk_image_set_from_icon_name(image, name);
}

void ncs_stock_icon_apply(GtkImage *image, const char *icon_name, const char *icon_path,
                          const char *fallback) {
    if (!image) {
        return;
    }
    gtk_widget_add_css_class(GTK_WIDGET(image), "ncs-stock-icon");
    if (icon_path && *icon_path && g_file_test(icon_path, G_FILE_TEST_IS_REGULAR)) {
        if (g_str_has_suffix(icon_path, ".svg") || g_str_has_suffix(icon_path, ".SVG")) {
            image_set_from_svg_file(image, icon_path);
        } else {
            gtk_image_set_from_file(image, icon_path);
        }
        return;
    }
    if (icon_name && *icon_name) {
        apply_named_icon(image, icon_name);
        return;
    }
    apply_named_icon(image, fallback && *fallback ? fallback : "folder-symbolic");
}

GIcon *ncs_stock_gicon(const char *icon_name, const char *icon_path) {
    if (icon_path && *icon_path && g_file_test(icon_path, G_FILE_TEST_IS_REGULAR)) {
        const char *load =
            (g_str_has_suffix(icon_path, ".svg") || g_str_has_suffix(icon_path, ".SVG"))
                ? symbolic_svg_alias(icon_path)
                : icon_path;
        GFile *f = g_file_new_for_path(load);
        GIcon *icon = G_ICON(g_file_icon_new(f));
        g_object_unref(f);
        return icon;
    }
    if (icon_name && *icon_name) {
        const char *path = ncs_stock_icon_path(icon_name);
        if (path) {
            const char *load = symbolic_svg_alias(path);
            GFile *f = g_file_new_for_path(load);
            GIcon *icon = G_ICON(g_file_icon_new(f));
            g_object_unref(f);
            return icon;
        }
        return g_themed_icon_new(icon_name);
    }
    return NULL;
}
