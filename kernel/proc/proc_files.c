// A process's files: its fd table on open files (file.h), its current
// directory, and the C library calls on them that programs get (open, read,
// chdir, remove...). Also gathers what an ending process left behind
// (proc_take_leftovers). stdio streams are in proc_stream.c.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "file.h"
#include "fs.h"
#include "path.h"
#include "proc_fd.h"
#include "proc_own.h"

static const char *TAG = "proc";

// Lock the table and find the calling process. NULL (unlocked, logged) for
// a kernel task: kernel code uses the C library's own calls, not these.
static proc_rec_t *lock_process(const char *call)
{
    proc_rec_t *rec = proc_lock_self();
    if (rec == NULL) {
        proc_unlock();
        ESP_LOGE(TAG, "a kernel task called a program's %s()", call);
    }
    return rec;
}

// Set errno from a -errno result and return -1, the C library's way.
static int fail(int err)
{
    errno = -err;
    return -1;
}

int proc_resolve(const char *path, char *out)
{
    if (path == NULL)
        return -EFAULT;
    if (path[0] == '\0')
        return -ENOENT;   // as on Unix; path_resolve would give the cwd
    proc_rec_t *rec = lock_process("path");
    if (rec == NULL)
        return -ESRCH;
    char cwd[PATH_SIZE];
    strcpy(cwd, rec->cwd);
    proc_unlock();
    return path_resolve(cwd, path, out, PATH_SIZE) ? 0 : -ENAMETOOLONG;
}

int proc_open_fd(const char *path, int flags, mode_t mode, file_t **file)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    return err == 0 ? proc_open_full(full, flags, mode, file) : err;
}

// A directory opens as a directory file (file_open_dir), for the *at
// calls; reading one gives EISDIR, as on Linux. Only for reading.
static int open_file(const char *full, int flags, mode_t mode, file_t **f)
{
    // No exec(): a spawned program gets only the fds it is given, so every
    // fd is close-on-exec already.
    flags &= ~O_CLOEXEC;
    bool read_only = (flags & O_ACCMODE) == O_RDONLY && !(flags & O_CREAT);
    if (flags & O_DIRECTORY)
        return read_only ? file_open_dir(full, f) : -EISDIR;
    int err = file_open_path(full, flags, mode, f);
    if (err != 0 && read_only && file_open_dir(full, f) == 0)
        return 0;
    return err;
}

// A file that open() creates with any execute bit in mode (after the 022
// umask) gets the execute bit (fs_chmod). Only a new file: whether it exists
// is checked first, and only when the bit would be set.
static bool creates_executable(const char *full, int flags, mode_t mode)
{
    struct stat st;
    return (flags & O_CREAT) && (mode & ~022 & 0111) && stat(full, &st) != 0 && errno == ENOENT;
}

int proc_open_full(const char *full, int flags, mode_t mode, file_t **file)
{
    file_t *f;
    bool exec = creates_executable(full, flags, mode);
    int err = open_file(full, flags, mode, &f);
    if (err != 0)
        return err;
    if (exec) {
        int chmod_err = fs_chmod(full, 0755);
        if (chmod_err != 0 && chmod_err != -ENOTSUP)
            ESP_LOGW(TAG, "open %s: execute bit not set: %s", full, strerror(-chmod_err));
    }

    proc_rec_t *rec = lock_process("open");
    int fd = rec != NULL ? proc_fd_add(rec->fds, f) : -ESRCH;
    if (rec != NULL)
        proc_unlock();
    if (fd < 0) {
        file_close(f);
        return fd;
    }
    *file = f;
    return fd;
}

file_t *proc_file_peek(int fd, const char *call, int *err)
{
    proc_rec_t *rec = lock_process(call);
    if (rec == NULL) {
        *err = -ESRCH;
        return NULL;
    }
    file_t *f = proc_fd_get(rec->fds, fd);
    proc_unlock();
    *err = f != NULL ? 0 : -EBADF;
    return f;
}

file_t *proc_file_at(int fd, const char *call, int *err, proc_use_t *use)
{
    use->file = NULL;
    proc_rec_t *rec = lock_process(call);
    if (rec == NULL) {
        *err = -ESRCH;
        return NULL;
    }
    file_t *f = proc_fd_get(rec->fds, fd);
    if (f != NULL) {
        *use = (proc_use_t){ file_ref(f), xTaskGetCurrentTaskHandle(), rec, rec->in_use };
        rec->in_use = use;
    }
    proc_unlock();
    *err = f != NULL ? 0 : -EBADF;
    return f;
}

