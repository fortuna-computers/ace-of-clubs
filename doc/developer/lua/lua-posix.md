# The `posix` module

`/sys/lualib/posix.so` gives Lua programs the standard (POSIX) calls that Lua's
own `io` and `os` libraries lack: file descriptors, directories, `stat`, pipes,
processes, message queues, the terminal and the clock. The system's own calls are
in the [`ace` module](lua-ace.md).

```lua fragment
local posix = require "posix"
```

Teal: `/sys/lualib/posix.d.tl` declares this module (see [`tl`](../../user/apps/posix/tl.md)).

What Lua already does is not repeated: use `io.open`/`io.lines` for files as
streams, `os.remove`, `os.rename`, `os.getenv`, `os.time`, `os.date`,
`os.clock`, `os.execute` and `os.exit`. Calls that do nothing on this system
(`chmod`, `chown`, `umask`, `symlink`, `signal`...) are left out, and so is
`lstat` (FAT has no links, so it would equal `stat`). The C functions behind
these are described in the [POSIX headers](../posix/README.md).

## Conventions

**Errors.** A call that fails returns three values, as `io.open` does:
`nil`, a message, and the `errno` number. A call that has nothing else to
return gives `true` on success.

```lua
local st, msg, errno = posix.stat("/sd/missing")
-- nil   "/sd/missing: No such file or directory"   2

assert(posix.mkdir("/sd/new"))          -- raise instead of testing
```

A wrong argument (a string where a number goes, an unknown mode) is a
programming error and raises a Lua error, as in the standard library.

**File descriptors.** `posix.open` and `posix.pipe` return `posix.fd`
objects. An fd is closed by `fd:close()`, when it goes out of a `<close>`
scope, or when the garbage collector collects it (and in any case when the
process ends). Every function that takes an fd also accepts a plain integer,
so `0`, `1` and `2` (stdin, stdout, stderr) can be used directly and are
never closed behind your back.

```lua
do
  local f <close> = assert(posix.open("/sd/log.txt", "a"))
  f:write("one more line\n")
end                                     -- f is closed here
print(posix.isatty(1))                  -- an integer fd
```

---


## File descriptors

### `posix.open(path [, mode])` → fd
Opens a file. `mode` is one of `io.open`'s: `"r"` (default), `"r+"`, `"w"`,
`"w+"`, `"a"`, `"a+"`; a `"b"` is ignored. `"w"` and `"a"` create the file;
`"w"` empties it.

### `posix.read(fd [, n])` → string — also `fd:read([n])`
Reads up to `n` bytes (default and at most 4096 per call; ask again for
more). Returns `""` at end of file. On a pipe or the terminal it waits until
something is there.

### `posix.write(fd, s)` → count — also `fd:write(s)`
Writes the string `s`; returns the number of bytes written.

### `posix.seek(fd [, whence [, offset]])` → position — also `fd:seek(...)`
As `file:seek`: `whence` is `"set"`, `"cur"` (default) or `"end"`, `offset`
defaults to 0. Returns the new position from the start of the file.
`fd:seek()` alone tells the current position.

### `posix.truncate(fd, length)` — also `fd:truncate(length)`
Cuts (or extends) the file to `length` bytes.

### `posix.fstat(fd)` → table — also `fd:stat()`
As `posix.stat`, for an open file.

### `posix.isatty(fd)` → boolean — also `fd:isatty()`
Whether the fd is a terminal.

### `posix.pipe()` → read_fd, write_fd
Creates a pipe. Whatever is written to `write_fd` is read from `read_fd`.
The read end sees end of file only when **every** copy of the write end is
closed, so after handing it to a child, close your own copy.

### `posix.nonblock(fd [, on])` → boolean — also `fd:nonblock([on])`
Reports whether the fd is nonblocking (`O_NONBLOCK`). With `on` (a boolean) it
sets or clears the mode first, keeping the other flags. On a nonblocking fd,
`read` with nothing waiting gives `nil, message, EAGAIN` (11). Pipes, message queues and sockets keep the
mode (each end of a pipe its own); on files and terminals it is ignored (reads still block). See
[`fcntl.md`](../posix/fcntl.md).

### `posix.dup(fd)` → fd — also `fd:dup()`
A new `posix.fd` on the same open file, with the lowest free number. For a
pipe, the other end sees end of file only when every copy is closed.

### `posix.dup2(fd, n)` → true
Makes the integer `n` a copy of `fd` (closing what `n` was). No `posix.fd` is
made for `n`: it stays yours to manage, so `dup2(fd, 1)` is safe. See
[`unistd.md`](../posix/unistd.md).

