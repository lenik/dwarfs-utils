/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "config.h"
#include "paths.h"

#ifndef GETTEXT_PACKAGE
#define GETTEXT_PACKAGE TEXT_DOMAIN
#endif

#include <gio/gio.h>
#include <glib/gi18n-lib.h>
#include <libnemo-extension/nemo-extension-types.h>
#include <libnemo-extension/nemo-file-info.h>
#include <libnemo-extension/nemo-menu-provider.h>
#include <limits.h>
#include <string.h>

#define DWARFS_FM "dwarfs-fm"

typedef struct {
    GObject parent;
} NemoDwarfs;

typedef struct {
    GObjectClass parent;
} NemoDwarfsClass;

static GType dwarfs_type = 0;

static gboolean path_has_suffix_ci(const char *name, const char *suf) {
    size_t n, s, i;
    if (!name || !suf) {
        return FALSE;
    }
    n = strlen(name);
    s = strlen(suf);
    if (s > n) {
        return FALSE;
    }
    for (i = 0; i < s; i++) {
        if (g_ascii_tolower(name[n - s + i]) != g_ascii_tolower(suf[i])) {
            return FALSE;
        }
    }
    return TRUE;
}

static gboolean is_convertible_name(const char *name) {
    static const char *const sufs[] = {
        ".zip",  ".rar",     ".7z",      ".tar",     ".tar.gz",  ".tar.xz",
        ".tar.bz2", ".tar.zst", ".tgz",  ".txz",     ".tbz",     ".tbz2",
        ".tzst", ".sqfs",    ".sqxz",    ".squashfs", ".iso",    ".cbz",
        ".cbr",  NULL,
    };
    int i;
    if (!name || is_dwarfs_image_path(name)) {
        return FALSE;
    }
    for (i = 0; sufs[i]; i++) {
        if (path_has_suffix_ci(name, sufs[i])) {
            return TRUE;
        }
    }
    return FALSE;
}

static char *file_local_path(NemoFileInfo *file) {
    char *uri = nemo_file_info_get_uri(file);
    GFile *gf;
    char *path;

    if (!uri) {
        return NULL;
    }
    gf = g_file_new_for_uri(uri);
    path = g_file_get_path(gf);
    g_object_unref(gf);
    g_free(uri);
    return path;
}

static void spawn_fm(const char *cmd, GList *files) {
    GPtrArray *argv;
    GList *l;
    GError *err = NULL;

    argv = g_ptr_array_new();
    g_ptr_array_add(argv, (gpointer)DWARFS_FM);
    g_ptr_array_add(argv, (gpointer)cmd);
    for (l = files; l; l = l->next) {
        char *path = file_local_path(NEMO_FILE_INFO(l->data));
        if (path) {
            g_ptr_array_add(argv, path);
        }
    }
    g_ptr_array_add(argv, NULL);
    if (!g_spawn_async(NULL, (char **)argv->pdata, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                       &err)) {
        g_warning("dwarfs-fm spawn failed: %s", err->message);
        g_error_free(err);
    }
    {
        guint i;
        for (i = 2; i + 1 < argv->len; i++) {
            g_free(argv->pdata[i]);
        }
    }
    g_ptr_array_free(argv, TRUE);
}

static void free_str_notify(gpointer data, GClosure *closure) {
    (void)closure;
    g_free(data);
}

static void on_activate(NemoMenuItem *item, gpointer user_data) {
    const char *cmd = user_data;
    GList *files = g_object_get_data(G_OBJECT(item), "files");
    spawn_fm(cmd, files);
}

static NemoMenuItem *make_item(const char *name, const char *label, const char *tip,
                               const char *cmd, GList *files) {
    NemoMenuItem *item = nemo_menu_item_new(name, label, tip, "package-x-generic");
    g_signal_connect_data(item, "activate", G_CALLBACK(on_activate), g_strdup(cmd), free_str_notify,
                          0);
    g_object_set_data_full(G_OBJECT(item), "files", nemo_file_info_list_copy(files),
                           (GDestroyNotify)nemo_file_info_list_free);
    return item;
}