void proc_use_release(proc_use_t *use)
{
    if (use->file == NULL)
        return;
    proc_lock_self();
    for (proc_use_t **p = &use->rec->in_use; *p != NULL; p = &(*p)->next) {
        if (*p == use) {
            *p = use->next;
            break;
        }
    }
    proc_unlock();
    file_close(use->file);
    use->file = NULL;
}

void proc_use_detach(proc_rec_t *rec, void *task, proc_use_drop_t *drop)
{
    proc_use_t **p = &rec->in_use;
    while (*p != NULL) {
        proc_use_t *u = *p;
        if (task != NULL && u->task != task) {
            p = &u->next;
            continue;
        }
        *p = u->next;
        if (drop->count < PROC_USE_MAX)
            drop->files[drop->count++] = u->file;
        else
            ESP_LOGW(TAG, "%d %s: too many references held by killed calls; one stays open",
                     rec->info.pid, rec->info.name);
        u->file = NULL;
    }
}

void proc_use_drop_close(const proc_use_drop_t *drop)
{
    for (size_t i = 0; i < drop->count; i++)
        file_close(drop->files[i]);
}

int proc_open(const char *path, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = (mode_t)va_arg(args, int);   // mode_t is promoted to int
        va_end(args);
    }
    file_t *f;
    int fd = proc_open_fd(path, flags, mode, &f);
    return fd >= 0 ? fd : fail(fd);
}

int proc_close(int fd)
{
    proc_rec_t *rec = lock_process("close");
    if (rec == NULL)
        return fail(-ESRCH);
    file_t *f = proc_fd_take(rec->fds, fd);
    proc_unlock();
    if (f == NULL)
        return fail(-EBADF);
    int err = file_close(f);
    return err == 0 ? 0 : fail(err);
}

ssize_t proc_read(int fd, void *buf, size_t len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "read", &err, &use);
    if (f == NULL)
        return fail(err);
    ssize_t n = file_read(f, buf, len);
    return n >= 0 ? n : fail((int)n);
}

ssize_t proc_write(int fd, const void *buf, size_t len)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "write", &err, &use);
    if (f == NULL)
        return fail(err);
    ssize_t n = file_write(f, buf, len);
    if (n == -EPIPE && file_sock(f) < 0)
        proc_pipe_broken();   // ends the process, unless it is exiting
    return n >= 0 ? n : fail((int)n);
}

off_t proc_lseek(int fd, off_t offset, int whence)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "lseek", &err, &use);
    if (f == NULL)
        return fail(err);
    off_t pos = file_lseek(f, offset, whence);
    return pos >= 0 ? pos : fail((int)pos);
}

// ESP-IDF's FAT leaves st_blocks 0, and du sums it: the size in 512-byte
// units, rounded up (not the clusters really used, which FatFs's stat does
// not give).
static void set_blocks(struct stat *st)
{
    if (st->st_blocks == 0 && st->st_size > 0)
        st->st_blocks = (st->st_size + 511) / 512;
}

int proc_fstat(int fd, struct stat *st)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "fstat", &err, &use);
    if (f == NULL)
        return fail(err);
    err = file_stat(f, st);
    if (err != 0)
        return fail(err);
    set_blocks(st);
    return 0;
}

int proc_ftruncate(int fd, off_t length)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "ftruncate", &err, &use);
    if (f == NULL)
        return fail(err);
    err = file_truncate(f, length);
    return err != 0 ? fail(err) : 0;
}

int proc_fsync(int fd)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "fsync", &err, &use);
    if (f == NULL)
        return fail(err);
    err = file_sync(f);
    return err != 0 ? fail(err) : 0;
}

int proc_isatty(int fd)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "isatty", &err, &use);
    if (f == NULL) {
        errno = -err;
        return 0;
    }
    if (!file_is_tty(f)) {
        errno = ENOTTY;
        return 0;
    }
    return 1;
}

