// Files on a terminal. Reads wait in short steps so a process asked to stop
// is noticed (file_set_wait_check).
#include "file_own.h"

#include <errno.h>
#include <poll.h>

#include "drivers/tty.h"
#include "freertos/FreeRTOS.h"

// How often a waiting read or write asks the check again.
#define READ_POLL pdMS_TO_TICKS(100)

static ssize_t tty_file_read(file_t *f, void *buf, size_t len)
{
    unsigned vmin, vtime;
    tty_get_timing(f->u.tty, &vmin, &vtime);
    if (!(tty_get_mode(f->u.tty) & TTY_CANONICAL) && vmin == 0) {
        // termios VMIN=0: give up after VTIME tenths of a second (0: at once)
        // with 0 bytes, instead of waiting for input.
        ssize_t n = tty_read(f->u.tty, buf, len, pdMS_TO_TICKS(vtime * 100));
        return n == TTY_TIMEOUT ? 0 : n;
    }
    for (;;) {
        if (!file_wait_go_on())
            return 0;
        ssize_t n = tty_read(f->u.tty, buf, len, READ_POLL);
        if (n != TTY_TIMEOUT)
            return n;   // 0: end of file (Ctrl-D)
    }
}

// A hidden TTY (tty_show) holds writes back; wait in steps, like a read,
// so a process asked to stop while kshell has the screen is noticed.
static ssize_t tty_file_write(file_t *f, const void *buf, size_t len)
{
    for (;;) {
        if (!file_wait_go_on())
            return (ssize_t)len;
        if (tty_wait_shown(f->u.tty, READ_POLL))
            break;
    }
    tty_write(f->u.tty, buf, len);
    return (ssize_t)len;
}

static off_t tty_file_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

static int tty_file_close(file_t *f)
{
    (void)f;   // the terminal stays; nothing to release
    return 0;
}

static int tty_file_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFCHR | 0666;
    return 0;
}

// POLLOUT only while shown: a hidden TTY's writes wait (tty_show).
static short tty_file_poll(file_t *f)
{
    short ready = 0;
    if (tty_readable(f->u.tty))
        ready |= POLLIN;
    if (tty_is_shown(f->u.tty))
        ready |= POLLOUT;
    return ready;
}

static const file_ops_t tty_ops = {
    .read = tty_file_read, .write = tty_file_write, .lseek = tty_file_lseek,
    .close = tty_file_close, .stat = tty_file_stat, .poll = tty_file_poll,
    .tty = true,
};

file_t *file_open_tty(tty_t *tty)
{
    file_t *f = file_new(&tty_ops);
    if (f != NULL)
        f->u.tty = tty;
    return f;
}
