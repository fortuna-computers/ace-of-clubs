// Files on ESP-IDF's VFS: a file_t holds one fd of the VFS's global table.
// Plain POSIX calls, so the host tests run it on the host's files.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

static ssize_t vfs_read(file_t *f, void *buf, size_t len)
{
    ssize_t n = read(f->u.fd, buf, len);
    return n < 0 ? -errno : n;
}

static ssize_t vfs_write(file_t *f, const void *buf, size_t len)
{
    ssize_t n = write(f->u.fd, buf, len);
    return n < 0 ? -errno : n;
}

static off_t vfs_lseek(file_t *f, off_t offset, int whence)
{
    off_t pos = lseek(f->u.fd, offset, whence);
    return pos < 0 ? -errno : pos;
}

static int vfs_close(file_t *f)
{
    return close(f->u.fd) < 0 ? -errno : 0;
}

static int vfs_stat(file_t *f, struct stat *st)
{
    return fstat(f->u.fd, st) < 0 ? -errno : 0;
}

static int vfs_truncate(file_t *f, off_t length)
{
    return ftruncate(f->u.fd, length) < 0 ? -errno : 0;
}

static const file_ops_t vfs_ops = {
    .read = vfs_read, .write = vfs_write, .lseek = vfs_lseek, .close = vfs_close,
    .stat = vfs_stat, .truncate = vfs_truncate,
};

int file_open_path(const char *path, int flags, mode_t mode, file_t **out)
{
    int fd = open(path, flags, mode);
    if (fd < 0)
        return -errno;
    file_t *f = file_new(&vfs_ops);
    if (f == NULL) {
        close(fd);
        return -ENOMEM;
    }
    f->u.fd = fd;
    *out = f;
    return 0;
}