### `posix.fsync(fd)` → true — also `fd:sync()`
Flushes a file on `/sd` to the card. On a pipe or terminal it fails with
`EINVAL`.

### `posix.close(fd)` → true
Closes a `posix.fd` (as `fd:close()`) or a plain integer fd, such as the one
`ace.pcm_open` returns.

### `fd:fileno()` → integer
The fd's number (for `ace.tty_is_shown`, or for printing).

### `fd:close()`
Closes the fd. Using it afterwards raises an error; closing it twice raises
too. `tostring(fd)` gives `posix.fd (3)` or `posix.fd (closed)`.

## Files and directories

Relative paths start at the process's current directory.

### `posix.stat(path)` → table
Information about a file or directory:

| Field | |
|-------|-|
| `type` | `"file"`, `"dir"`, `"char"`, `"fifo"`, `"link"` or `"other"` |
| `size` | bytes |
| `mode` | permission bits (FAT has none to change: always the same) |
| `mtime` | modification time, seconds since 1970 (FAT keeps it in 2-second steps) |

### `posix.dir([path])` → list
The names in a directory (`"."` by default), without `.` and `..`, in the
order the file system keeps them. Use `table.sort` for alphabetical order.

### `posix.mkdir(path)`, `posix.rmdir(path)`
Create a directory; remove an empty one.

### `posix.chdir(path)`, `posix.getcwd()` → path
Change and read the process's current directory. It is the process's own:
a child started afterwards inherits it, the shell that started `lua` does
not see the change.

### `posix.access(path [, mode])` → true
Whether `path` exists (no `mode`) or can be read, written or executed: `mode`
is any of the letters `"r"`, `"w"`, `"x"`. Fails (`nil, msg, errno`) if not.
It is C's `access` ([unistd.h](../posix/unistd.md)): `"r"` passes for whatever
exists, `"w"` fails on `/`, `/sys` and read-only files, `"x"` fails on a file
without the execute bit.

### `posix.utime(path [, mtime])`
Sets the modification time to `mtime` (seconds since 1970), or to now.

## Processes

### `posix.spawn(argv [, opts])` → pid
### `posix.spawnp(argv [, opts])` → pid
Starts a program as a new process, running beside this one. `argv` is a list
of strings: `argv[1]` is the program, the rest its arguments (at most 63
strings; any other value, a number too, raises). `spawn` needs a path (`"/sys/sh/ls"`); `spawnp` also searches `PATH`
for a bare name (`"ls"`). The child gets this process's environment and
current directory.

`opts` (all optional):

| Field | |
|-------|-|
| `stdin`, `stdout`, `stderr` | an fd that becomes the child's fd 0, 1 or 2 (by default it shares this process's) |
| `pgroup` | put the child in process group `pgroup`; `0` makes a new group led by the child |

Returns the child's pid, or `nil, msg, errno` if it could not start (no such
program, not an executable, too many processes).

### `posix.wait([pid [, nohang]])` → pid, exit_code
Waits for the child `pid` (any child with `-1`, the default) to end and
returns its pid and exit code. A process ended by `kill` has exit code
128 + signal; one stopped by Ctrl-C, 130. With `nohang` true it does not
wait: if no child has ended yet it returns just `0`. With no children at all
it fails (`ECHILD`). Wait for every child you start, or it stays in the
process list as `exited` until this process ends.

### `posix.kill(pid [, sig])`
Ends a process (a whole process group if `pid` is negative). There are no
signal handlers: the target stops with exit code 128 + `sig`. `sig` defaults
to 15 (SIGTERM). A process stops at its next terminal read or write; one
that does neither is stopped by force after 2 seconds.

### `posix.getpid()` → pid
This process's pid.

### `posix.setenv(name, value)`, `posix.unsetenv(name)`
Set or remove an environment variable of this process. `os.getenv` reads
them, and children started afterwards inherit them.

## Terminal

### `posix.tcgetattr(fd)` → table
The terminal's settings:

| Field | |
|-------|-|
| `icanon` | line mode: the terminal edits a whole line, `read` returns it at Enter. Off: each key is read as it comes (raw mode) |
| `echo` | typed characters are shown |
| `isig` | Ctrl-C stops the foreground process group |
| `icrnl` | Enter (`\r`) is read as `\n` |
| `vmin`, `vtime` | raw mode only: `vmin` 0 makes `read` return at once, or after `vtime` tenths of a second, even with nothing typed; above 0 it waits for a key |
| `vintr`, `verase`, `veof` | the interrupt, erase and end-of-file characters (Ctrl-C, Backspace, Ctrl-D) |

