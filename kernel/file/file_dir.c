// Directories as files: what a directory fd points to. It holds only the
// directory's absolute path; the *at calls join a name to it. Plain POSIX
// calls, so the host tests run it on the host's directories.
#include "file_own.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "path.h"

static ssize_t dir_read(file_t *f, void *buf, size_t len)
{
    (void)f, (void)buf, (void)len;
    return -EISDIR;
}

static ssize_t dir_write(file_t *f, const void *buf, size_t len)
{
    (void)f, (void)buf, (void)len;
    return -EBADF;   // a directory is never open for writing
}

static off_t dir_lseek(file_t *f, off_t offset, int whence)
{
    (void)f, (void)offset, (void)whence;
    return -ESPIPE;
}

static int dir_close(file_t *f)
{
    free(f->u.dir_path);
    return 0;
}

static int dir_stat(file_t *f, struct stat *st)
{
    // The VFS's mount points may not stat (see file_open_dir): still a
    // directory.
    if (stat(f->u.dir_path, st) < 0) {
        memset(st, 0, sizeof *st);
        st->st_mode = S_IFDIR | 0777;
    }
    return 0;
}

// A directory has nothing buffered (FAT writes its entries with the files).
static int no_flush(file_t *f)
{
    (void)f;
    return 0;
}

static const file_ops_t dir_ops = {
    .read = dir_read, .write = dir_write, .lseek = dir_lseek, .close = dir_close,
    .stat = dir_stat, .sync = no_flush,
};

int file_open_dir(const char *path, file_t **out)
{
    if (strlen(path) >= PATH_SIZE)
        return -ENAMETOOLONG;
    // opendir, not stat: the VFS's mount points (/sys, /sd) may not stat.
    DIR *dir = opendir(path);
    if (dir == NULL) {
        struct stat st;
        return stat(path, &st) == 0 ? -ENOTDIR : -ENOENT;
    }
    closedir(dir);
    size_t size = strlen(path) + 1;
    char *copy = malloc(size);
    if (copy != NULL)
        memcpy(copy, path, size);
    file_t *f = copy != NULL ? file_new(&dir_ops) : NULL;
    if (f == NULL) {
        free(copy);
        return -ENOMEM;
    }
    f->u.dir_path = copy;
    *out = f;
    return 0;
}

const char *file_dir_path(const file_t *f)
{
    return f->ops == &dir_ops ? f->u.dir_path : NULL;
}