int proc_fd_add_two(file_t *a, file_t *b, int fds[2], const char *call)
{
    proc_rec_t *rec = lock_process(call);
    int fd_a = rec != NULL ? proc_fd_add(rec->fds, a) : -ESRCH;
    int fd_b = fd_a >= 0 ? proc_fd_add(rec->fds, b) : fd_a;
    if (fd_a >= 0 && fd_b < 0)
        proc_fd_take(rec->fds, fd_a);
    if (rec != NULL)
        proc_unlock();
    if (fd_b < 0) {
        file_close(a);
        file_close(b);
        return fd_b;
    }
    fds[0] = fd_a;
    fds[1] = fd_b;
    return 0;
}

int proc_pipe(int fds[2])
{
    if (fds == NULL)
        return fail(-EFAULT);
    file_t *r, *w;
    int err = file_open_pipe(&r, &w);
    if (err == 0)
        err = proc_fd_add_two(r, w, fds, "pipe");
    return err != 0 ? fail(err) : 0;
}

// F_DUPFD's and dup's work: one more holder of fd's file, in the lowest
// free fd at or above min. Returns the new fd or -errno.
static int dup_from(int fd, int min, const char *call)
{
    proc_rec_t *rec = lock_process(call);
    if (rec == NULL)
        return -ESRCH;
    file_t *f = proc_fd_get(rec->fds, fd);
    int got = f == NULL ? -EBADF : proc_fd_add_from(rec->fds, f, min);
    if (got >= 0)
        file_ref(f);
    proc_unlock();
    return got;
}

int proc_dup(int fd)
{
    int got = dup_from(fd, 0, "dup");
    return got >= 0 ? got : fail(got);
}

// fd2 closes first if open; the process's streams on fd2 follow it to
// fd's file (proc_streams_follow), so dup2(s, 1) sends printf to s.
int proc_dup2(int fd, int fd2)
{
    proc_rec_t *rec = lock_process("dup2");
    if (rec == NULL)
        return fail(-ESRCH);
    file_t *f = proc_fd_get(rec->fds, fd);
    if (f == NULL || fd2 < 0 || fd2 >= PROC_FILES_MAX) {
        proc_unlock();
        return fail(-EBADF);
    }
    file_t *old = NULL, *released[PROC_FILES_MAX];
    size_t count = 0;
    if (fd2 != fd) {
        old = proc_fd_take(rec->fds, fd2);
        rec->fds[fd2] = file_ref(f);
        if (old != NULL)
            count = proc_streams_follow(rec, fd2, old, f, released);
    }
    proc_unlock();
    // Outside the lock: closing a file may wait on the SD card.
    for (size_t i = 0; i < count; i++)
        file_close(released[i]);
    if (old != NULL)
        file_close(old);   // its error is lost, as on Unix
    return fd2;
}

// F_DUPFD, F_GETFD/F_SETFD (FD_CLOEXEC accepted, not kept: there is no
// exec, and spawn passes only three fds), F_GETFL/F_SETFL (O_NONBLOCK, on
// queues, sockets, pipes and the other kinds with set_nonblock;
// file_set_nonblock). Others: EINVAL.
int proc_fcntl(int fd, int cmd, ...)
{
    va_list args;
    va_start(args, cmd);
    int arg = cmd == F_DUPFD || cmd == F_SETFD || cmd == F_SETFL ? va_arg(args, int) : 0;
    va_end(args);
    if (cmd == F_DUPFD) {
        int got = dup_from(fd, arg, "fcntl");
        return got >= 0 ? got : fail(got);
    }
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "fcntl", &err, &use);
    if (f == NULL)
        return fail(err);
    switch (cmd) {
    case F_GETFD:
    case F_SETFD:
        return 0;
    case F_GETFL:
        return file_flags(f);
    case F_SETFL:
        file_set_nonblock(f, (arg & O_NONBLOCK) != 0);
        return 0;
    default:
        return fail(-EINVAL);
    }
}

int proc_chdir(const char *path)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err != 0)
        return err;
    // opendir, not stat: the VFS's mount points (/sys, /sd) may not stat.
    DIR *dir = opendir(full);
    if (dir == NULL) {
        struct stat st;
        return stat(full, &st) == 0 ? -ENOTDIR : -ENOENT;
    }
    closedir(dir);

    proc_rec_t *rec = lock_process("chdir");
    if (rec == NULL)
        return -ESRCH;
    strcpy(rec->cwd, full);
    proc_unlock();
    return 0;
}

