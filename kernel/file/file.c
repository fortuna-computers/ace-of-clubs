// Open files: holders and dispatch to each kind. See file.h.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>

static bool (*wait_check)(void);

void file_set_wait_check(bool (*check)(void))
{
    wait_check = check;
}

bool file_wait_go_on(void)
{
    return wait_check == NULL || wait_check();
}

file_t *file_new(const file_ops_t *ops)
{
    file_t *f = calloc(1, sizeof *f);
    if (f == NULL)
        return NULL;
    f->ops = ops;
    f->refs = 1;
    return f;
}

ssize_t file_read(file_t *f, void *buf, size_t len)
{
    return f->ops->read(f, buf, len);
}

ssize_t file_write(file_t *f, const void *buf, size_t len)
{
    return f->ops->write(f, buf, len);
}

off_t file_lseek(file_t *f, off_t offset, int whence)
{
    return f->ops->lseek(f, offset, whence);
}

int file_stat(file_t *f, struct stat *st)
{
    memset(st, 0, sizeof *st);
    return f->ops->stat(f, st);
}

int file_truncate(file_t *f, off_t length)
{
    if (length < 0)
        return -EINVAL;
    return f->ops->truncate ? f->ops->truncate(f, length) : -EINVAL;
}

int file_sync(file_t *f)
{
    return f->ops->sync ? f->ops->sync(f) : -EINVAL;
}

short file_poll(file_t *f, short events)
{
    short ready = f->ops->poll ? f->ops->poll(f) : (short)(POLLIN | POLLOUT);
    if (ready & POLLIN)
        ready |= POLLRDNORM;
    if (ready & POLLOUT)
        ready |= POLLWRNORM;
    return ready & (events | POLLERR | POLLHUP);
}

int file_flags(const file_t *f)
{
    return f->ops->flags ? f->ops->flags(f) : O_RDWR;
}

void file_set_nonblock(file_t *f, bool on)
{
    if (f->ops->set_nonblock)
        f->ops->set_nonblock(f, on);
}

bool file_is_tty(const file_t *f)
{
    return f->ops->tty;
}

tty_t *file_tty(const file_t *f)
{
    return f->ops->tty ? f->u.tty : NULL;
}

file_t *file_ref(file_t *f)
{
    __atomic_add_fetch(&f->refs, 1, __ATOMIC_RELAXED);
    return f;
}

int file_close(file_t *f)
{
    if (__atomic_sub_fetch(&f->refs, 1, __ATOMIC_ACQ_REL) > 0)
        return 0;
    int err = f->ops->close(f);
    free(f);
    return err;
}
