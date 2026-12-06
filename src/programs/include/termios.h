// Terminal control for programs: a subset of POSIX termios (the toolchain's
// <termios.h> has no definitions). The kernel honors only ICRNL, ISIG,
// ICANON, ECHO and VMIN/VTIME; everything else is accepted and ignored. With ISIG
// on (the default), Ctrl-C stops the foreground process group (tcsetpgrp);
// off, it is an ordinary byte. See manual/FEATURES.md.
#pragma once

typedef unsigned tcflag_t;
typedef unsigned char cc_t;
typedef unsigned speed_t;

#define NCCS 12

// c_iflag
#define ICRNL  0x100  // Enter (\r) reads as \n; on by default

// c_lflag
#define ISIG   0x01   // Ctrl-C stops the foreground group
#define ICANON 0x02   // line mode: edit a line, read() returns it whole
#define ECHO   0x08   // echo typed characters

// c_cc indexes
#define VINTR  0
#define VERASE 2
#define VEOF   4
#define VTIME  5   // raw read: tenths of a second to wait (with VMIN 0)
#define VMIN   6   // raw read: 0 returns at once or after VTIME, else wait for a byte

// tcsetattr actions: all act at once (no output queue to drain, no input flush).
#define TCSANOW   0
#define TCSADRAIN 1
#define TCSAFLUSH 2

struct termios {
    tcflag_t c_iflag, c_oflag, c_cflag, c_lflag;   // only c_iflag and c_lflag are used
    cc_t c_cc[NCCS];
};

int tcgetattr(int fd, struct termios *t);
int tcsetattr(int fd, int action, const struct termios *t);
