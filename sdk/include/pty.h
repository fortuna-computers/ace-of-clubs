// Pseudo-terminals for programs (BSD's openpty): a program becomes a
// terminal for others, as the GUI terminal does for sh. See doc/FEATURES.md.
//
// The master fd is the terminal's end: reading it gives what the programs
// on the slave printed ('\n' arrives as "\r\n"), writing it is typing. The
// slave fd is an ordinary terminal (isatty, termios, tcsetpgrp, Ctrl-C,
// TIOCGWINSZ); give it to a child as its 0, 1 and 2 with posix_spawn file
// actions. The master fd is not a terminal (isatty is 0).
//
// Closing the master hangs the terminal up: slave reads give end of file,
// slave writes EIO, and the slave's foreground group ends with exit code
// 129 (SIGHUP). Once every slave fd is closed, master reads give what is
// left, then fail with EIO; master writes fail with EIO. At most 8 ptys at
// once (ENOSPC). Set the size with ioctl(TIOCSWINSZ) on either fd.
#pragma once

#include <sys/ioctl.h>
#include <termios.h>

// name must be NULL (ptys have no names; else EINVAL). t and ws, when not
// NULL, are the slave's starting mode (as tcsetattr) and size (rows and
// columns 1..999; default 24 x 80). Puts the master and slave on the two
// lowest free fds; returns 0, or -1 with errno: EINVAL, ENOSPC, ENOMEM,
// EMFILE.
int openpty(int *master, int *slave, char *name, const struct termios *t,
            const struct winsize *ws);
