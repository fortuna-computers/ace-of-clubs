// Ace of Clubs: terminals, beyond termios (<termios.h>, <sys/ioctl.h>).
#pragma once

// Whether the terminal on fd is the one on the screen. Always 1 now: while
// kshell has the screen, nothing else runs (kept for ABI v1). -1 with errno
// EBADF or ENOTTY.
int ace_tty_is_shown(int fd);
