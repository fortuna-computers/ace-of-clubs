// ioctl for programs (the toolchain has no <sys/ioctl.h>): TIOCGWINSZ, the
// terminal's size (Linux's number), and on sockets FIONBIO and FIONREAD
// (lwIP's numbers). Any other request fails with ENOTTY. See
// doc/FEATURES.md.
#pragma once

struct winsize {
    unsigned short ws_row;      // rows of character cells
    unsigned short ws_col;      // columns
    unsigned short ws_xpixel;   // unused, 0
    unsigned short ws_ypixel;   // unused, 0
};

#define TIOCGWINSZ 0x5413   // struct winsize *: the terminal's size
#define FIONREAD   0x4004667f   // int *: bytes a socket read would get now
#define FIONBIO    0x8004667e   // int *: non-zero sets O_NONBLOCK, 0 clears it

int ioctl(int fd, unsigned long request, ...);