static GList *nemo_dwarfs_get_file_items(NemoMenuProvider *provider, GtkWidget *window,
                                         GList *files) {
    GList *items = NULL;
    NemoMenuItem *root;
    NemoMenu *submenu;
    gboolean any_dwarfs = FALSE;
    gboolean any_unmounted_dwarfs = FALSE;
    gboolean any_mounted = FALSE;
    gboolean any_dir = FALSE;
    gboolean any_convertible = FALSE;
    gboolean any_local = FALSE;
    GList *l;

    (void)provider;
    (void)window;

    if (!files) {
        return NULL;
    }

    for (l = files; l; l = l->next) {
        NemoFileInfo *fi = l->data;
        char *name;
        char *uri;
        GFile *gf;
        char *scheme;
        char *path;

        uri = nemo_file_info_get_uri(fi);
        if (!uri) {
            continue;
        }
        gf = g_file_new_for_uri(uri);
        scheme = g_file_get_uri_scheme(gf);
        path = g_file_get_path(gf);
        g_object_unref(gf);
        g_free(uri);
        if (!scheme || strcmp(scheme, "file") != 0 || !path) {
            g_free(scheme);
            g_free(path);
            continue;
        }
        g_free(scheme);
        any_local = TRUE;
        name = nemo_file_info_get_name(fi);
        if (nemo_file_info_is_directory(fi)) {
            any_dir = TRUE;
            if (is_dwarfs_mount_dir(path)) {
                any_mounted = TRUE;
            }
        } else if (name && is_dwarfs_image_path(name)) {
            char sib[PATH_MAX];
            any_dwarfs = TRUE;
            if (sibling_mount_path(path, sib, sizeof(sib)) == 0 && is_dwarfs_mount_dir(sib)) {
                any_mounted = TRUE;
            } else {
                any_unmounted_dwarfs = TRUE;
            }
        } else if (name && is_convertible_name(name)) {
            any_convertible = TRUE;
        }
        g_free(name);
        g_free(path);
    }

    if (!any_local) {
        return NULL;
    }

    root = nemo_menu_item_new("NemoDwarfs::root", _("DwarFS"), _("DwarFS tools"),
                              "package-x-generic");
    submenu = nemo_menu_new();

    if (any_dwarfs) {
        nemo_menu_append_item(submenu, make_item("NemoDwarfs::open", _("Open"),
                                                 _("Open in DwarFS Viewer"), "open", files));
        nemo_menu_append_item(submenu,
                              make_item("NemoDwarfs::unarchive", _("Unarchive"),
                                        _("Extract DwarFS image"), "unarchive", files));
        nemo_menu_append_item(submenu,
                              make_item("NemoDwarfs::check", _("Check integrity"),
                                        _("Verify image integrity"), "check", files));
    }

    if (any_unmounted_dwarfs) {
        nemo_menu_append_item(submenu, make_item("NemoDwarfs::mount", _("Mount"),
                                                 _("FUSE-mount at sibling directory"), "mount",
                                                 files));
    }

    if (any_mounted) {
        nemo_menu_append_item(submenu,
                              make_item("NemoDwarfs::unmount", _("Unmount"),
                                        _("Unmount sibling/mount directory"), "unmount", files));
    }

    if (any_dir || (!any_dwarfs && !any_convertible)) {
        nemo_menu_append_item(submenu, make_item("NemoDwarfs::archive", _("Archive"),
                                                 _("Create DwarFS image"), "archive", files));
    }

    if (any_convertible) {
        nemo_menu_append_item(submenu,
                              make_item("NemoDwarfs::convert", _("Convert to DwarFS"),
                                        _("Convert archive to DwarFS"), "convert", files));
    }

    nemo_menu_item_set_submenu(root, submenu);
    items = g_list_append(items, root);
    return items;
}

static void menu_provider_iface_init(gpointer g_iface, gpointer iface_data) {
    NemoMenuProviderIface *iface = g_iface;
    (void)iface_data;
    iface->get_file_items = nemo_dwarfs_get_file_items;
}

static void nemo_dwarfs_register_type(GTypeModule *module) {
    static const GTypeInfo info = {
        sizeof(NemoDwarfsClass),
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
        sizeof(NemoDwarfs),
        0,
        NULL,
        NULL,
    };
    static const GInterfaceInfo menu_info = {menu_provider_iface_init, NULL, NULL};

    dwarfs_type = g_type_module_register_type(module, G_TYPE_OBJECT, "NemoDwarfs", &info, 0);
    g_type_module_add_interface(module, dwarfs_type, NEMO_TYPE_MENU_PROVIDER, &menu_info);
}

static GType type_list[1];

void nemo_module_initialize(GTypeModule *module) {
    bindtextdomain(TEXT_DOMAIN, LOCALEDIR);
    bind_textdomain_codeset(TEXT_DOMAIN, "UTF-8");
    nemo_dwarfs_register_type(module);
    type_list[0] = dwarfs_type;
}

void nemo_module_shutdown(void) {}

void nemo_module_list_types(const GType **types, int *num_types) {
    *types = type_list;
    *num_types = G_N_ELEMENTS(type_list);
}
