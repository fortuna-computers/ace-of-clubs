# signal.h

Signals. Ace of Clubs has **no signal delivery**: a signal ends its target.

## Functions

**Supported (in a limited way):** `kill`, `signal`

**Not supported:** `sigaction`, `sigprocmask`, `raise`, `alarm`, `sigsuspend`

## Different from POSIX

- `kill(pid, sig)` ends the process with exit code 128 + `sig`, as the shell shows it. `kill(0, sig)` ends the caller's process group; `kill(-1, sig)` fails with `EINVAL`. Stop signals (`SIGSTOP`, `SIGTSTP`, ...) fail. init (pid 1) cannot be ended (`EPERM`).
- `signal` fails with `ENOSYS` and returns `SIG_ERR`: handlers are not supported. Ctrl-C ends the foreground program (exit 130), whatever it asks for. A program that wants Ctrl-C as a key turns `ISIG` off ([termios.h](termios.md)).
- There is no `SIGPIPE` or `SIGWINCH`: a write to a pipe no one reads ends the process (141), and a program learns a new window size when it asks.
