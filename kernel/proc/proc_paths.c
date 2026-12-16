// Calls on paths for programs: changing the tree (mkdir, rmdir, unlink,
// creat), the *at family on directory fds (openat, fstatat...), and the
// Unix metadata FAT has no room for (owners, links, devices), and the two
// mode bits it keeps (chmod: execute and write).
//
// A directory fd (file_open_dir) holds its absolute path, so each *at call
// joins its name to that path and does what the plain call does.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "file.h"
#include "fs.h"
#include "path.h"
#include "proc_own.h"

// The utimensat() markers, as on Linux; newlib does not define them for
// this chip. Programs get the same values (programs/sbase-port/ace_compat.h).
#ifndef UTIME_NOW
#define UTIME_NOW  ((1l << 30) - 1l)
#endif
#ifndef UTIME_OMIT
#define UTIME_OMIT ((1l << 30) - 2l)
#endif

static int fail(int err)
{
    errno = -err;
    return -1;
}

// Resolve path against the directory at dirfd (AT_FDCWD: the current
// directory) into out (PATH_SIZE bytes). 0 or -errno.
static int resolve_at(int dirfd, const char *path, char *out)
{
    if (dirfd == AT_FDCWD || (path != NULL && path[0] == '/'))
        return proc_resolve(path, out);
    if (path == NULL)
        return -EFAULT;
    if (path[0] == '\0')
        return -ENOENT;
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(dirfd, "*at", &err, &use);
    if (f == NULL)
        return err;
    const char *dir = file_dir_path(f);
    if (dir == NULL)
        return -ENOTDIR;
    return path_resolve(dir, path, out, PATH_SIZE) ? 0 : -ENAMETOOLONG;
}

static bool is_empty_dir(const char *full)
{
    DIR *dir = opendir(full);
    if (dir == NULL)
        return false;
    bool empty = readdir(dir) == NULL;
    closedir(dir);
    return empty;
}

// FatFs removes files and empty directories with the same call, so check
// the kind first: unlink() must not remove a directory, nor rmdir() a file.
static int remove_full(const char *full, bool dir)
{
    // Only the kind is needed: the VFS's stat, without the mode bits'
    // second look-up (proc_stat_full), unless it fails (mount points).
    struct stat st;
    int err = stat(full, &st) == 0 ? 0 : proc_stat_full(full, &st);
    if (err != 0)
        return err;
    if (dir && !S_ISDIR(st.st_mode))
        return -ENOTDIR;
    if (!dir && S_ISDIR(st.st_mode))
        return -EISDIR;
    if ((dir ? rmdir(full) : unlink(full)) == 0)
        return 0;
    err = -errno;
    // FatFs refuses a full directory with "denied"; say why.
    if (dir && err == -EACCES && !is_empty_dir(full))
        return -ENOTEMPTY;
    return err;
}

int proc_unlinkat(int dirfd, const char *path, int flags)
{
    if (flags & ~AT_REMOVEDIR)
        return fail(-EINVAL);
    char full[PATH_SIZE];
    int err = resolve_at(dirfd, path, full);
    if (err == 0)
        err = remove_full(full, flags & AT_REMOVEDIR);
    return err == 0 ? 0 : fail(err);
}

int proc_unlink(const char *path)
{
    return proc_unlinkat(AT_FDCWD, path, 0);
}

int proc_rmdir(const char *path)
{
    return proc_unlinkat(AT_FDCWD, path, AT_REMOVEDIR);
}

int proc_mkdir(const char *path, mode_t mode)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err != 0)
        return fail(err);
    // A mount point ("/sd") or "/" is no directory to its file system,
    // which answers EINVAL or EROFS; anything that exists is EEXIST, as on
    // Unix (so `mkdir -p /sd/a` works).
    struct stat st;
    if (proc_stat_full(full, &st) == 0)
        return fail(-EEXIST);
    return mkdir(full, mode) == 0 ? 0 : -1;   // errno from the file system
}

int proc_openat(int dirfd, const char *path, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = (mode_t)va_arg(args, int);   // mode_t is promoted to int
        va_end(args);
    }
    char full[PATH_SIZE];
    int err = resolve_at(dirfd, path, full);
    if (err != 0)
        return fail(err);
    file_t *f;
    int fd = proc_open_full(full, flags, mode, &f);
    return fd >= 0 ? fd : fail(fd);
}

