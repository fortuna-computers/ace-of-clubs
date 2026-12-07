// Message queue files: an fd on an ipc queue (ipc.h). The queue keeps the
// messages; the file adds the access mode, O_NONBLOCK and waits in 100 ms
// steps that ask the wait check (file_set_wait_check), like a pipe's.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ipc.h"

#define WAIT_STEP pdMS_TO_TICKS(100)

// Ticks left of a wait of ticks that began at start; portMAX_DELAY stays.
static TickType_t ticks_left(unsigned ticks, TickType_t start)
{
    if (ticks == portMAX_DELAY)
        return portMAX_DELAY;
    TickType_t waited = xTaskGetTickCount() - start;
    return waited >= ticks ? 0 : ticks - waited;
}

// One message in or out, waiting up to ticks.
static ssize_t transfer(file_t *f, bool send, void *buf, size_t len, unsigned ticks)
{
    int flags = __atomic_load_n(&f->u.mq.flags, __ATOMIC_RELAXED);
    int access = flags & O_ACCMODE;
    if (send ? access == O_RDONLY : access == O_WRONLY)
        return -EBADF;
    bool nonblock = (flags & O_NONBLOCK) != 0;
    ipc_mq_t *q = f->u.mq.q;
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        if (!file_wait_go_on())
            return -EINTR;
        TickType_t left = nonblock ? 0 : ticks_left(ticks, start);
        TickType_t step = left < WAIT_STEP ? left : WAIT_STEP;
        ssize_t n = send ? ipc_mq_send(q, buf, len, step) : ipc_mq_receive(q, buf, len, step);
        if (n >= 0)
            file_poll_wake();   // a message more, or a slot free
        if (n != -EAGAIN)
            return n;
        if (nonblock)
            return -EAGAIN;
        if (left != portMAX_DELAY && left <= step)
            return -ETIMEDOUT;
    }
}

int file_mq_send(file_t *f, const void *msg, size_t len, unsigned ticks)
{
    return (int)transfer(f, true, (void *)msg, len, ticks);
}

ssize_t file_mq_receive(file_t *f, void *buf, size_t len, unsigned ticks)
{
    return transfer(f, false, buf, len, ticks);
}

static ssize_t mq_read(file_t *f, void *buf, size_t len)
{
    return transfer(f, false, buf, len, portMAX_DELAY);
}

static ssize_t mq_write(file_t *f, const void *buf, size_t len)
{
    ssize_t err = transfer(f, true, (void *)buf, len, portMAX_DELAY);
    return err == 0 ? (ssize_t)len : err;
}

static off_t mq_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

static int mq_close(file_t *f)
{
    ipc_mq_release(f->u.mq.q);
    file_poll_wake();   // the last other holder may now see POLLHUP
    return 0;
}

// Size: messages waiting, as `ls -l /mq` shows.
static int mq_stat(file_t *f, struct stat *st)
{
    ipc_mq_info_t info;
    ipc_mq_info(f->u.mq.q, &info);
    st->st_mode = S_IFIFO | 0666;
    st->st_size = info.curmsgs;
    st->st_nlink = 1;
    return 0;
}

// POLLIN with a message waiting, POLLOUT with a free slot, each only on
// an fd opened that way (as on Linux). POLLHUP when the caller is the
// queue's only holder and it has no name: no one can ever reach it again
// (the other side closed, exited or was killed). A named queue never hangs
// up, so a server polling its own well-known queue doesn't spin.
static short mq_poll(file_t *f)
{
    int access = file_mq_flags(f) & O_ACCMODE;
    ipc_mq_info_t info;
    ipc_mq_info(f->u.mq.q, &info);
    short ready = 0;
    if (access != O_WRONLY && info.curmsgs > 0)
        ready |= POLLIN;
    if (access != O_RDONLY && info.curmsgs < info.maxmsg)
        ready |= POLLOUT;
    if (info.holders == 1 && info.name[0] == '\0')
        ready |= POLLHUP;
    return ready;
}

static const file_ops_t mq_ops = {
    .read = mq_read, .write = mq_write, .lseek = mq_lseek,
    .close = mq_close, .stat = mq_stat, .poll = mq_poll,
    .flags = file_mq_flags, .set_nonblock = file_mq_set_nonblock, .tty = false,
};

int file_open_mq(ipc_mq_t *q, int flags, file_t **out)
{
    file_t *f = file_new(&mq_ops);
    if (f == NULL)
        return -ENOMEM;
    f->u.mq.q = q;
    f->u.mq.flags = flags & (O_ACCMODE | O_NONBLOCK);
    *out = f;
    return 0;
}

ipc_mq_t *file_mq(const file_t *f)
{
    return f->ops == &mq_ops ? f->u.mq.q : NULL;
}

int file_mq_flags(const file_t *f)
{
    return __atomic_load_n(&f->u.mq.flags, __ATOMIC_RELAXED);
}

void file_mq_set_nonblock(file_t *f, bool on)
{
    if (on)
        __atomic_or_fetch(&f->u.mq.flags, O_NONBLOCK, __ATOMIC_RELAXED);
    else
        __atomic_and_fetch(&f->u.mq.flags, ~O_NONBLOCK, __ATOMIC_RELAXED);
}