int proc_getcwd(char *buf, size_t size)
{
    proc_rec_t *rec = proc_lock_self();
    if (rec == NULL) {
        proc_unlock();
        return -ESRCH;
    }
    int err = 0;
    if (strlen(rec->cwd) + 1 > size)
        err = -ERANGE;
    else
        strcpy(buf, rec->cwd);
    proc_unlock();
    return err;
}

int proc_libc_chdir(const char *path)
{
    int err = proc_chdir(path);
    return err == 0 ? 0 : fail(err);
}

char *proc_libc_getcwd(char *buf, size_t size)
{
    if (buf == NULL) {   // glibc would allocate one; POSIX leaves it open
        errno = EINVAL;
        return NULL;
    }
    int err = proc_getcwd(buf, size);
    if (err != 0) {
        errno = -err;
        return NULL;
    }
    return buf;
}

int proc_remove(const char *path)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    return err == 0 ? remove(full) : fail(err);
}

// FatFs refuses to rename onto an existing name; POSIX rename() replaces
// it (a file by a file, an empty directory by a directory). So the target
// is removed first: not atomic, as FAT gives no way to be. A rename to the
// same file under another case is no clash for FatFs and never gets here.
static int replace_target(const char *from, const char *to)
{
    struct stat src, dst;
    int err = proc_stat_full(from, &src);
    if (err == 0)
        err = proc_stat_full(to, &dst);
    if (err != 0)
        return err;
    if (S_ISDIR(dst.st_mode) != S_ISDIR(src.st_mode))
        return S_ISDIR(dst.st_mode) ? -EISDIR : -ENOTDIR;
    if ((S_ISDIR(dst.st_mode) ? rmdir(to) : unlink(to)) != 0)
        return errno == EACCES && S_ISDIR(dst.st_mode) ? -ENOTEMPTY : -errno;
    return rename(from, to) == 0 ? 0 : -errno;
}

// A folder moved into itself would leave its tree unreachable, and FatFs does
// not check. Every volume rename works on is FAT, which ignores case, so the
// compare does too ("/sd/Photos" into "/sd/photos/x" is caught).
static bool into_itself(const char *from, const char *to)
{
    size_t len = strlen(from);
    struct stat st;
    return strncasecmp(to, from, len) == 0 && to[len] == '/'
        && proc_stat_full(from, &st) == 0 && S_ISDIR(st.st_mode);
}

int proc_rename(const char *from, const char *to)
{
    char full_from[PATH_SIZE], full_to[PATH_SIZE];
    int err = proc_resolve(from, full_from);
    if (err == 0)
        err = proc_resolve(to, full_to);
    if (err == 0 && into_itself(full_from, full_to))
        err = -EINVAL;
    if (err != 0)
        return fail(err);
    if (rename(full_from, full_to) == 0)
        return 0;
    if (errno != EEXIST)
        return -1;
    err = replace_target(full_from, full_to);
    return err == 0 ? 0 : fail(err);
}

// FNV-1a: a stable 32-bit number for a string.
static uint32_t hash(const char *s, size_t len)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

// FAT has no inode numbers, but tools that walk trees (rm -r, find, du)
// tell files apart by (st_dev, st_ino). So: st_dev from the mount point
// (the path's first part), st_ino from the whole path. Two paths hashing
// alike is possible but very unlikely.
static void set_identity(const char *full, struct stat *st)
{
    const char *end = strchr(full + 1, '/');
    size_t mount_len = end != NULL ? (size_t)(end - full) : strlen(full);
    st->st_dev = hash(full, mount_len);
    st->st_ino = hash(full, strlen(full));
    if (st->st_ino == 0)
        st->st_ino = 1;   // some tools take 0 as "no file"
}

int proc_stat_full(const char *full, struct stat *st)
{
    if (stat(full, st) != 0) {
        // The root and the mount points (/sys, /sd) may not stat; they are
        // directories when they open as one.
        int err = -errno;
        DIR *dir = opendir(full);
        if (dir == NULL)
            return err;
        closedir(dir);
        memset(st, 0, sizeof *st);
        st->st_mode = S_IFDIR | 0555;
    }
    mode_t mode;
    if (S_ISREG(st->st_mode) && fs_file_mode(full, &mode) == 0)
        st->st_mode = S_IFREG | mode;   // the VFS says 0777 for every FAT file
    set_identity(full, st);
    set_blocks(st);
    return 0;
}

