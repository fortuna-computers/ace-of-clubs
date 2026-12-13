# termios.h and sys/ioctl.h

Terminal control: a subset of POSIX termios, and the window size.

## Functions

**Supported:** `tcgetattr`, `tcsetattr`, `tcgetpgrp`, `tcsetpgrp`, `ioctl`

**Not supported:** `tcflush`, `tcdrain`, `tcflow`, `tcsendbreak`, `cfmakeraw`, `cfgetospeed`, `cfsetspeed`

## Different from POSIX

The kernel honors these flags and ignores the rest (they are accepted):

| Flag | Meaning |
|---|---|
| `ICANON` | line mode: `read` returns a whole edited line |
| `ECHO` | echo what is typed |
| `ISIG` | Ctrl-C stops the foreground group; off, it is a plain byte |
| `ICRNL` | Enter (`\r`) reads as `\n` (on by default, also in raw mode) |
| `VMIN`, `VTIME` | raw reads: return at once, after a timeout, or wait for a byte |

- `TCSADRAIN` and `TCSAFLUSH` act as `TCSANOW`.
- `ioctl(fd, TIOCGWINSZ, &ws)` gives the terminal's rows and columns (24x80 until the terminal says otherwise; also on a pty master). `TIOCSWINSZ` works on a pty master; on the UART terminal it fails with `ENOTTY`. Any other request fails with `ENOTTY`.
- A program sees a new window size when it asks again: there is no `SIGWINCH`.

## Example

See [the raw-mode example](../examples/ex-key.md).
