// tcgetattr and tcsetattr for programs: the terminal's mode as a struct
// termios (programs/include/termios.h). Only ICRNL, ISIG, ICANON, ECHO and
// VMIN/VTIME reach the TTY; the rest is reported as a plain terminal and
// ignored. Also ioctl, for the window size.
#include <errno.h>
#include <stdarg.h>
#include <string.h>

#include "drivers/tty.h"
#include "proc_own.h"
#include <sys/ioctl.h>
#include <termios.h>

int proc_tcgetattr(int fd, struct termios *t)
{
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

int proc_tcsetattr(int fd, int action, const struct termios *t)
{
    if (action != TCSANOW && action != TCSADRAIN && action != TCSAFLUSH) {
        errno = EINVAL;
        return -1;
    }
    tty_t *tty = proc_tty_at(fd, "tcsetattr");
    if (tty == NULL)
        return -1;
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
    return tty_set_mode(tty, mode) == ESP_OK ? 0 : (errno = EINVAL, -1);
}

// Only TIOCGWINSZ: the terminal's size as the TTY last heard it.
int proc_ioctl(int fd, unsigned long request, ...)
{
    if (request != TIOCGWINSZ) {
        errno = ENOTTY;   // what Unix answers for a request the file doesn't know
        return -1;
    }
    va_list args;
    va_start(args, request);
    struct winsize *ws = va_arg(args, struct winsize *);
    va_end(args);
    tty_t *tty = proc_tty_at(fd, "ioctl");
    if (tty == NULL)
        return -1;
    unsigned rows, cols;
    tty_get_size(tty, &rows, &cols);
    *ws = (struct winsize){ .ws_row = rows, .ws_col = cols };
    return 0;
}
