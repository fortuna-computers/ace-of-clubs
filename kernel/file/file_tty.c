// Files on a terminal. Reads, and writes to a terminal with limited room (a
// pty's slave side), wait in short steps so a process asked to stop is
// noticed (file_set_wait_check).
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

// On a hung-up terminal: -EIO (what went before it counts).
static ssize_t tty_file_write(file_t *f, const void *buf, size_t len)
{
    size_t done = 0;
    while (done < len) {
        if (!file_wait_go_on())
            return (ssize_t)len;   // dropped, as on a pipe
        ssize_t n = tty_write_wait(f->u.tty, (const char *)buf + done, len - done, READ_POLL);
        if (n == TTY_HUNG_UP)
            return done > 0 ? (ssize_t)done : -EIO;
        if (n > 0)
            done += (size_t)n;
    }
    return (ssize_t)done;
}

static off_t tty_file_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

// The terminal stays (a pty's goes when its last file closes, both sides).
static int tty_file_close(file_t *f)
{
    tty_file_closed(f->u.tty);
    return 0;
}

static int tty_file_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFCHR | 0666;
    return 0;
}

// The UART is always writable; a pty's slave side when its output buffer
// has room. Hung up: POLLIN (reads give end of file) and POLLHUP.
static short tty_file_poll(file_t *f)
{
    short ready = 0;
    if (tty_writable(f->u.tty))
        ready |= POLLOUT;
    if (tty_readable(f->u.tty))
        ready |= POLLIN;
    if (tty_hung_up(f->u.tty))
        ready |= POLLHUP;
    return ready;
}

static const file_ops_t tty_ops = {
    .read = tty_file_read, .write = tty_file_write, .lseek = tty_file_lseek,
    .close = tty_file_close, .stat = tty_file_stat, .poll = tty_file_poll,
    .tty = true,
};

file_t *file_open_tty(tty_t *tty)
{
    // Counted first, so a failure counts as a close: a pty whose slave
    // file could not be made learns its slave side is gone.
    tty_file_opened(tty);
    file_t *f = file_new(&tty_ops);
    if (f == NULL) {
        tty_file_closed(tty);
        return NULL;
    }
    f->u.tty = tty;
    return f;
}