int proc_stat(const char *path, struct stat *st)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err == 0)
        err = proc_stat_full(full, st);
    return err == 0 ? 0 : fail(err);
}

// The absolute path of an existing file, with . and .. folded by the path
// resolution (FAT has no symbolic links). resolved: a buffer of PATH_MAX
// bytes (kernel paths are shorter), or NULL for one from proc_malloc, which the caller frees.
char *proc_realpath(const char *path, char *resolved)
{
    char full[PATH_SIZE];
    struct stat st;
    int err = proc_resolve(path, full);
    if (err == 0)
        err = proc_stat_full(full, &st);
    if (err != 0) {
        errno = -err;
        return NULL;
    }
    if (resolved == NULL) {
        resolved = proc_malloc(strlen(full) + 1);
        if (resolved == NULL) {
            errno = ENOMEM;
            return NULL;
        }
    }
    strcpy(resolved, full);
    return resolved;
}

int proc_access_full(const char *full, int mode)
{
    if (mode & ~(R_OK | W_OK | X_OK))
        return -EINVAL;
    // Without X_OK the VFS's access() answers in one look-up of the name
    // (rm asks it for every file): EROFS on / and /sys, EACCES for FAT's
    // read-only attribute. The mount points have no entry: they go on below.
    if (!(mode & X_OK)) {
        if (access(full, mode & W_OK ? W_OK : F_OK) == 0)
            return 0;
        if (errno == EROFS || errno == EACCES)
            return -errno;
    }
    struct stat st;
    int err = proc_stat_full(full, &st);
    if (err != 0)
        return err;
    // Other answers to W_OK than EROFS and EACCES (a VFS without access)
    // pass.
    if ((mode & W_OK) && access(full, W_OK) != 0 && (errno == EROFS || errno == EACCES))
        return -errno;
    if ((mode & X_OK) && S_ISREG(st.st_mode) && !(st.st_mode & 0111))
        return -EACCES;
    return 0;
}

int proc_access(const char *path, int mode)
{
    char full[PATH_SIZE];
    int err = proc_resolve(path, full);
    if (err == 0)
        err = proc_access_full(full, mode);
    return err == 0 ? 0 : fail(err);
}

void proc_take_leftovers(proc_rec_t *rec, proc_leftovers_t *left, bool forced)
{
    *left = (proc_leftovers_t){ 0 };
    left->pid = rec->info.pid;
    // The kernel's own buffer in its memory (proc_netdb.c), not a leak.
    if (rec->netdb != NULL && mem_owns(&rec->mem, rec->netdb))
        mem_release(&rec->mem, rec->netdb);
    rec->netdb = NULL;
    left->bytes = rec->mem.used[MEM_PSRAM] + rec->mem.used[MEM_FAST];
    left->blocks = mem_free_all(&rec->mem);
    size_t open_files = 0;   // beyond stdin, stdout and stderr
    for (int fd = 0; fd < PROC_FILES_MAX; fd++) {
        file_t *f = proc_fd_take(rec->fds, fd);
        if (f == NULL)
            continue;
        left->files[left->file_count++] = f;
        if (fd > 2)
            open_files++;
    }
    proc_take_streams(rec, left, forced);
    if (left->blocks > 0 || open_files > 0)
        ESP_LOGI(TAG, "%d %s left %zu blocks (%zu bytes) and %zu open files; freed and closed",
                 rec->info.pid, rec->info.name, left->blocks, left->bytes, open_files);
}

void proc_close_leftovers(const proc_leftovers_t *left)
{
    if (left->pid > 0)
        synth_release_owner(left->pid);   // its notes fade out on their own
    // Streams first: closing one writes what its buffer holds to its file.
    proc_close_streams(left);
    proc_use_drop_close(&left->uses);
    for (size_t i = 0; i < left->file_count; i++) {
        int err = file_close(left->files[i]);
        if (err != 0)
            ESP_LOGW(TAG, "closing a file a process left open: %s", strerror(-err));
    }
}
