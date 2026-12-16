// Directory reading for programs: opendir/readdir/closedir, plus the calls
// ls needs around them (lstat, readlink, user and group names), and
// fdopendir on a directory fd (proc_paths.c).
//
// A DIR is a block of the program's own tracked memory holding the whole
// listing, read at opendir(). A program that ends without closedir() loses
// nothing: the kernel frees every tracked block (proc_mem.c). The cost is
// that a directory is a snapshot, which is all readdir() promises anyway.
#include <dirent.h>
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stdint.h>
#include <string.h>

#include "file.h"
#include "path.h"
#include "proc_own.h"

typedef struct {
    DIR header;            // newlib's DIR, so the cast to DIR * is honest
    uint32_t magic;        // tells a closed or foreign pointer from a DIR
    char *names;           // entries, each one type byte then the name and a '\0'
    size_t used, size;     // of names
    size_t next;           // offset of the next entry to return
    int fd;                // the fd fdopendir took over, closed with the DIR; -1
    struct dirent entry;   // what readdir() returns
} proc_dir_t;

#define DIR_MAGIC 0x44495221u   // "DIR!"

static int add_entry(proc_dir_t *d, uint8_t type, const char *name)
{
    size_t need = 1 + strlen(name) + 1;
    if (d->used + need > d->size) {
        size_t size = d->size == 0 ? 512 : d->size * 2;
        while (size < d->used + need)
            size *= 2;
        char *names = proc_realloc(d->names, size);
        if (names == NULL)
            return -ENOMEM;
        d->names = names;
        d->size = size;
    }
    d->names[d->used] = (char)type;
    memcpy(d->names + d->used + 1, name, need - 1);
    d->used += need;
    return 0;
}

static DIR *open_listing(const char *full, int fd)
{
    DIR *real = opendir(full);
    if (real == NULL)
        return NULL;   // errno from the file system
    proc_dir_t *d = proc_calloc(1, sizeof *d);
    int err = d == NULL ? -ENOMEM : 0;
    struct dirent *e;
    while (err == 0 && (e = readdir(real)) != NULL)
        err = add_entry(d, e->d_type, e->d_name);
    closedir(real);
    if (err != 0) {
        if (d != NULL) {
            proc_free(d->names);
            proc_free(d);
        }
        errno = -err;
        return NULL;
    }
    d->magic = DIR_MAGIC;
    d->fd = fd;
    return &d->header;
}

DIR *proc_opendir(const char *path)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err != 0) {
        errno = -err;
        return NULL;
    }
    return open_listing(full, -1);
}

DIR *proc_fdopendir(int fd)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "fdopendir", &err, &use);
    const char *dir = f != NULL ? file_dir_path(f) : NULL;
    if (dir == NULL) {
        errno = f == NULL ? -err : ENOTDIR;
        return NULL;
    }
    return open_listing(dir, fd);
}

struct dirent *proc_readdir(DIR *dir)
{
    proc_dir_t *d = (proc_dir_t *)dir;
    if (d == NULL || d->magic != DIR_MAGIC) {
        errno = EBADF;
        return NULL;
    }
    if (d->next >= d->used)
        return NULL;   // end of the directory: errno untouched
    const char *rec = d->names + d->next;
    d->entry.d_type = (uint8_t)rec[0];
    d->entry.d_ino = 0;
    strlcpy(d->entry.d_name, rec + 1, sizeof d->entry.d_name);
    d->next += 1 + strlen(rec + 1) + 1;
    return &d->entry;
}

int proc_closedir(DIR *dir)
{
    proc_dir_t *d = (proc_dir_t *)dir;
    if (d == NULL || d->magic != DIR_MAGIC) {
        errno = EBADF;
        return -1;
    }
    d->magic = 0;
    int fd = d->fd;
    proc_free(d->names);
    proc_free(d);
    return fd >= 0 ? proc_close(fd) : 0;
}

// FAT has no links.
int proc_lstat(const char *path, struct stat *st)
{
    return proc_stat(path, st);
}

ssize_t proc_readlink(const char *path, char *buf, size_t size)
{
    (void)buf;
    (void)size;
    struct stat st;
    if (proc_stat(path, &st) != 0)
        return -1;
    errno = EINVAL;   // it exists, and is not a link
    return -1;
}

// One user and one group, with no names: ls prints the numbers.
struct passwd *proc_getpwuid(uid_t uid)
{
    (void)uid;
    return NULL;
}

struct group *proc_getgrgid(gid_t gid)
{
    (void)gid;
    return NULL;
}

struct passwd *proc_getpwnam(const char *name)
{
    (void)name;
    return NULL;
}

struct group *proc_getgrnam(const char *name)
{
    (void)name;
    return NULL;
}
