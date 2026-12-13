# ace/tty.h

Terminals, beyond termios ([termios.h](../posix/termios.md)).

## Functions

- [`ace_tty_is_shown`](#ace_tty_is_shown)

## ace_tty_is_shown

### Synopsis

```c fragment
int ace_tty_is_shown(int fd);
```

Lua: `ace.tty_is_shown([fd])`

### Description

Tells whether the terminal on `fd` is the one on the screen. In Lua, `fd` defaults to 1 and must be an integer (use `f:fileno()` for a `posix.fd`).

### Return value

1, always today: while kshell has the screen nothing else runs (the call is kept for ABI v1). -1 with `EBADF` or `ENOTTY`.
