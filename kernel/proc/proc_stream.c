// A process's stdio streams, on its fds: stdin, stdout and stderr on fds 0,
// 1 and 2, and the fopen() family. Each stream is a funopen() FILE whose
// cookie holds its own holder of the fd's file, so the stream works the
// same however the file was opened. The process's streams are kept in its
// record, for fileno() and so the kernel closes what it leaves open.
#include <errno.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "file.h"
#include "proc_fd.h"
#include "proc_own.h"

static const char *TAG = "proc";

struct proc_stream {
    FILE *f;
    file_t *file;   // the stream's own holder of its fd's file
    int fd;         // the fd it was opened on, for fileno()
    bool append;    // every write goes to the end (mode "a")
    bool std;       // stdin, stdout or stderr
    volatile bool connected;   // false: cut off its file (proc_take_streams)
};

static int stream_read(void *cookie, char *buf, int len)
{
    proc_stream_t *s = cookie;
    if (!s->connected)
        return 0;
    // A prompt written without a newline shows before the program waits
    // for its answer. (newlib does this only for line-buffered input, and
    // then flushes every process's streams.)
    if (file_is_tty(s->file))
        fflush(stdout);
    ssize_t n = file_read(s->file, buf, (size_t)len);
    if (n < 0) {
        errno = (int)-n;
        return -1;
    }
    return (int)n;
}

static int stream_write(void *cookie, const char *buf, int len)
{
    proc_stream_t *s = cookie;
    if (!s->connected)
        return len;
    if (s->append)
        file_lseek(s->file, 0, SEEK_END);   // a terminal can't; it needn't
    ssize_t n = file_write(s->file, buf, (size_t)len);
    if (n == -EPIPE && file_sock(s->file) < 0)   // sockets: no SIGPIPE (sys/socket.h)
        proc_pipe_broken();   // ends the process, unless it is exiting
    if (n < 0) {
        errno = (int)-n;
        return -1;
    }
    return (int)n;
}

static fpos_t stream_seek(void *cookie, fpos_t offset, int whence)
{
    proc_stream_t *s = cookie;
    off_t pos = file_lseek(s->file, offset, whence);
    if (pos < 0) {
        errno = (int)-pos;
        return -1;
    }
    return pos;
}

static int stream_close(void *cookie)
{
    proc_stream_t *s = cookie;
    // No file: freopen failed to open the new one.
    int err = s->file != NULL ? file_close(s->file) : 0;
    free(s);
    if (err != 0) {
        errno = -err;
        return -1;
    }
    return 0;
}

// A new stream on fd, taking over the holder file. NULL when memory runs
// out; the caller then still has file.
static proc_stream_t *stream_new(file_t *file, int fd, bool append, bool std)
{
    proc_stream_t *s = calloc(1, sizeof *s);
    if (s == NULL)
        return NULL;
    *s = (proc_stream_t){ .file = file, .fd = fd, .append = append, .std = std,
                          .connected = true };
    s->f = funopen(s, stream_read, stream_write, stream_seek, stream_close);
    if (s->f == NULL) {
        free(s);
        return NULL;
    }
    // stdio keeps its own lock on the stream (newlib's default), since the
    // process's threads share it. proc_close_streams turns it off.
    // funopen streams are not terminals to stdio, so it would buffer them
    // fully.
    if (file_is_tty(file))
        setvbuf(s->f, NULL, _IOLBF, BUFSIZ);
    return s;
}

// The calling process's stream for f, or NULL. Called with the lock held.
static proc_stream_t *find(proc_rec_t *rec, FILE *f)
{
    for (size_t i = 0; rec != NULL && i < PROC_FILES_MAX; i++)
        if (rec->streams[i] != NULL && rec->streams[i]->f == f)
            return rec->streams[i];
    return NULL;
}

// A new stream on the calling process's fd, kept in its record. Returns
// its FILE, or NULL with errno set.
static FILE *open_on_fd(int fd, file_t *file, bool append)
{
    proc_stream_t *s = stream_new(file_ref(file), fd, append, false);
    if (s == NULL) {
        file_close(file);
        errno = ENOMEM;
        return NULL;
    }
    proc_rec_t *rec = proc_lock_self();
    size_t slot = 0;
    while (rec != NULL && slot < PROC_FILES_MAX && rec->streams[slot] != NULL)
        slot++;
    bool kept = rec != NULL && slot < PROC_FILES_MAX;
    if (kept)
        rec->streams[slot] = s;
    proc_unlock();
    if (!kept) {
        fclose(s->f);
        errno = rec != NULL ? EMFILE : ESRCH;
        return NULL;
    }
    return s->f;
}

static bool is_append(const char *mode)
{
    return mode[0] == 'a';
}

