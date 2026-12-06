// Ace of Clubs: terminals, beyond termios (<termios.h>, <sys/ioctl.h>).
#pragma once

// Whether the terminal on fd is the one on the screen. It isn't while
// kshell has the screen (ace_kshell(), the BOOT button); a program writing
// to it then waits. 1 or 0; -1 with errno EBADF or ENOTTY.
int ace_tty_is_shown(int fd);
