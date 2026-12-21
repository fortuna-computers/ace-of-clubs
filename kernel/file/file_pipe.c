// Pipes: two files, a read end and a write end, on one pipe_buf_t. The
// lock is held only to touch the buffer, never while waiting, so a process
// stopped by force is unlikely to leave it taken. Waits are 100 ms steps
// that ask the wait check (file_set_wait_check), like a terminal read.
// An end with O_NONBLOCK never waits: -EAGAIN instead (task 18.14.1).
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "pipe_buf.h"

#define PIPE_SIZE 4096                   // bytes the buffer holds
#define WAIT_STEP pdMS_TO_TICKS(100)

struct pipe {
    pipe_buf_t buf;
    SemaphoreHandle_t lock;
    // Given when something changes for the other side: data or the write
    // end closing (readable), room or the read end closing (writable). A
    // binary semaphore wakes one waiter; any others see the change at
    // their next step.
    SemaphoreHandle_t readable;
    SemaphoreHandle_t writable;
};

static void pipe_free(struct pipe *p)
{
    if (p->lock != NULL)
        vSemaphoreDelete(p->lock);
    if (p->readable != NULL)
        vSemaphoreDelete(p->readable);
    if (p->writable != NULL)
        vSemaphoreDelete(p->writable);
    heap_caps_free(p->buf.data);
    free(p);
}

static bool nonblocking(const file_t *f)
{
    return (__atomic_load_n(&f->u.pipe.flags, __ATOMIC_RELAXED) & O_NONBLOCK) != 0;
}

static ssize_t pipe_read(file_t *f, void *buf, size_t len)
{
    struct pipe *p = f->u.pipe.p;
    for (;;) {
        if (!file_wait_go_on())
            return 0;
        xSemaphoreTake(p->lock, portMAX_DELAY);
        ssize_t n = pipe_buf_read(&p->buf, buf, len);
        xSemaphoreGive(p->lock);
        if (n != -EAGAIN) {
            if (n > 0) {
                xSemaphoreGive(p->writable);
                file_poll_wake();
            }
            return n;
        }
        if (nonblocking(f))
            return -EAGAIN;
        xSemaphoreTake(p->readable, WAIT_STEP);
    }
}

static ssize_t pipe_write(file_t *f, const void *buf, size_t len)
{
    struct pipe *p = f->u.pipe.p;
    size_t done = 0;
    while (done < len) {
        if (!file_wait_go_on())
            return (ssize_t)len;   // dropped, as on a terminal
        xSemaphoreTake(p->lock, portMAX_DELAY);
        ssize_t n = pipe_buf_write(&p->buf, (const char *)buf + done, len - done);
        xSemaphoreGive(p->lock);
        if (n == -EPIPE)
            return done > 0 ? (ssize_t)done : -EPIPE;   // the next write gets -EPIPE
        if (n > 0) {
            done += (size_t)n;
            xSemaphoreGive(p->readable);
            file_poll_wake();
        } else if (nonblocking(f)) {
            return done > 0 ? (ssize_t)done : -EAGAIN;   // what fitted, as on Linux
        } else {
            xSemaphoreTake(p->writable, WAIT_STEP);
        }
    }
    return (ssize_t)done;
}

static ssize_t pipe_wrong_way(file_t *f, void *buf, size_t len)
{
    (void)f;
    (void)buf;
    (void)len;
    return -EBADF;
}

static ssize_t pipe_wrong_way_write(file_t *f, const void *buf, size_t len)
{
    (void)f;
    (void)buf;
    (void)len;
    return -EBADF;
}

static off_t pipe_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

// One end closes: wake the other side, so it sees end of file or a broken
// pipe. The second end to close frees the pipe; no one waits on it then,
// since a waiter holds its end open.
static int pipe_close_end(file_t *f, bool reader)
{
    struct pipe *p = f->u.pipe.p;
    xSemaphoreTake(p->lock, portMAX_DELAY);
    if (reader)
        p->buf.reader_open = false;
    else
        p->buf.writer_open = false;
    bool last = !p->buf.reader_open && !p->buf.writer_open;
    // Wake the other side before unlocking: once the lock is given, the
    // other end may close and free the pipe under us.
    if (!last) {
        xSemaphoreGive(p->readable);
        xSemaphoreGive(p->writable);
    }
    xSemaphoreGive(p->lock);
    if (last)
        pipe_free(p);
    else
        file_poll_wake();
    return 0;
}

static int pipe_close_read(file_t *f)
{
    return pipe_close_end(f, true);
}

static int pipe_close_write(file_t *f)
{
    return pipe_close_end(f, false);
}

// Size 0, as on Linux: what is buffered is not a file's length.
static int pipe_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFIFO | 0600;
    return 0;
}

static short pipe_poll_end(file_t *f, bool reader)
{
    struct pipe *p = f->u.pipe.p;
    xSemaphoreTake(p->lock, portMAX_DELAY);
    short ready = pipe_buf_poll(&p->buf, reader);
    xSemaphoreGive(p->lock);
    return ready;
}

static short pipe_poll_read(file_t *f)
{
    return pipe_poll_end(f, true);
}

static short pipe_poll_write(file_t *f)
{
    return pipe_poll_end(f, false);
}

static int pipe_flags_read(const file_t *f)
{
    return O_RDONLY | __atomic_load_n(&f->u.pipe.flags, __ATOMIC_RELAXED);
}

static int pipe_flags_write(const file_t *f)
{
    return O_WRONLY | __atomic_load_n(&f->u.pipe.flags, __ATOMIC_RELAXED);
}

static void pipe_set_nonblock(file_t *f, bool on)
{
    if (on)
        __atomic_or_fetch(&f->u.pipe.flags, O_NONBLOCK, __ATOMIC_RELAXED);
    else
        __atomic_and_fetch(&f->u.pipe.flags, ~O_NONBLOCK, __ATOMIC_RELAXED);
}

static const file_ops_t read_end_ops = {
    .read = pipe_read, .write = pipe_wrong_way_write, .lseek = pipe_lseek,
    .close = pipe_close_read, .stat = pipe_stat, .poll = pipe_poll_read,
    .flags = pipe_flags_read, .set_nonblock = pipe_set_nonblock, .tty = false,
};

static const file_ops_t write_end_ops = {
    .read = pipe_wrong_way, .write = pipe_write, .lseek = pipe_lseek,
    .close = pipe_close_write, .stat = pipe_stat, .poll = pipe_poll_write,
    .flags = pipe_flags_write, .set_nonblock = pipe_set_nonblock, .tty = false,
};

int file_open_pipe(file_t **read_end, file_t **write_end)
{
    struct pipe *p = calloc(1, sizeof *p);
    if (p == NULL)
        return -ENOMEM;
    // The buffer in PSRAM: internal RAM is scarce, and a pipe is not
    // speed-critical.
    char *data = heap_caps_malloc(PIPE_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    pipe_buf_init(&p->buf, data, PIPE_SIZE);
    p->lock = xSemaphoreCreateMutex();
    p->readable = xSemaphoreCreateBinary();
    p->writable = xSemaphoreCreateBinary();
    file_t *r = file_new(&read_end_ops);
    file_t *w = file_new(&write_end_ops);
    if (data == NULL || p->lock == NULL || p->readable == NULL || p->writable == NULL
        || r == NULL || w == NULL) {
        free(r);
        free(w);
        pipe_free(p);
        return -ENOMEM;
    }
    r->u.pipe.p = p;
    w->u.pipe.p = p;
    *read_end = r;
    *write_end = w;
    return 0;
}
