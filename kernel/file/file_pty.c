// A pty's master side as a file (drivers/pty.h): reads take the slave's
// output, writes type. Both wait in 100 ms steps that ask the wait check
// (file_set_wait_check), like a pipe's. Not a terminal: isatty is false.
#include "file_own.h"

#include <errno.h>

#include "drivers/pty.h"
#include "freertos/FreeRTOS.h"

#define WAIT_STEP pdMS_TO_TICKS(100)

static ssize_t pty_file_read(file_t *f, void *buf, size_t len)
{
    if (len == 0)
        return 0;
    for (;;) {
        if (!file_wait_go_on())
            return 0;
        ssize_t n = pty_read(f->u.pty, buf, len, WAIT_STEP);
        if (n != -EAGAIN)
            return n;
    }
}

static ssize_t pty_file_write(file_t *f, const void *buf, size_t len)
{
    size_t done = 0;
    while (done < len) {
        if (!file_wait_go_on())
            return (ssize_t)len;   // dropped, as on a pipe
        ssize_t n = pty_write(f->u.pty, (const char *)buf + done, len - done, WAIT_STEP);
        if (n == -EAGAIN)
            continue;
        if (n < 0)
            return done > 0 ? (ssize_t)done : n;   // -EIO: the slave side is gone
        done += (size_t)n;
    }
    return (ssize_t)done;
}

static off_t pty_file_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

static int pty_file_close(file_t *f)
{
    pty_close_master(f->u.pty);
    return 0;
}

static int pty_file_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFCHR | 0666;
    return 0;
}

static short pty_file_poll(file_t *f)
{
    return pty_poll(f->u.pty);
}

static const file_ops_t pty_ops = {
    .read = pty_file_read, .write = pty_file_write, .lseek = pty_file_lseek,
    .close = pty_file_close, .stat = pty_file_stat, .poll = pty_file_poll,
    .tty = false,
};

int file_open_pty(unsigned rows, unsigned cols, file_t **master, file_t **slave)
{
    pty_t *pty;
    int err = pty_open(rows, cols, &pty);
    if (err != 0)
        return err;
    file_t *s = file_open_tty(pty_tty(pty));   // a failure closes the slave side
    file_t *m = s != NULL ? file_new(&pty_ops) : NULL;
    if (m == NULL) {
        if (s != NULL)
            file_close(s);
        pty_close_master(pty);
        return -ENOMEM;
    }
    m->u.pty = pty;
    *master = m;
    *slave = s;
    return 0;
}

struct pty *file_pty(const file_t *f)
{
    return f->ops == &pty_ops ? f->u.pty : NULL;
}
