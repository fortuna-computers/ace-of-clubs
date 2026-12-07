# Lua system modules: `posix` and `ace`

Two C modules built into the ROM disk (`/bin/lualib/posix.so`,
`/bin/lualib/ace.so`) give Lua programs the operating system's calls:

- **`posix`**: the standard (POSIX) calls that Lua's own `io` and `os`
  libraries lack: file descriptors, directories, `stat`, pipes, processes,
  the terminal and the clock.
- **`ace`**: the system's own calls: processes as `ps` shows them, mounts and
  the SD card, the terminal on screen, the graphics card, kshell.

```lua
local posix = require "posix"
local ace = require "ace"
```

What Lua already does is not repeated: use `io.open`/`io.lines` for files as
streams, `os.remove`, `os.rename`, `os.getenv`, `os.time`, `os.date`,
`os.clock`, `os.execute` and `os.exit`. Calls that do nothing on this system
(`chmod`, `chown`, `umask`, `symlink`, `signal`...) are left out, and so is
`lstat` (FAT has no links, so it would equal `stat`).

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

# `posix`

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
There are no permissions yet, so any existing file passes every mode, even
`"w"` on `/bin` (the write itself then fails with `EROFS`).

### `posix.utime(path [, mtime])`
Sets the modification time to `mtime` (seconds since 1970), or to now.

## Processes

### `posix.spawn(argv [, opts])` → pid
### `posix.spawnp(argv [, opts])` → pid
Starts a program as a new process, running beside this one. `argv` is a list
of strings: `argv[1]` is the program, the rest its arguments (at most 63
strings). `spawn` needs a path (`"/bin/ls"`); `spawnp` also searches `PATH`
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

# `ace`

Calls that act on the whole machine (marked **machine-wide**) affect every
process, not just this one.

## Processes

### `ace.ps()` → list
One table per process (at most 16 exist at once), ended ones not yet waited
for included:

| Field | |
|-------|-|
| `pid`, `parent`, `pgid` | its id, its parent's (0: the kernel), its process group |
| `name` | the program's name (up to 15 characters) |
| `state` | `"running"`, `"exited"` (ended by itself) or `"killed"` (by `kill` or Ctrl-C) |
| `exit_code` | once it has ended |
| `mem_psram`, `mem_fast` | bytes it uses in PSRAM (code and `malloc`) and in the chip's internal RAM |

## Terminal, screen and kshell

### `ace.tty_is_shown([fd])` → boolean
Whether the terminal on `fd` (an integer, 1 by default) is the one on the
screen. It is not while kshell has the screen; writing to it then waits until
it is shown again.

### `ace.kshell()`
Hands the screen and keyboard to kshell, the kernel's monitor; returns when
you leave it. The same as pressing the BOOT button.

### `ace.gpu_terminal_mode()`
Puts the graphics card back in text-terminal mode, whatever mode a program
left it in. Text sent in the next 100 ms is lost. Fails (`EIO`) with no card
or no answer. **Machine-wide.**

## Volumes and the SD card

### `ace.mounts()` → list
The mounted volumes (`/bin` included), in path order:

| Field | |
|-------|-|
| `path` | `"/bin"`, `"/sd"`, `"/sd2"`... |
| `slot` | partition slot on the card (1–4); 0 for a card with no partition table; -1 for `/bin` |
| `type` | `"FAT12"`, `"FAT16"`, `"FAT32"` or `"ROM"` |
| `size`, `free` | bytes (`free` is 0 for `/bin`) |
| `read_only` | boolean |

### `ace.mount()`
Starts the card and mounts every FAT partition on it (`/sd`, `/sd2`...).
Errors: `ENODEV` no card, `EBUSY` already mounted, `EINVAL` no FAT partition,
`EIO` card error. **Machine-wide.**

### `ace.eject([force])`
Unmounts the card so it can be removed. Fails with `EBUSY` while files are
open on it, unless `force` is true: then those files are closed first, and
their owners' handles stop working. **Machine-wide.**

### `ace.open_files()` → count
How many files are open on the card, by any process.

### `ace.format()`
**Erases the card**: unmounts it (as a forced eject) and writes a new
partition table with one FAT32 partition over the whole card. It does not
mount it again; call `ace.mount()`. **Machine-wide.**

### `ace.partitions()` → list
The card's partition table: four entries for a card with a partition table
(empty slots included), one for a card without:

| Field | |
|-------|-|
| `slot` | 1–4; 0 for a card with no partition table |
| `type` | partition type byte (`0x0C` = FAT32; 0 with no table) |
| `start`, `count` | first sector and number of sectors (512 bytes each) |
| `skip` | `nil` if it is a FAT partition that mounts, else why not: `"empty"`, `"not FAT"`, `"outside the disk"` |

### `ace.sd_present()` → boolean
Whether a card is in the slot.

### `ace.sd_info()` → table
The card's identity: `type` (`"SDSC"` or `"SDHC/SDXC"`), `sectors`, `size`
(bytes), `freq_khz` (bus clock in use), `manufacturer`, `oem`, `name`
(e.g. `"SD32G"`), `revision` (BCD: `0x10` is 1.0), `serial`, `year`,
`month`. Starts the card if needed.

## Paths

### `ace.path_resolve(cwd, path)` → absolute path
Makes `path` absolute against the directory `cwd` and resolves `.` and `..`,
as the kernel does: `ace.path_resolve("/sd/a", "../b/./c")` is `"/sd/b/c"`.
Pure string work: nothing is looked up on disk. Fails (`ENAMETOOLONG`) past
255 bytes.

---

# Example

A small report: processes, volumes, the current folder, and a command's
output read through a pipe.

```lua
local posix = require "posix"
local ace = require "ace"

for _, p in ipairs(ace.ps()) do
  print(string.format("%-4d %-15s %-8s %6d KB", p.pid, p.name, p.state, p.mem_psram // 1024))
end

for _, m in ipairs(ace.mounts()) do
  print(string.format("%-7s %-7s %8d KB free", m.path, m.type, m.free // 1024))
end

for _, name in ipairs(posix.dir()) do
  local st = posix.stat(name)
  if st then print(st.type, st.size, name) end
end

local r, w = posix.pipe()
local pid = assert(posix.spawnp({ "ls", "/bin" }, { stdout = w }))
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

The modules' tests, which show every call in use, are in
`programs/tests/syscalls.lua` (`lua /bin/tests/syscalls.lua`, run from `/sd`).
