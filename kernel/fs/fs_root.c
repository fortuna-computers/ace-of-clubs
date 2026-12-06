// The root directory: a read-only VFS driver registered at the empty prefix,
// which gets every path no mount claims. "/" lists the mount points and the
// virtual directories (fs_mount_virtual); any other path reaching it names
// nothing.
#include "fs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "esp_vfs.h"
#include "esp_vfs_ops.h"

static const char *TAG = "fs";

#define ROOT_ENTRIES_MAX (FS_MOUNT_MAX + FS_VIRTUAL_MAX)

// What opendir returns: the VFS's DIR header first, then the names of the
// mount points and virtual directories as they were when it was opened.
typedef struct {
    DIR dir;
    char names[ROOT_ENTRIES_MAX][sizeof ((fs_mount_t *)0)->path];   // no "/"
    size_t count;
    size_t next;                 // index of the next name readdir returns
    struct dirent entry;
} root_dir_t;

static bool mounted;
static const char *virtual_paths[FS_VIRTUAL_MAX];
static size_t virtual_count;

static bool is_root(const char *path)
{
    return strcmp(path, "/") == 0 || strcmp(path, "") == 0;
}

static int root_open(void *ctx, const char *path, int flags, int mode)
{
    (void)ctx;
    (void)mode;
    if ((flags & O_ACCMODE) != O_RDONLY || (flags & O_CREAT)) {
        errno = EROFS;
        return -1;
    }
    errno = is_root(path) ? EISDIR : ENOENT;
    return -1;
}

static int root_stat(void *ctx, const char *path, struct stat *st)
{
    (void)ctx;
    if (!is_root(path)) {
        errno = ENOENT;
        return -1;
    }
    memset(st, 0, sizeof *st);
    st->st_mode = S_IFDIR | 0555;
    return 0;
}

static int root_access(void *ctx, const char *path, int amode)
{
    struct stat st;
    if (root_stat(ctx, path, &st) != 0)
        return -1;
    if (amode & W_OK) {
        errno = EROFS;
        return -1;
    }
    return 0;
}

static DIR *root_opendir(void *ctx, const char *path)
{
    (void)ctx;
    if (!is_root(path)) {
        errno = ENOENT;
        return NULL;
    }
    root_dir_t *d = calloc(1, sizeof *d);
    if (d == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    fs_mount_t mounts[FS_MOUNT_MAX];
    size_t n = fs_mounts(mounts, FS_MOUNT_MAX);
    for (size_t i = 0; i < n; i++)
        strlcpy(d->names[d->count++], mounts[i].path + 1, sizeof d->names[0]);
    for (size_t i = 0; i < virtual_count; i++)
        strlcpy(d->names[d->count++], virtual_paths[i] + 1, sizeof d->names[0]);
    return &d->dir;
}

static struct dirent *root_readdir(void *ctx, DIR *pdir)
{
    (void)ctx;
    root_dir_t *d = (root_dir_t *)pdir;
    if (d->next >= d->count)
        return NULL;   // end, errno unchanged
    d->entry.d_ino = (ino_t)(d->next + 1);
    d->entry.d_type = DT_DIR;
    strlcpy(d->entry.d_name, d->names[d->next], sizeof d->entry.d_name);
    d->next++;
    return &d->entry;
}

static long root_telldir(void *ctx, DIR *pdir)
{
    (void)ctx;
    return (long)((root_dir_t *)pdir)->next;
}

static void root_seekdir(void *ctx, DIR *pdir, long offset)
{
    (void)ctx;
    if (offset >= 0)
        ((root_dir_t *)pdir)->next = (size_t)offset;
}

static int root_closedir(void *ctx, DIR *pdir)
{
    (void)ctx;
    free(pdir);
    return 0;
}

static const esp_vfs_dir_ops_t root_dir_ops = {
    .stat_p = root_stat,
    .access_p = root_access,
    .opendir_p = root_opendir,
    .readdir_p = root_readdir,
    .telldir_p = root_telldir,
    .seekdir_p = root_seekdir,
    .closedir_p = root_closedir,
};

static const esp_vfs_fs_ops_t root_ops = {
    .open_p = root_open,
    .dir = &root_dir_ops,
};

esp_err_t fs_mount_root(void)
{
    if (mounted)
        return ESP_ERR_INVALID_STATE;
    // The empty prefix is the VFS's catch-all. READONLY_FS: the VFS itself
    // answers EROFS to write, unlink, mkdir...
    esp_err_t err = esp_vfs_register_fs("", &root_ops,
                                        ESP_VFS_FLAG_CONTEXT_PTR | ESP_VFS_FLAG_STATIC |
                                            ESP_VFS_FLAG_READONLY_FS,
                                        NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "/: VFS registration failed: %s", esp_err_to_name(err));
        return err;
    }
    mounted = true;
    ESP_LOGI(TAG, "/: root directory, read-only");
    return ESP_OK;
}

esp_err_t fs_mount_virtual(const char *path, const esp_vfs_fs_ops_t *ops)
{
    if (virtual_count == FS_VIRTUAL_MAX || strlen(path) >= sizeof ((fs_mount_t *)0)->path)
        return ESP_ERR_NO_MEM;
    esp_err_t err = esp_vfs_register_fs(path, ops, ESP_VFS_FLAG_CONTEXT_PTR | ESP_VFS_FLAG_STATIC,
                                        NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s: VFS registration failed: %s", path, esp_err_to_name(err));
        return err;
    }
    virtual_paths[virtual_count++] = path;
    ESP_LOGI(TAG, "%s: virtual directory", path);
    return ESP_OK;
}
