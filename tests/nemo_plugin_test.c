/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define _POSIX_C_SOURCE 200809L

#include <dlfcn.h>
#include <gio/gio.h>
#include <glib-object.h>
#include <glib.h>
#include <libnemo-extension/nemo-extension-types.h>
#include <libnemo-extension/nemo-file-info.h>
#include <libnemo-extension/nemo-menu-provider.h>

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* Minimal GTypeModule matching Nemo's extension loader. */
typedef struct {
    GTypeModule parent;
    char *path;
    void *handle;
    void (*init_fn)(GTypeModule *);
    void (*shutdown_fn)(void);
    void (*list_types_fn)(const GType **, int *);
} TestNemoModule;

typedef struct {
    GTypeModuleClass parent_class;
} TestNemoModuleClass;

G_DEFINE_TYPE(TestNemoModule, test_nemo_module, G_TYPE_TYPE_MODULE)

static gboolean test_nemo_module_load(GTypeModule *gmodule) {
    TestNemoModule *self = (TestNemoModule *)gmodule;
    self->handle = dlopen(self->path, RTLD_LAZY | RTLD_LOCAL);
    if (!self->handle) {
        fprintf(stderr, "dlopen(%s) failed: %s\n", self->path, dlerror());
        return FALSE;
    }
    *(void **)(&self->init_fn) = dlsym(self->handle, "nemo_module_initialize");
    *(void **)(&self->shutdown_fn) = dlsym(self->handle, "nemo_module_shutdown");
    *(void **)(&self->list_types_fn) = dlsym(self->handle, "nemo_module_list_types");
    if (!self->init_fn || !self->shutdown_fn || !self->list_types_fn) {
        fprintf(stderr, "Missing nemo_module_* symbols in %s\n", self->path);
        return FALSE;
    }
    self->init_fn(gmodule);
    return TRUE;
}

static void test_nemo_module_unload(GTypeModule *gmodule) {
    TestNemoModule *self = (TestNemoModule *)gmodule;
    if (self->shutdown_fn) {
        self->shutdown_fn();
    }
    if (self->handle) {
        dlclose(self->handle);
        self->handle = NULL;
    }
}

static void test_nemo_module_init(TestNemoModule *self) {
    self->path = NULL;
    self->handle = NULL;
}

static void test_nemo_module_class_init(TestNemoModuleClass *klass) {
    GTypeModuleClass *tm_class = G_TYPE_MODULE_CLASS(klass);
    tm_class->load = test_nemo_module_load;
    tm_class->unload = test_nemo_module_unload;
}

/* Mock NemoFileInfo implementation for isolated testing without running Nemo's file cache. */
typedef struct {
    GObject parent;
    char *uri;
    char *name;
    gboolean is_dir;
} MockFileInfo;

typedef struct {
    GObjectClass parent_class;
} MockFileInfoClass;

static char *mock_get_uri(NemoFileInfo *file) {
    return g_strdup(((MockFileInfo *)file)->uri);
}

static char *mock_get_name(NemoFileInfo *file) {
    return g_strdup(((MockFileInfo *)file)->name);
}

static gboolean mock_is_directory(NemoFileInfo *file) {
    return ((MockFileInfo *)file)->is_dir;
}

static void mock_file_info_iface_init(gpointer g_iface, gpointer iface_data) {
    NemoFileInfoInterface *iface = g_iface;
    (void)iface_data;
    iface->get_uri = mock_get_uri;
    iface->get_name = mock_get_name;
    iface->is_directory = mock_is_directory;
}

G_DEFINE_TYPE_WITH_CODE(MockFileInfo, mock_file_info, G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(NEMO_TYPE_FILE_INFO, mock_file_info_iface_init))

static void mock_file_info_finalize(GObject *obj) {
    MockFileInfo *self = (MockFileInfo *)obj;
    g_free(self->uri);
    g_free(self->name);
    G_OBJECT_CLASS(mock_file_info_parent_class)->finalize(obj);
}

static void mock_file_info_init(MockFileInfo *self) {
    self->uri = NULL;
    self->name = NULL;
    self->is_dir = FALSE;
}

static void mock_file_info_class_init(MockFileInfoClass *klass) {
    G_OBJECT_CLASS(klass)->finalize = mock_file_info_finalize;
}

