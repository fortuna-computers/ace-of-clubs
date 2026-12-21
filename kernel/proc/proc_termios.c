// tcgetattr and tcsetattr for programs: the terminal's mode as a struct
// termios (sdk/include/termios.h). Only ICRNL, ISIG, ICANON, ECHO and
// VMIN/VTIME reach the TTY; the rest is reported as a plain terminal and
// ignored. Also ioctl, for the window size and sockets' FIONBIO/FIONREAD,
// and openpty (sdk/include/pty.h).
#include <errno.h>
#include <stdarg.h>
#include <string.h>

#include "drivers/pty.h"
#include "drivers/tty.h"
#include "esp_log.h"
#include "file.h"
#include "net.h"
#include "proc_own.h"
#include <pty.h>
#include <sys/ioctl.h>
#include <termios.h>

static const char *TAG = "proc";

int proc_tcgetattr(int fd, struct termios *t)
{
    if (t == NULL) {
        errno = EFAULT;
        return -1;
    }
    tty_t *tty = proc_tty_at(fd, "tcgetattr");
    if (tty == NULL)
        return -1;
    unsigned mode = tty_get_mode(tty), vmin, vtime;
    tty_get_timing(tty, &vmin, &vtime);
    memset(t, 0, sizeof *t);
    if (mode & TTY_CRNL)
        t->c_iflag |= ICRNL;
    if (mode & TTY_SIGNALS)
        t->c_lflag |= ISIG;
    if (mode & TTY_CANONICAL)
        t->c_lflag |= ICANON;
    if (mode & TTY_ECHO)
        t->c_lflag |= ECHO;
    t->c_cc[VINTR] = 0x03;
    t->c_cc[VERASE] = 0x7f;
    t->c_cc[VEOF] = 0x04;
    t->c_cc[VMIN] = (cc_t)vmin;
    t->c_cc[VTIME] = (cc_t)vtime;
    return 0;
}

// Set tty's mode from t. 0, or -EINVAL.
static int set_termios(tty_t *tty, const struct termios *t)
{
    unsigned mode = 0;
    if (t->c_iflag & ICRNL)
        mode |= TTY_CRNL;
    if (t->c_lflag & ISIG)
        mode |= TTY_SIGNALS;
    if (t->c_lflag & ICANON)
        mode |= TTY_CANONICAL;
    if (t->c_lflag & ECHO)
        mode |= TTY_ECHO;
    tty_set_timing(tty, t->c_cc[VMIN], t->c_cc[VTIME]);
    return tty_set_mode(tty, mode) == ESP_OK ? 0 : -EINVAL;
}

int proc_tcsetattr(int fd, int action, const struct termios *t)
{
    if (action != TCSANOW && action != TCSADRAIN && action != TCSAFLUSH) {
        errno = EINVAL;
        return -1;
    }
    if (t == NULL) {
        errno = EFAULT;
        return -1;
    }
    tty_t *tty = proc_tty_at(fd, "tcsetattr");
    if (tty == NULL)
        return -1;
    int err = set_termios(tty, t);
    return err != 0 ? (errno = -err, -1) : 0;
}

// FIONBIO: O_NONBLOCK on or off, like fcntl's F_SETFL (any kind; the
// kinds with set_nonblock keep it, file_flags). FIONREAD: bytes waiting on a socket.
static int file_ioctl(int fd, unsigned long request, int *arg)
{
    int err;
    PROC_USE use = { 0 };
    file_t *f = proc_file_at(fd, "ioctl", &err, &use);
    if (f == NULL) {
        errno = -err;
        return -1;
    }
    if (request == FIONBIO) {
        file_set_nonblock(f, *arg != 0);
        return 0;
    }
    int s = file_sock(f);
    int n = s >= 0 ? net_sock_pending(s) : -ENOTTY;
    if (n < 0) {
        errno = -n;
        return -1;
    }
    *arg = n;
    return 0;
}

// The TTY whose size fd's file sets or gets: a terminal's own, a pty
// master side's slave TTY. NULL with errno set (EBADF, ENOTTY).
static tty_t *size_tty_at(int fd)
{
    int err;
    file_t *f = proc_file_peek(fd, "ioctl", &err);   // the TTY outlives any fd
    if (f == NULL) {
        errno = -err;
        return NULL;
    }
    struct pty *pty = file_pty(f);
    tty_t *tty = pty != NULL ? pty_tty(pty) : file_tty(f);
    if (tty == NULL)
        errno = ENOTTY;
    return tty;
}

// TIOCGWINSZ: the terminal's size as the TTY last heard it. TIOCSWINSZ:
// set a pty's size, from either side (the UART's comes from its terminal's
// reports: ENOTTY).
int proc_ioctl(int fd, unsigned long request, ...)
{
    va_list args;
    va_start(args, request);
    void *arg = va_arg(args, void *);
    va_end(args);
    if (arg == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (request == FIONBIO || request == FIONREAD)
        return file_ioctl(fd, request, arg);
    if (request != TIOCGWINSZ && request != TIOCSWINSZ) {
        errno = ENOTTY;   // what Unix answers for a request the file doesn't know
        return -1;
    }
    struct winsize *ws = arg;
    tty_t *tty = size_tty_at(fd);
    if (tty == NULL)
        return -1;
    if (request == TIOCSWINSZ) {
        esp_err_t err = tty_set_size(tty, ws->ws_row, ws->ws_col);
        if (err != ESP_OK) {
            errno = err == ESP_ERR_NOT_SUPPORTED ? ENOTTY : EINVAL;
            return -1;
        }
        return 0;
    }
    unsigned rows, cols;
    tty_get_size(tty, &rows, &cols);
    *ws = (struct winsize){ .ws_row = rows, .ws_col = cols };
    return 0;
}

// BSD openpty: no names (name must be NULL), t and ws optional.
int proc_openpty(int *master, int *slave, char *name, const struct termios *t,
                 const struct winsize *ws)
{
    if (master == NULL || slave == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (name != NULL) {
        ESP_LOGW(TAG, "openpty: names are not supported (name must be NULL)");
        errno = EINVAL;
        return -1;
    }
    unsigned rows = ws != NULL ? ws->ws_row : 24;
    unsigned cols = ws != NULL ? ws->ws_col : 80;
    file_t *m, *s;
    int err = file_open_pty(rows, cols, &m, &s);
    if (err == 0 && t != NULL) {
        err = set_termios(file_tty(s), t);
        if (err != 0) {
            file_close(s);
            file_close(m);
        }
    }
    int fds[2];
    if (err == 0)
        err = proc_fd_add_two(m, s, fds, "openpty");
    if (err != 0) {
        errno = -err;
        return -1;
    }
    *master = fds[0];
    *slave = fds[1];
    return 0;
}
