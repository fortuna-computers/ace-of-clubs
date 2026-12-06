// ioctl for programs: only TIOCGWINSZ, the terminal's size (the toolchain
// has no <sys/ioctl.h>). Any other request fails with ENOTTY. Numbers as
// on Linux. See manual/FEATURES.md.
#pragma once

struct winsize {
    unsigned short ws_row;      // rows of character cells
    unsigned short ws_col;      // columns
    unsigned short ws_xpixel;   // unused, 0
    unsigned short ws_ypixel;   // unused, 0
};

#define TIOCGWINSZ 0x5413   // struct winsize *: the terminal's size

int ioctl(int fd, unsigned long request, ...);