static NemoFileInfo *make_mock_file(const char *path_or_uri, const char *name, gboolean is_dir) {
    MockFileInfo *fi = g_object_new(mock_file_info_get_type(), NULL);
    if (strstr(path_or_uri, "://")) {
        fi->uri = g_strdup(path_or_uri);
    } else {
        GFile *gf = g_file_new_for_path(path_or_uri);
        fi->uri = g_file_get_uri(gf);
        g_object_unref(gf);
    }
    fi->name = g_strdup(name);
    fi->is_dir = is_dir;
    return NEMO_FILE_INFO(fi);
}

static GList *get_submenu_items(NemoMenuProvider *provider, GList *files, NemoMenuItem **out_root) {
    GList *top = nemo_menu_provider_get_file_items(provider, NULL, files);
    if (!top) {
        if (out_root) {
            *out_root = NULL;
        }
        return NULL;
    }
    assert(g_list_length(top) == 1);
    NemoMenuItem *root = NEMO_MENU_ITEM(top->data);
    char *root_name = NULL;
    NemoMenu *submenu = NULL;
    g_object_get(root, "name", &root_name, "menu", &submenu, NULL);
    assert(root_name && strcmp(root_name, "NemoDwarfs::root") == 0);
    g_free(root_name);
    assert(submenu != NULL);
    GList *sub_items = nemo_menu_get_items(submenu);
    g_object_unref(submenu);
    if (out_root) {
        *out_root = g_object_ref(root);
    }
    nemo_menu_item_list_free(top);
    return sub_items;
}

static NemoMenuItem *find_item(GList *items, const char *expected_name) {
    for (GList *l = items; l; l = l->next) {
        NemoMenuItem *it = NEMO_MENU_ITEM(l->data);
        char *name = NULL;
        g_object_get(it, "name", &name, NULL);
        gboolean match = (name && strcmp(name, expected_name) == 0);
        g_free(name);
        if (match) {
            return it;
        }
    }
    return NULL;
}

static void assert_exact_items(GList *items, const char *const *expected, size_t count) {
    assert(g_list_length(items) == count);
    for (size_t i = 0; i < count; ++i) {
        assert(find_item(items, expected[i]) != NULL);
    }
}

static int wait_for_file_nonempty(const char *path, char *buf, size_t buf_sz) {
    for (int i = 0; i < 40; ++i) {
        FILE *fp = fopen(path, "r");
        if (fp) {
            size_t n = fread(buf, 1, buf_sz - 1, fp);
            fclose(fp);
            if (n > 0) {
                buf[n] = '\0';
                return 0;
            }
        }
        g_usleep(50000);
    }
    return -1;
}

