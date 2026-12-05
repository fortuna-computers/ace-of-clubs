// Files on a terminal. Reads wait in short steps so a process asked to stop
// is noticed (file_set_tty_check).
#include "file_own.h"

#include <errno.h>

#include "drivers/tty.h"
#include "freertos/FreeRTOS.h"

// How often a waiting read asks the check again.
#define READ_POLL pdMS_TO_TICKS(100)

static bool (*tty_check)(void);

void file_set_tty_check(bool (*check)(void))
{
    tty_check = check;
}

static bool go_on(void)
{
    return tty_check == NULL || tty_check();
}

static ssize_t tty_file_read(file_t *f, void *buf, size_t len)
{
    for (;;) {
        if (!go_on())
            return 0;
        ssize_t n = tty_read(f->u.tty, buf, len, READ_POLL);
        if (n != TTY_TIMEOUT)
            return n;   // 0: end of file (Ctrl-D)
    }
}

static ssize_t tty_file_write(file_t *f, const void *buf, size_t len)
{
    if (go_on())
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

static const file_ops_t tty_ops = {
    .read = tty_file_read, .write = tty_file_write, .lseek = tty_file_lseek,
    .close = tty_file_close, .tty = true,
};

file_t *file_open_tty(tty_t *tty)
{
    file_t *f = file_new(&tty_ops);
    if (f != NULL)
        f->u.tty = tty;
    return f;
}
