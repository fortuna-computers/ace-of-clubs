// /mq: the queues' names as a directory, for `ls` and `rm`. A VFS driver
// on the queue table: names are listed and unlinked here, but queues are
// opened only with mq_open (open() here gets EACCES), since a queue is not
// a byte stream.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "fs.h"
#include "ipc.h"
#include "ipc_own.h"

// What opendir returns: the VFS's DIR header first, then the names as they
// were when the directory was opened.
typedef struct {
    DIR dir;
    ipc_mq_info_t queues[IPC_MQ_MAX];
    size_t count;
    size_t next;
    struct dirent entry;
} mq_dir_t;

// The VFS hands the path after "/mq": "" or "/" for the directory itself.
static bool is_dir(const char *path)
{
    return path[0] == '\0' || strcmp(path, "/") == 0;
}

static int fail(int err)
{
    errno = err;
    return -1;
}

static int mq_vfs_open(void *ctx, const char *path, int flags, int mode)
{
    (void)ctx;
    (void)flags;
    (void)mode;
    if (is_dir(path))
        return fail(EISDIR);
    ipc_mq_info_t info;
    return fail(ipc_mq_find_info(path, &info) || (flags & O_CREAT) ? EACCES : ENOENT);
}

static int mq_vfs_stat(void *ctx, const char *path, struct stat *st)
{
    (void)ctx;
    memset(st, 0, sizeof *st);
    if (is_dir(path)) {
        st->st_mode = S_IFDIR | 0777;
        return 0;
    }
    ipc_mq_info_t info;
    if (!ipc_mq_find_info(path, &info))
        return fail(ENOENT);
    st->st_mode = S_IFIFO | 0666;
    st->st_size = info.curmsgs;   // messages waiting, not bytes
    st->st_nlink = 1;
    return 0;
}

static int mq_vfs_access(void *ctx, const char *path, int amode)
{
    (void)amode;
    struct stat st;
    return mq_vfs_stat(ctx, path, &st);
}

static int mq_vfs_unlink(void *ctx, const char *path)
{
    (void)ctx;
    if (is_dir(path))
        return fail(EISDIR);
    int err = ipc_mq_unlink(path);
    return err == 0 ? 0 : fail(-err);
}

static int mq_vfs_refuse_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    (void)from;
    (void)to;
    return fail(EACCES);
}

static int mq_vfs_refuse_mkdir(void *ctx, const char *path, mode_t mode)
{
    (void)ctx;
    (void)path;
    (void)mode;
    return fail(EACCES);
}

static DIR *mq_vfs_opendir(void *ctx, const char *path)
{
    (void)ctx;
    if (!is_dir(path)) {
        ipc_mq_info_t info;
        errno = ipc_mq_find_info(path, &info) ? ENOTDIR : ENOENT;
        return NULL;
    }
    mq_dir_t *d = calloc(1, sizeof *d);
    if (d == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    d->count = ipc_mq_list(d->queues, IPC_MQ_MAX);
    return &d->dir;
}

static struct dirent *mq_vfs_readdir(void *ctx, DIR *pdir)
{
    (void)ctx;
    mq_dir_t *d = (mq_dir_t *)pdir;
    if (d->next >= d->count)
        return NULL;   // end, errno unchanged
    d->entry.d_ino = (ino_t)(d->next + 1);
    d->entry.d_type = DT_FIFO;
    strlcpy(d->entry.d_name, d->queues[d->next].name + 1, sizeof d->entry.d_name);
    d->next++;
    return &d->entry;
}

static long mq_vfs_telldir(void *ctx, DIR *pdir)
{
    (void)ctx;
    return (long)((mq_dir_t *)pdir)->next;
}

static void mq_vfs_seekdir(void *ctx, DIR *pdir, long offset)
{
    (void)ctx;
    if (offset >= 0)
        ((mq_dir_t *)pdir)->next = (size_t)offset;
}

static int mq_vfs_closedir(void *ctx, DIR *pdir)
{
    (void)ctx;
    free(pdir);
    return 0;
}

static const esp_vfs_dir_ops_t mq_dir_ops = {
    .stat_p = mq_vfs_stat,
    .access_p = mq_vfs_access,
    .unlink_p = mq_vfs_unlink,
    .rename_p = mq_vfs_refuse_rename,
    .mkdir_p = mq_vfs_refuse_mkdir,
    .opendir_p = mq_vfs_opendir,
    .readdir_p = mq_vfs_readdir,
    .telldir_p = mq_vfs_telldir,
    .seekdir_p = mq_vfs_seekdir,
    .closedir_p = mq_vfs_closedir,
};

static const esp_vfs_fs_ops_t mq_ops = {
    .open_p = mq_vfs_open,
    .dir = &mq_dir_ops,
};

int ipc_mount_dir(void)
{
    return fs_mount_virtual(IPC_MQ_PATH, &mq_ops) == ESP_OK ? 0 : -1;
}