static int run_cmd(const char *cmd) {
    int rc = system(cmd);
    return (rc != -1 && WIFEXITED(rc)) ? WEXITSTATUS(rc) : -1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s /path/to/nemo-dwarfs.so\n", argv[0]);
        return 2;
    }

    TestNemoModule *mod = g_object_new(test_nemo_module_get_type(), NULL);
    mod->path = g_strdup(argv[1]);
    g_type_module_set_name(G_TYPE_MODULE(mod), "nemo-dwarfs");
    assert(g_type_module_use(G_TYPE_MODULE(mod)));

    const GType *types = NULL;
    int num_types = 0;
    mod->list_types_fn(&types, &num_types);
    assert(num_types == 1);
    assert(types != NULL && types[0] != 0);

    GObject *obj = g_object_new(types[0], NULL);
    assert(NEMO_IS_MENU_PROVIDER(obj));
    NemoMenuProvider *provider = NEMO_MENU_PROVIDER(obj);

    /* Create isolated temp dir and fake dwarfs-fm stub to verify activation dispatch. */
    char tmp_tmpl[] = "/tmp/dwarfs-nemo-test-XXXXXX";
    char *tmp_dir = mkdtemp(tmp_tmpl);
    assert(tmp_dir != NULL);

    char bin_dir[512], log_file[512], stub_path[512];
    snprintf(bin_dir, sizeof(bin_dir), "%s/bin", tmp_dir);
    snprintf(log_file, sizeof(log_file), "%s/fm.log", tmp_dir);
    snprintf(stub_path, sizeof(stub_path), "%s/dwarfs-fm", bin_dir);
    assert(mkdir(bin_dir, 0755) == 0);

    FILE *sf = fopen(stub_path, "w");
    assert(sf != NULL);
    fprintf(sf, "#!/bin/sh\nprintf '%%s\\n' \"$*\" > '%s'\n", log_file);
    fclose(sf);
    assert(chmod(stub_path, 0755) == 0);

    const char *old_path = getenv("PATH");
    char new_path[4096];
    snprintf(new_path, sizeof(new_path), "%s:%s", bin_dir, old_path ? old_path : "/usr/bin:/bin");
    setenv("PATH", new_path, 1);

    /* Case 1: Remote URI -> NULL */
    {
        NemoFileInfo *fi = make_mock_file("http://example.com/test.dwarfs", "test.dwarfs", FALSE);
        GList *files = g_list_append(NULL, fi);
        GList *sub = get_submenu_items(provider, files, NULL);
        assert(sub == NULL);
        g_list_free_full(files, g_object_unref);
    }

    /* Case 2: Ordinary unmounted directory -> ONLY Archive (no Unmount!) */
    {
        char dir_p[512];
        snprintf(dir_p, sizeof(dir_p), "%s/myfolder", tmp_dir);
        assert(mkdir(dir_p, 0755) == 0);

        NemoFileInfo *fi = make_mock_file(dir_p, "myfolder", TRUE);
        GList *files = g_list_append(NULL, fi);
        GList *sub = get_submenu_items(provider, files, NULL);
        const char *expected[] = {"NemoDwarfs::archive"};
        assert_exact_items(sub, expected, 1);

        /* Activate Archive and confirm dwarfs-fm archive <dir> was spawned! */
        unlink(log_file);
        NemoMenuItem *arch_item = find_item(sub, "NemoDwarfs::archive");
        nemo_menu_item_activate(arch_item);
        char line[1024];
        assert(wait_for_file_nonempty(log_file, line, sizeof(line)) == 0);
        char want[1024];
        snprintf(want, sizeof(want), "archive %s\n", dir_p);
        assert(strcmp(line, want) == 0);

        nemo_menu_item_list_free(sub);
        g_list_free_full(files, g_object_unref);
    }

    /* Case 3: Regular non-archive file -> ONLY Archive */
    {
        char f_p[512];
        snprintf(f_p, sizeof(f_p), "%s/notes.txt", tmp_dir);
        FILE *fp = fopen(f_p, "w");
        assert(fp != NULL);
        fputs("hi\n", fp);
        fclose(fp);

        NemoFileInfo *fi = make_mock_file(f_p, "notes.txt", FALSE);
        GList *files = g_list_append(NULL, fi);
        GList *sub = get_submenu_items(provider, files, NULL);
        const char *expected[] = {"NemoDwarfs::archive"};
        assert_exact_items(sub, expected, 1);
        nemo_menu_item_list_free(sub);
        g_list_free_full(files, g_object_unref);
    }

    /* Case 4: Convertible archives (.zip, .tar.gz, .sqxz, .iso) -> ONLY Convert to DwarFS */
    {
        const char *names[] = {"a.zip", "b.tar.gz", "c.sqxz", "d.iso"};
        for (size_t i = 0; i < 4; ++i) {
            char p[512];
            snprintf(p, sizeof(p), "%s/%s", tmp_dir, names[i]);
            NemoFileInfo *fi = make_mock_file(p, names[i], FALSE);
            GList *files = g_list_append(NULL, fi);
            GList *sub = get_submenu_items(provider, files, NULL);
            const char *expected[] = {"NemoDwarfs::convert"};
            assert_exact_items(sub, expected, 1);

            if (i == 1) { /* Also verify activation for .tar.gz */
                unlink(log_file);
                nemo_menu_item_activate(find_item(sub, "NemoDwarfs::convert"));
                char line[1024], want[1024];
                assert(wait_for_file_nonempty(log_file, line, sizeof(line)) == 0);
                snprintf(want, sizeof(want), "convert %s\n", p);
                assert(strcmp(line, want) == 0);
            }

            nemo_menu_item_list_free(sub);
            g_list_free_full(files, g_object_unref);
        }
    }

    /* Case 5: Unmounted .dwarfs image -> Open, Unarchive, Check integrity, Mount */
    {
        char img_p[512];
        snprintf(img_p, sizeof(img_p), "%s/sample.dwarfs", tmp_dir);
        NemoFileInfo *fi = make_mock_file(img_p, "sample.dwarfs", FALSE);
        GList *files = g_list_append(NULL, fi);
        GList *sub = get_submenu_items(provider, files, NULL);
        const char *expected[] = {
            "NemoDwarfs::open",
            "NemoDwarfs::unarchive",
            "NemoDwarfs::check",
            "NemoDwarfs::mount",
        };
        assert_exact_items(sub, expected, 4);

        /* Activate Open & Check & Mount */
        const char *acts[][2] = {
            {"NemoDwarfs::open", "open"},
            {"NemoDwarfs::check", "check"},
            {"NemoDwarfs::mount", "mount"},
            {"NemoDwarfs::unarchive", "unarchive"},
        };
        for (size_t i = 0; i < 4; ++i) {
            unlink(log_file);
            nemo_menu_item_activate(find_item(sub, acts[i][0]));
            char line[1024], want[1024];
            assert(wait_for_file_nonempty(log_file, line, sizeof(line)) == 0);
            snprintf(want, sizeof(want), "%s %s\n", acts[i][1], img_p);
            assert(strcmp(line, want) == 0);
        }

        nemo_menu_item_list_free(sub);
        g_list_free_full(files, g_object_unref);
    }

    /* Case 6: Live FUSE-mounted .dwarfs image & sibling directory (if dwarfs + /dev/fuse usable) */
    if (access("/dev/fuse", R_OK | W_OK) == 0 &&
        run_cmd("command -v mkdwarfs >/dev/null 2>&1 && command -v dwarfs >/dev/null 2>&1") == 0) {
        char cmd[2048];
        char img_p[512], mnt_p[512];
        snprintf(img_p, sizeof(img_p), "%s/live.dwarfs", tmp_dir);
        snprintf(mnt_p, sizeof(mnt_p), "%s/live", tmp_dir);
        snprintf(cmd, sizeof(cmd),
                 "mkdwarfs -i '%s/myfolder' -o '%s' -l 1 -f >/dev/null 2>&1 && "
                 "mkdir -p '%s' && dwarfs '%s' '%s' >/dev/null 2>&1",
                 tmp_dir, img_p, mnt_p, img_p, mnt_p);
        if (run_cmd(cmd) == 0) {
            /* Wait briefly for mount entry to appear */
            g_usleep(200000);

            /* Mounted image -> Open, Unarchive, Check, Unmount (NO Mount!) */
            NemoFileInfo *img_fi = make_mock_file(img_p, "live.dwarfs", FALSE);
            GList *img_files = g_list_append(NULL, img_fi);
            GList *img_sub = get_submenu_items(provider, img_files, NULL);
            const char *img_expected[] = {
                "NemoDwarfs::open",
                "NemoDwarfs::unarchive",
                "NemoDwarfs::check",
                "NemoDwarfs::unmount",
            };
            assert_exact_items(img_sub, img_expected, 4);

            unlink(log_file);
            nemo_menu_item_activate(find_item(img_sub, "NemoDwarfs::unmount"));
            char line[1024], want[1024];
            assert(wait_for_file_nonempty(log_file, line, sizeof(line)) == 0);
            snprintf(want, sizeof(want), "unmount %s\n", img_p);
            assert(strcmp(line, want) == 0);
            nemo_menu_item_list_free(img_sub);
            g_list_free_full(img_files, g_object_unref);

            /* Mounted sibling directory -> Unmount, Archive */
            NemoFileInfo *dir_fi = make_mock_file(mnt_p, "live", TRUE);
            GList *dir_files = g_list_append(NULL, dir_fi);
            GList *dir_sub = get_submenu_items(provider, dir_files, NULL);
            const char *dir_expected[] = {
                "NemoDwarfs::unmount",
                "NemoDwarfs::archive",
            };
            assert_exact_items(dir_sub, dir_expected, 2);
            nemo_menu_item_list_free(dir_sub);
            g_list_free_full(dir_files, g_object_unref);

            snprintf(cmd, sizeof(cmd),
                     "fusermount3 -u '%s' 2>/dev/null || fusermount -u '%s' 2>/dev/null || true",
                     mnt_p, mnt_p);
            (void)run_cmd(cmd);
        }
    }

    g_object_unref(obj);
    g_free(mod->path);

    char rm_cmd[1024];
    snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf '%s'", tmp_dir);
    (void)run_cmd(rm_cmd);

    printf("nemo_plugin_test passed.\n");
    return 0;
}