FILE *proc_fopen(const char *path, const char *mode)
{
    int flags;
    if (!proc_fd_mode_flags(mode, &flags)) {
        errno = EINVAL;
        return NULL;
    }
    file_t *file;
    int fd = proc_open_fd(path, flags, 0666, &file);
    if (fd < 0) {
        errno = -fd;
        return NULL;
    }
    FILE *f = open_on_fd(fd, file, is_append(mode));
    if (f == NULL) {
        int err = errno;
        proc_close(fd);
        errno = err;
    }
    return f;
}

FILE *proc_fdopen(int fd, const char *mode)
{
    // The mode is not checked against how fd was opened: the file itself
    // refuses a read or write it does not allow (EBADF).
    int flags, err;
    if (!proc_fd_mode_flags(mode, &flags)) {
        errno = EINVAL;
        return NULL;
    }
    file_t *file = proc_file_peek(fd, "fdopen", &err);   // the stream is tied to the fd
    if (file == NULL) {
        errno = -err;
        return NULL;
    }
    return open_on_fd(fd, file, is_append(mode));
}

// A stream on a new fd holding file (the caller's holder passes to the fd),
// or NULL with errno set (file closed).
static FILE *open_on_new_fd(file_t *file)
{
    proc_rec_t *rec = proc_lock_self();
    int fd = rec != NULL ? proc_fd_add(rec->fds, file) : -ESRCH;
    proc_unlock();
    if (fd < 0) {
        file_close(file);
        errno = -fd;
        return NULL;
    }
    FILE *f = open_on_fd(fd, file, false);
    if (f == NULL) {
        int err = errno;
        proc_close(fd);
        errno = err;
    }
    return f;
}

// Only for reading ("r", "rb"): what grep and sed use it for. The stream
// reads a copy of buf (file_open_mem) through an fd of its own, so it is
// closed with the process like any other.
FILE *proc_fmemopen(void *buf, size_t size, const char *mode)
{
    if (buf == NULL || mode == NULL || (strcmp(mode, "r") != 0 && strcmp(mode, "rb") != 0)) {
        errno = EINVAL;
        return NULL;
    }
    file_t *file;
    int err = file_open_mem(buf, size, &file);
    if (err != 0) {
        errno = -err;
        return NULL;
    }
    return open_on_new_fd(file);
}

// No /tmp: the file lives in memory (file_open_tmp, at most FILE_TMP_MAX
// bytes), which is all tmpfile promises: a nameless file, gone when closed.
FILE *proc_tmpfile(void)
{
    file_t *file;
    int err = file_open_tmp(&file);
    if (err != 0) {
        errno = -err;
        return NULL;
    }
    return open_on_new_fd(file);
}

int proc_fclose(FILE *f)
{
    proc_rec_t *rec = proc_lock_self();
    proc_stream_t *s = find(rec, f);
    file_t *fd_file = NULL;
    if (s != NULL) {
        for (size_t i = 0; i < PROC_FILES_MAX; i++)
            if (rec->streams[i] == s)
                rec->streams[i] = NULL;
        // Its fd too, unless it was closed (and maybe reused) meanwhile.
        if (proc_fd_get(rec->fds, s->fd) == s->file)
            fd_file = proc_fd_take(rec->fds, s->fd);
    }
    proc_unlock();

    // Not one of its streams: closed all the same.
    int result = fclose(f);   // writes its buffer; frees s
    if (fd_file != NULL) {
        int err = file_close(fd_file);
        if (err != 0 && result == 0) {
            errno = -err;
            result = EOF;
        }
    }
    return result;
}

int proc_fileno(FILE *f)
{
    proc_rec_t *rec = proc_lock_self();
    proc_stream_t *s = find(rec, f);
    int fd = s != NULL ? s->fd : -1;
    proc_unlock();
    if (fd < 0)
        errno = EBADF;
    return fd;
}

size_t proc_streams_follow(proc_rec_t *rec, int fd, file_t *old, file_t *now,
                           file_t *released[PROC_FILES_MAX])
{
    size_t count = 0;
    for (size_t i = 0; i < PROC_FILES_MAX; i++) {
        proc_stream_t *s = rec->streams[i];
        if (s == NULL || s->fd != fd || s->file != old)
            continue;
        released[count++] = s->file;
        s->file = file_ref(now);
    }
    return count;
}