int proc_creat(const char *path, mode_t mode)
{
    return proc_open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

// FAT has no links, so AT_SYMLINK_NOFOLLOW changes nothing.
int proc_fstatat(int dirfd, const char *path, struct stat *st, int flags)
{
    if (flags & ~AT_SYMLINK_NOFOLLOW)
        return fail(-EINVAL);
    char full[PATH_SIZE];
    int err = resolve_at(dirfd, path, full);
    if (err == 0)
        err = proc_stat_full(full, st);
    return err == 0 ? 0 : fail(err);
}

// One user, so AT_EACCESS changes nothing.
int proc_faccessat(int dirfd, const char *path, int mode, int flags)
{
    if (flags & ~(AT_EACCESS | AT_SYMLINK_NOFOLLOW))
        return fail(-EINVAL);
    char full[PATH_SIZE];
    int err = resolve_at(dirfd, path, full);
    if (err == 0)
        err = proc_access_full(full, mode);
    return err == 0 ? 0 : fail(err);
}

// FAT keeps one time per file, the modification time: times[1] sets it,
// times[0] (access) is ignored. NULL times or UTIME_NOW mean now.
int proc_utimensat(int dirfd, const char *path, const struct timespec times[2], int flags)
{
    if (flags & ~AT_SYMLINK_NOFOLLOW)
        return fail(-EINVAL);
    char full[PATH_SIZE];
    int err = resolve_at(dirfd, path, full);
    if (err != 0)
        return fail(err);
    struct stat st;
    err = proc_stat_full(full, &st);
    if (err != 0)
        return fail(err);
    if (times != NULL && times[1].tv_nsec == UTIME_OMIT)
        return 0;
    time_t when = times == NULL || times[1].tv_nsec == UTIME_NOW ? time(NULL) : times[1].tv_sec;
    struct utimbuf ub = { .actime = when, .modtime = when };
    return utime(full, &ub) == 0 ? 0 : -1;   // errno from the file system
}

// One user: the mask is always the usual 022 (open() applies it to the
// create mode's execute bit) and changes nothing.
mode_t proc_umask(mode_t mask)
{
    (void)mask;
    return 022;
}

// One user: changing the owner succeeds and does nothing (like Linux's
// vfat with the "quiet" option), so cp -p and mv across volumes work. The
// file must exist.
static int exists(const char *path)
{
    struct stat st;
    return proc_stat(path, &st);
}

// A mode keeps only two bits: executable (any of 0111) and writable (any of
// 0222), FAT's System and read-only attributes (fs_chmod). Where there are
// none to keep (the root, /mq), it succeeds and does nothing.
static int chmod_full(const char *full, mode_t mode)
{
    struct stat st;
    int err = proc_stat_full(full, &st);
    if (err != 0)
        return err;
    err = fs_chmod(full, mode);
    return err == -ENOTSUP ? 0 : err;
}

int proc_chmod(const char *path, mode_t mode)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err == 0)
        err = chmod_full(full, mode);
    return err == 0 ? 0 : fail(err);
}

// FAT has no links, so AT_SYMLINK_NOFOLLOW changes nothing.
int proc_fchmodat(int dirfd, const char *path, mode_t mode, int flags)
{
    if (flags & ~AT_SYMLINK_NOFOLLOW)
        return fail(-EINVAL);
    char full[PATH_SIZE];
    int err = resolve_at(dirfd, path, full);
    if (err == 0)
        err = chmod_full(full, mode);
    return err == 0 ? 0 : fail(err);
}

int proc_chown(const char *path, uid_t uid, gid_t gid)
{
    (void)uid, (void)gid;
    return exists(path);
}

int proc_lchown(const char *path, uid_t uid, gid_t gid)
{
    (void)uid, (void)gid;
    return exists(path);
}

// No links or device files on FAT.
int proc_symlink(const char *target, const char *path)
{
    (void)target, (void)path;
    return fail(-EPERM);
}

int proc_mknod(const char *path, mode_t mode, dev_t dev)
{
    (void)path, (void)mode, (void)dev;
    return fail(-EPERM);
}