### `posix.tcsetattr(fd, t [, when])`
Changes the settings. Only the fields present in `t` change, so
`posix.tcsetattr(0, {echo = false})` turns echo off and keeps the rest.
`when` is `"now"` (default), `"drain"` (after pending output) or `"flush"`
(also drop typed input not read yet). Save the table from `tcgetattr` and
pass it back to restore.

```lua
local saved = posix.tcgetattr(0)
posix.tcsetattr(0, {icanon = false, echo = false, vmin = 1})
local key = posix.read(0, 1)            -- one key, not shown
posix.tcsetattr(0, saved)
```

### `posix.tcgetpgrp(fd)` → pgid, `posix.tcsetpgrp(fd, pgid)`
Read or set the terminal's foreground process group (the one Ctrl-C stops
and that may read the keyboard).

### `posix.winsize(fd)` → rows, columns
The terminal's size in character cells.

### `posix.openpty([rows, cols])` → master, slave
Opens a pseudo-terminal pair, both `posix.fd`. With `rows` and `cols` (integers
of at least 1) the slave starts with that window size; without, no size is set.
The slave behaves like the serial terminal (echo, line editing, Ctrl-C); the
master reads what the slave wrote and writes what it reads. See
[`pty.md`](../posix/pty.md).

## Random bytes

### `posix.getentropy(n)` → string
`n` bytes from the hardware random number generator, `n` from 0 to 256 (more
gives `nil, message, EINVAL`; a negative `n` raises). Truly random while Wi-Fi
is on; see [`unistd.md`](../posix/unistd.md).

## Time

### `posix.sleep(seconds)`
Pauses this process, without using the CPU. Fractions work
(`posix.sleep(0.25)`).

### `posix.clock_gettime()` → seconds, nanoseconds
The current time, finer than `os.time()`.

### `posix.clock_settime(seconds [, nanoseconds])`
Sets the system clock, and the board's clock chip with it (it keeps the time
while the board is off). Affects the whole machine.

---

## Waiting

### `posix.poll(fds [, timeout])` → count
Waits until one of the descriptors is ready, as in luaposix. `fds` is
`{ [fd] = { events = { IN = true, OUT = true } }, ... }` (an fd is a `posix.fd`
or an integer), and each entry gets a `revents` table (`{ IN = true }`,
`{ HUP = true }`...). `timeout` is in **seconds** like `posix.sleep`'s (`nil`:
no limit; `0`: just look). Returns how many descriptors are ready (0: timed out).
See [poll.h](../posix/poll.md).

## Message queues

See [mqueue.h](../posix/mqueue.md) and the [`mq`](../../user/apps/shell/mq.md)
command. A queue is a `posix.fd`.

### `posix.mq_open(name, flags [, maxmsg, msgsize])` → fd
Opens a queue. `flags` is made of letters: `r` receive, `w` send (both: `rw`),
`c` create if missing, `x` fail if it exists, `n` do not wait (`O_NONBLOCK`).
`maxmsg` and `msgsize` size a queue that `c` creates (default 10 messages of
1024 bytes).

### `posix.mq_send(fd, s [, timeout])` → true
Sends `s`. Waits for room, or up to `timeout` seconds (then fails with `ETIMEDOUT`).
A `timeout` below 0 or over 1e9 seconds raises (also for `mq_receive`).

### `posix.mq_receive(fd [, timeout])` → string
The oldest message. Waits for one, or up to `timeout` seconds (then `ETIMEDOUT`).

### `posix.mq_getattr(fd)` → table
`{ maxmsg =, msgsize =, curmsgs =, nonblock = }`.

### `posix.mq_unlink(name)`, `posix.mq_close(fd)`
Removes the name (holders keep the queue); closes the descriptor.

## Example

```lua
local posix = require "posix"

local r, w = posix.pipe()
local pid = assert(posix.spawnp({ "ls", "/sys" }, { stdout = w }))
w:close()                               -- or r never sees end of file
local out = {}
repeat
  local chunk = r:read()
  out[#out + 1] = chunk
until chunk == ""
r:close()
local _, code = posix.wait(pid)
print("ls exited with " .. code .. ":\n" .. table.concat(out))
```

The module's tests, which show every call in use, are in
`programs/tests/syscalls.lua` (`lua /sd/tests/syscalls.lua`, run from `/sd`).