// Point f's stream at a new file, keeping the FILE (programs hold on to
// stdout and the like). On failure f is closed, as the C standard says.
FILE *proc_freopen(const char *path, const char *mode, FILE *f)
{
    proc_rec_t *rec = proc_lock_self();
    proc_stream_t *s = find(rec, f);
    proc_unlock();
    if (s == NULL) {
        errno = EBADF;
        return NULL;
    }
    int flags;
    // path NULL (change only the mode) is not supported: the stream does
    // not know its file's path.
    if (path == NULL || !proc_fd_mode_flags(mode, &flags)) {
        proc_fclose(f);
        errno = EINVAL;
        return NULL;
    }
    fflush(f);
    // Held while the stream has no file, so another thread's printf waits.
    flockfile(f);
    // The old file is let go of first: FatFs refuses to open a file for
    // writing while it is open elsewhere, and the old fd's number is then
    // free for the new file when it is the lowest (freopen(..., stdout)
    // keeps fd 1), as on Unix. Meanwhile the stream has no file.
    rec = proc_lock_self();
    file_t *old_fd_file = proc_fd_get(rec->fds, s->fd) == s->file
                          ? proc_fd_take(rec->fds, s->fd) : NULL;
    file_t *old_file = s->file;
    s->file = NULL;
    proc_unlock();
    file_close(old_file);
    if (old_fd_file != NULL)
        file_close(old_fd_file);

    file_t *file;
    int fd = proc_open_fd(path, flags, 0666, &file);
    if (fd < 0) {
        funlockfile(f);
        proc_fclose(f);
        errno = -fd;
        return NULL;
    }
    s->file = file_ref(file);
    s->fd = fd;
    s->append = is_append(mode);

    // Drop what was read ahead from the old file and start at the top.
    if (file_is_tty(file))
        __fpurge(f);
    else
        fseek(f, 0, SEEK_SET);
    clearerr(f);
    funlockfile(f);
    return f;
}

bool proc_stdio_open(proc_rec_t *rec, file_t *files[3])
{
    for (int fd = 0; fd < 3; fd++) {
        rec->fds[fd] = files[fd];
        rec->streams[fd] = stream_new(file_ref(files[fd]), fd, false, true);
        if (rec->streams[fd] == NULL) {
            file_close(files[fd]);   // the holder stream_new did not take over
            for (int i = 0; i < 3; i++) {
                if (i < fd)
                    fclose(rec->streams[i]->f);
                file_close(files[i]);   // the fd's holder (or, past fd, the one given)
                rec->streams[i] = NULL;
                rec->fds[i] = NULL;
            }
            return false;
        }
    }
    setvbuf(rec->streams[2]->f, NULL, _IONBF, 0);
    return true;
}

void proc_stdio_use(proc_rec_t *rec)
{
    stdin = rec->streams[0]->f;
    stdout = rec->streams[1]->f;
    stderr = rec->streams[2]->f;
}

void proc_take_streams(proc_rec_t *rec, proc_leftovers_t *left, bool forced)
{
    for (size_t i = 0; i < PROC_FILES_MAX; i++) {
        proc_stream_t *s = rec->streams[i];
        rec->streams[i] = NULL;
        if (s == NULL)
            continue;
        if (forced && s->std)
            s->connected = false;   // closed, but its output dropped
        left->streams[left->stream_count++] = s;
    }
}

// A process that ends inside a stream call (a broken pipe or a kill found
// while fflush writes) ends holding that stream's lock, and fclose deletes
// the lock, which must not be held then (ESP-IDF asserts). The ending task
// gives back what it holds; true if no one holds the lock after that.
static bool give_back_lock(FILE *f)
{
    SemaphoreHandle_t lock = (SemaphoreHandle_t)f->_lock;
    if (lock == NULL)
        return true;
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    while (xSemaphoreGetMutexHolder(lock) == self)
        xSemaphoreGiveRecursive(lock);
    return xSemaphoreGetMutexHolder(lock) == NULL;
}

void proc_release_stream_locks(proc_rec_t *rec)
{
    for (size_t i = 0; i < PROC_FILES_MAX; i++) {
        proc_stream_t *s = rec->streams[i];
        if (s != NULL)
            give_back_lock(s->f);
    }
}

void proc_close_streams(const proc_leftovers_t *left)
{
    for (size_t i = 0; i < left->stream_count; i++) {
        // Flushed first for the reason it fails: newlib's funopen close
        // clears errno.
        FILE *f = left->streams[i]->f;
        // Its threads are gone; one stopped by force may have died holding
        // the lock. Then the stream is left unclosed (its FILE leaks)
        // rather than deleting a held lock.
        if (!give_back_lock(f)) {
            ESP_LOGW(TAG, "a stream's lock is held by a stopped thread; left open");
            continue;
        }
        __fsetlocking(f, FSETLOCKING_BYCALLER);
        int err = fflush(f) != 0 ? errno : 0;
        if (fclose(f) != 0 && err == 0)
            err = EIO;
        if (err != 0 && err != EPIPE)   // EPIPE: proc_pipe_broken logged it
            ESP_LOGW(TAG, "closing a stream a process left open: %s", strerror(err));
    }
}
