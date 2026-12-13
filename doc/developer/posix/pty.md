# pty.h

Pseudo-terminals.

## Functions

**Supported:** `openpty`

**Not supported:** `forkpty`, `login_tty`, `posix_openpt`, `grantpt`, `unlockpt`, `ptsname`

## Different from POSIX

`openpty(&master, &slave, NULL, termios, winsize)` opens a pair. The name argument is `NULL`. The slave behaves like the serial terminal (echo, line editing, Ctrl-C to its foreground group, window size); the master reads what the slave wrote and writes what the slave reads. There are no sessions or controlling terminals: a child can `tcsetpgrp` any terminal descriptor. When the master closes, the slave gets a hang-up. A pty's output buffer is 4 KB.
