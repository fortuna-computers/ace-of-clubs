// Graphics card files: an fd from ace_gpu_open. The gfx module moves the
// bytes; the file adds the events role, O_NONBLOCK and waits in 100 ms
// steps that ask the wait check (file_set_wait_check), like a pipe's.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>

#include "freertos/FreeRTOS.h"
#include "gfx.h"

#define WAIT_STEP pdMS_TO_TICKS(100)

static ssize_t gfx_file_read(file_t *f, void *buf, size_t len)
{
    if (!f->u.gfx.events)
        return -EBADF;
    bool nonblock = (file_flags(f) & O_NONBLOCK) != 0;
    for (;;) {
        if (!file_wait_go_on())
            return -EINTR;
        ssize_t n = gfx_read(buf, len, nonblock ? 0 : WAIT_STEP);
        if (n != -EAGAIN || nonblock)
            return n;
    }
}

static ssize_t gfx_file_write(file_t *f, const void *buf, size_t len)
{
    (void)f;
    return gfx_write(buf, len);
}

static off_t gfx_file_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

static int gfx_file_close(file_t *f)
{
    gfx_close(f->u.gfx.events);
    return 0;
}

static int gfx_file_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFCHR | 0666;
    st->st_nlink = 1;
    return 0;
}

// POLLOUT always (a write waits for the card itself); POLLIN on the events
// fd with an event waiting.
static short gfx_file_poll(file_t *f)
{
    short ready = POLLOUT;
    if (f->u.gfx.events && gfx_readable())
        ready |= POLLIN;
    return ready;
}

static int gfx_file_flags(const file_t *f)
{
    int nonblock = __atomic_load_n(&f->u.gfx.flags, __ATOMIC_RELAXED) & O_NONBLOCK;
    return (f->u.gfx.events ? O_RDWR : O_WRONLY) | nonblock;
}

static void gfx_file_set_nonblock(file_t *f, bool on)
{
    if (on)
        __atomic_or_fetch(&f->u.gfx.flags, O_NONBLOCK, __ATOMIC_RELAXED);
    else
        __atomic_and_fetch(&f->u.gfx.flags, ~O_NONBLOCK, __ATOMIC_RELAXED);
}

static const file_ops_t gfx_ops = {
    .read = gfx_file_read, .write = gfx_file_write, .lseek = gfx_file_lseek,
    .close = gfx_file_close, .stat = gfx_file_stat, .poll = gfx_file_poll,
    .flags = gfx_file_flags, .set_nonblock = gfx_file_set_nonblock, .tty = false,
};

int file_open_gfx(bool events, file_t **out)
{
    int err = gfx_open(events);
    if (err != 0)
        return err;
    file_t *f = file_new(&gfx_ops);
    if (f == NULL) {
        gfx_close(events);
        return -ENOMEM;
    }
    f->u.gfx.events = events;
    f->u.gfx.flags = 0;
    *out = f;
    return 0;
}
