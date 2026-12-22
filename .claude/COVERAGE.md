# Board test battery: how to run it, what it covers

The battery (`test/board/`) checks the firmware on the real board from the
PC, through the same UART terminal a user types on. How the runner works and
how to write tests: `test/board/README.md`. This file lists what is checked
and what isn't; the test files named below are all in `test/board/`.

Keep it up to date: when a test file gains or loses a section, change its
entry here.

## Running it

By hand: `test/board/README.md` "Running it by hand".

Not part of the battery: `test/board/soak.py` (16.52) loops scenarios (spawn, files, fetch, sockets, net, threads, images) and checks the internal heap for drift; run it by hand (`test/board/README.md`). The runner also times every command (`out/timing.tsv`, a `time:` summary; `--probe` measures program starts, 16.66a); that is a measurement, not a check.

## What is covered

The numbers are the checks in each file (a `$` line or a Python test
function); the `/sd/tests` programs (the archive `/sys/tests.tgz`, unpacked by the runner, 16.59) run ~200 more checks inside themselves.

### `ramdisk.t`: the RAM drive `/tmp` (14.25a)
- The boot drive (1M, `/` lists `tmp`), `create` over it (EEXIST), files, folders, `mv`, `rm`, an executable run from `/tmp`.
- `delete` with a file open (EBUSY, exit 1), `delete -f`, `no RAM drive`, a second `delete` (exit 0), `create` with bad sizes (EINVAL for 32K and 5M, usage for 1G and abc), 256K, then back to 1M.
- Left out: ENOMEM (needs 8 MB of PSRAM in use), `fs.tmp_size` read at boot (default only), the mode bits beyond `chmod +x`.

### `boot.t`: state after boot (10)
- init started sh; `PATH=/sys`, `HOME=/sd/home`.
- The root holds the `/sys` and `/sd` mounts; `/sd/tests` holds some tens of
  files (counted, not listed, so adding a test program needs no edit here)
  and `hello` and `hello.txt` are there; `/sd/tests.tgz` is byte-identical to `/sys/tests.tgz` (the runner's unpack step ran), the archive lists `tests/hello`, `/sys/demos` holds `uidemo` and `catch`, and `/sys` has its 11 known names (12 entries with `lib`); `/sys` holds the tools, `init`, `sh`, `lua` and `vi`; `which`
  finds them.
- A ROM program runs and gets its `argv[0]`; a ROM text file reads back.

### `sh.t`: the shell (~95)
- **Words:** spaces, single and double quotes, `\` escapes, joined quotes, an
  empty word; an unclosed quote is an error.
- **Variables:** `NAME=value`, `$X`, `${X}`, inside double quotes, unset
  variables, `unset` (and its error), `set` listing.
- **Exit status:** `$?` after `true`, `false`, a missing command (127), a
  non-program file, a missing path, `sh -c 'exit 7'`.
- **`;` and pipes:** pipelines of up to 4 commands, a long one (`seq 1000`),
  a pipeline's status being the last command's, an empty command in a
  pipeline.
- **Redirections:** `>`, `>>`, `<` (anywhere in the line), a missing file, a
  missing or doubled file name, a write to `/sys`.
- **`sh -c`:** `$0`-`$9`, `${10}`, `$#`, `$@`, `$*`, `shift` and `shift N` (and
  too many), a missing command.
- **Built-ins:** `cd` (absolute, relative, `..`, none = `$HOME`, missing
  directory), `pwd`, `exit` with a bad number, `jobs`, and built-ins refused
  in a pipe.
- **Program lookup:** the current directory first, then `PATH`; `./prog`; a
  broken `PATH`.
- **Aliases:** define and use, list one, options and pipes and `;` inside,
  aliases of aliases, no expansion inside themselves or of quoted words,
  `unalias NAME` and `-a`, missing names, bad names.
- **Background:** `&` prints the job and the job runs.
- **Limits and errors:** a 600-character line (over the 512 limit), `| |`,
  `&&&`, `NAME=value cmd` (not supported yet).

### `sbase.t`: the sbase tools (~95)
Every tool shipped in `/sys` is run at least once, usually with its main
options: `echo`, `printf` (formats, widths, precision), `true`, `false`,
`cat`, `head`, `tail` (`-n`, `+N`), `wc`, `sort` (`-r`, `-u`, `-n`), `uniq`
(`-c`, `-d`), `cut` (`-d -f`, `-c`), `tr` (ranges, `-d`, `-s`), `grep`
(`-c -v -n -E -i -l -q -e`, BRE intervals, POSIX classes, errors and exit
codes), `sed` (`s///g`, `s///N`, `-n`, `p`, `d`, `q`, `$`, `-E` groups),
`seq` (step, `-s`), `basename`, `dirname`, `tee`, `od`, `cmp`, `strings`,
`test` and `[` (files, strings, numbers, `!`), `env` (`VAR=x cmd`, `-i`, exit
status), `printenv`, `which`, `date` (format and default output), `sleep`,
`touch` (`-t`), `cp` (`-r`), `mv` (rename, into a directory), `rm` (`-r`,
`-f`), `mkdir` (`-p`), `rmdir` (non-empty), `ls` (`-l -R -a -d`, `NO_COLOR`),
`find` (`-name -type`, `-exec ;` and `+`), `xargs` (`-n`), `du` (`-s`, `-k`).

### `gzip.t`: gzip and gunzip (35)
Reads a file made by GNU gzip; round trips (`gzip f`/`gunzip f.gz`, `-k`, `-c`, stdin to stdout, an empty file, a 1 MB file at `-1` and `-9`, the `-9` result smaller); name rules (`.gz` exists, `-f`, `.gz` suffix, unknown suffix, `.tgz` to `.tar`); errors (not gzip, truncated: no output left); `-cdf` on a plain file; two files with one missing; usage; the terminal refusal (the battery's stdout is a tty). Left out: corrupt data in the middle of a stream (zlib's own message), multi-member files, `tar -z` (3.15b).

### `fs.t`: file systems (~40)
- `mkdir -p` through the `/sd` mount point, and `mkdir` of an existing
  mount point.
- `/sys` is read-only: create, remove, `touch` and `mkdir` refused, reads
  and `cd` work; `cat` of a directory fails.
- Compressed files on `/sys` (16.61, `tests/zipped.txt`, 36 KB): `wc -c`, `ls -l` size, `sed`/`tail`/`head` (reads near the end), two `cat`s in a row (buffers freed), the doc page `README.md`, `cp` + `cmp`. Inflate errors (`EIO`, `ENOMEM`) cannot be provoked: review only. Hand check: open a few Help pages, follow links, they look as before.
- Paths: `..`, `.`, repeated slashes, relative paths from `/`, `..` past the
  root.
- Files: a 108 KB file and a 276 KB binary copied and compared; append,
  overwrite, empty files.
- `rename` replacing a file, moving into a directory; `rm` of a directory and
  `rmdir` of a missing one refused.
- Names: spaces, UTF-8 (`ação.txt`, `日本`), 99 characters, FAT's case
  insensitivity.
- A 12-level tree (`find`, `du`, `rm -r`), 150 files in one directory.

### `programs.t`: kernel test programs and processes (~25)
- `reboot -h` and `halt -h` print their usage (exit 2); the real runs are in `test_destructive.py`.
- `/sd/tests/fdtest`, `pipetest` (66 checks, with `O_NONBLOCK` on each pipe end: `EAGAIN` empty and full, partial write, flags per end, shared by `dup`; 18.14.1), `acetest`, `dltest` (also run from
  their own directory) end with "0 failed". Between them they check fds,
  streams, the fd limit, cwd, pipes, `kill()`, `ace_*` calls and `dlopen`.
  `dltest` also checks shared libraries (16.58a): calls into `libdltest.so.1`, its
  own copy per process (`dltest child`), a library needing a library, a module
  sharing the program's copy, a module needing a missing library (`dlerror`).
- `/sd/tests/dlmissing` (needs a library not in `/sys/lib`) does not start:
  `no such file`, 127.
- Exit codes the kernel sets: 141 (write to a pipe nobody reads), 134 (bad
  `free`); a program that leaks memory and an open file ends cleanly; a
  program leaving a file open.
- stdin from a file and from a pipe, arguments with spaces, a usage error.
- A 7-command pipeline, two background jobs at once, `sh` nested three deep,
  `jobs` listing a running job.

### `bt.t`: the wait helper (16.65d, ~26)
- `bt.lua` usage errors (exit 2), timeouts naming what they waited for, `wait-file` with and without text, `spawn`/`wait-exit`/`stop`, `wait-port` against `ftpserv.lua`. Window commands are covered by `wm.t` and `notepad.t`.

### `crash.t`: crash isolation (~15)
- `/sd/tests/crash MODE` for each fault: NULL load and store, call to NULL,
  jump into data, illegal instruction, divide by zero, a byte load from ROM
  code (LoadStoreError), `strlen(NULL)` (a fault inside a ROM C function),
  a fault four calls deep. Each gives its exit code (139/132/136/135) and
  sh's message.
- A faulted program's open file is flushed and closed; the faulting command
  in a pipeline (first and last), and as a background job (sh's notice).
- Left out: unaligned access (the S3 does it in hardware, no fault); a fault
  in kernel code still panicking (it restarts the board; checked by hand
  with `fdtest` in `/sys`); the backtrace lines on the debug console
  (checked by hand); faults in a `dlopen`ed module.

### `threads.t`: threads (7)
- `/sd/tests/threadtest` ends with "0 failed" (180 checks): create/join and
  exit values, `pthread_self`/`equal`, join errors (self, unknown, twice),
  detach before and after the end, the 8-per-process limit (pthreads and
  C11), a mutex counter with 6 threads on both cores, recursive and
  errorcheck mutexes, trylock/timedlock/unlock from another thread, bad
  handles, condition-variable ping-pong, broadcast, timed waits,
  `pthread_once` racing, keys and destructors, the key limit, a 64 KB stack
  attribute, ENOTSUP calls, all of C11 `<threads.h>`, and 4 threads
  printing to one stdout (no line torn).
- How a process with threads ends: a worker's `exit(7)`, main's
  `thrd_exit` (the process waits for its worker, exit 0), a fault in a
  worker (139), main returning while a worker spins (force-stop, exit 3),
  `kill` on 3 spinning threads (137; `ace.ps()` counted 4 threads, and the
  process is gone after).
- `test_terminal.py` adds Ctrl-C on a program with 3 spinning threads (130,
  within 4 s).
- Left out: the 64-thread system limit (needs 8 processes with 8 threads);
  a thread blocked in a terminal read when another ends the process; the
  force-stop log lines (checked by hand on the debug console); one thread
  closing an fd another uses (see OPEN_QUESTIONS); `thread_local` refused
  at load (checked by hand).

### `ipc.t`: message queues (16)
- `/sd/tests/mqtest` ends with "0 failed" (~75 checks): `mq_open`'s rules
  (ENOENT, O_EXCL, bad and long names, sizes over the caps), default and
  asked sizes, FIFO order, an empty message, full/empty with O_NONBLOCK,
  EMSGSIZE both ways, priority 1 refused, `mq_notify` ENOSYS, read/write
  as one message, `mq_setattr`, a timed receive timing out (~300 ms) and a
  past deadline that need not wait, access modes, `/mq` (stat size =
  messages, open refused, unlink), unlink while open, the last close
  freeing a queue, the 32-queue limit (ENOSPC, through a chain of
  processes), a child talking by name, a queue as a child's stdin, a
  crashed holder freeing its queue, a thread's send waking a receiver.
- The `mq` command (`recv` in the background, `send` from words and stdin,
  `info`, a message over the size, a timeout), `ls /` listing `mq`, a
  blocked receiver killed (143) and its queue gone, Lua's `posix.mq_*`.
- Left out: Ctrl-C on a blocked receive (kill takes the same path); two
  receivers on one queue; 8 KB messages; a queue held across a kshell
  session.

### `poll.t`: poll and select (6)
- `/sd/tests/polltest` ends with "0 failed" (~75 checks): pipes (empty
  with timeouts 0 and 50 ms, data, `POLLRDNORM`, room under and at 512
  bytes, `POLLHUP` with and without data, `POLLERR`), queues per access
  mode (empty, a message, full), a regular file always ready, `POLLPRI`
  never, negative fd skipped, closed fd `POLLNVAL`, `poll(NULL, 0, t)` as a
  sleep, 65 entries EINVAL; `select` (ready and not, a 50 ms timeout, a
  hung-up pipe readable, a closed fd and one past the table EBADF, bad
  `nfds` and `tv_usec` EINVAL); wake-ups (a thread's pipe write and queue
  send end a poll within 70 ms, two threads polling one pipe both wake).
- `polltest wait` on stdin and a queue woken by a send from another
  process; `mq recv` on two queues and its timeout; Lua's `posix.poll`.
- In `test_terminal.py`: a poll on stdin woken by typing; Ctrl-C ending a
  poll at once (130).
- Left out: the 64-poller
  fallback; vi's `poll` (only through `test_vi.py` running vi at all).

### `sock.t`: sockets (3)
- `/sd/tests/socktest` ends with "0 failed" (217 checks, loopback only):
  TCP on 127.0.0.1 (a port of the system's choice, `getsockname`/
  `getpeername`, an address length of `sockaddr_storage`'s, `TCP_NODELAY`,
  `SO_TYPE`, `send`/`recv` and `read`/`write`, `MSG_PEEK`, `MSG_WAITALL`
  across two sends, `shutdown(SHUT_WR)`, close seen as end of stream, a
  write to a closed peer failing with no SIGPIPE); 64 KB from a thread
  (pattern checked; ~90 ms); a refused connect (`ECONNREFUSED`); a
  non-blocking connect (`EINPROGRESS`, `POLLOUT`, `SO_ERROR` 0); UDP on
  127.0.0.1 and `::1` (boundaries, `recvfrom`'s address, a connected UDP
  socket, `sendmsg`/`recvmsg` with two pieces); TCP on `::1`; an ICMP echo
  through a raw socket; `O_NONBLOCK` by `fcntl`, `FIONBIO`, `SOCK_NONBLOCK`
  and `MSG_DONTWAIT` (`EAGAIN`); `FIONREAD`; `SO_RCVTIMEO` 200 ms
  (`EAGAIN`, timed); `poll` and `select` on a socket and a pipe (timeout,
  each waking it, writability); a process blocked in `accept` killed (137)
  and one in `recv` (143) within 300 ms, the port bindable after; a socket
  as `upper`'s stdin and stdout; the 16-socket limit (`ENFILE`, through a
  chain of processes) and all freed after; `getaddrinfo` (numbers,
  `::1`, `localhost` with `AI_CANONNAME`, `AI_PASSIVE`, `AI_NUMERICHOST`
  refusing a name, a service name, a bad family), `gai_strerror`,
  `getnameinfo` (numeric, too small, `NI_NAMEREQD`, IPv6),
  `gethostbyname` of a number; `inet_pton`/`ntop`/`addr`/`aton`/`ntoa`
  and bad input; `ENOTSOCK`, `EBADF`, `EAFNOSUPPORT`, `ESPIPE`,
  `S_IFSOCK`, `isatty`, a short address, `TIOCGWINSZ` on a socket; `fcntl`
  (`F_DUPFD`, `F_GETFD`/`F_SETFD`, `F_GETFL`, unknown command, bad fd) on a
  pipe and a temporary file; `dup` sharing a position, a socket kept by
  its copy; `dup2` (onto an open fd, onto itself, bad fds, onto stdout
  with `printf` following it and back).
- `socktest resolve` of `localhost` and `::1`.
- In `test_terminal.py`: Ctrl-C ending `socktest accept` and `socktest
  recv` within 1 s (130).
- Left out: anything off the board (a real network is tried by hand:
  `socktest get`, `socktest resolve NAME`); DNS failing with no network;
  `SO_SNDTIMEO`; a send filling the peer's window; IPv6 raw sockets;
  options other than `SO_REUSEADDR`, `TCP_NODELAY`, `SO_TYPE`, `SO_ERROR`;
  a socket shared by two threads.

### `service.t`: services and the `service` command (3.14)
- A service defined with `config set services.bt-NAME`: start, status (state, pid, command), the log's last line, start of a running one (exit 1), stop (stopped, exit 143), restart; the list line and header; a quick crash twice ends `failed` (restarts 1, exit 1) and `start` clears it; exit 0 stays stopped; a 3 s run ending 1 restarts at once; unknown service (exit 1), bad verb and missing name (exit 2); a log over 64 KB rotated to `.log.1`. Left out: `init.services` starting at boot (needs a reboot: by hand), no SD card (output on the serial terminal).

### `config.t`: settings (25)
- `/sys/etc/system.conf` is there; `config get` of an unset key (exit 1);
  `config set`/`get`/list with a value holding spaces, `#` and `;`; a
  second key and a replaced value under one `[bt]` header; unset (twice:
  the second is a no-op); a value with a leading space and a bad name
  refused (EINVAL), a missing dot and no arguments (usage, exit 2); a
  file edited by hand (a comment, a bad line, `#` and `;` in a value):
  read, then rewritten with the comment and bad line kept; Lua
  `ace.config_set/get/has/unset/entries`, a default, a value with a line
  break refused. Uses the `[bt]` section only; the card's own
  `/sd/etc/system.conf` is saved first and put back at the end.
- Left out: a set with no card (ENODEV); a file over 16 KB; a key set in
  `/sys/etc` (it ships with none: the merge order is in the host tests);
  a power cut mid-write.

### `i2c.t`: I2C bus (14)
- The `i2c` command over `<ace/i2c.h>`: `scan` lists the DS1307 (68; only its line is checked, since phantom devices at 0x32/0x34 show up with the UART noise);
  reads and writes to 0x68 refused (EACCES); an empty address (0x40) gives
  ENXIO for reads, writes, register reads, at 10 and 400 kHz; reserved
  addresses (0x00, 0x78) EINVAL; bad speed, count, byte, address refused
  by the command (exit 2). The clock set to its own time through Lua
  (`clock_settime`, a DS1307 write on the shared bus) and read back.
- Left out: a successful program transfer (no device besides the kernel's
  clock), a scan with more than one device, clock stretching (ETIMEDOUT),
  two programs on the bus at once.

### `wifi.t`: Wi-Fi (13)
- `/sd/tests/wifitest` (58 checks): status fields filled and terminated,
  NULL status EINVAL; connect refuses a NULL, empty or 33-byte SSID and a
  7- or 64-byte password (EINVAL); scan (retried while EBUSY) returns
  networks strongest first, channels 1..14; off → OFF, scan ENETDOWN,
  `wifi.enabled` = no; on → not OFF, `wifi.enabled` = yes; Wi-Fi left as
  found. The built-in `wifi.hostname`; the `wifi` command (status lines, off/on and
  the setting, scan refused while off, a short password, `echo 0 | wifi connect`, usage); Lua `ace.wifi_status`, `wifi_scan`, `wifi_connect` EINVAL,
  `wifi_off`/`wifi_on`. The card's `system.conf` is saved and put back.
- Left out: connecting (needs a password; `wifi connect SSID PASS` by hand), a
  wrong password giving up, reconnecting after the link drops, a scan
  killed while it waits, no SD card (on/off → ENOENT).

### `ping.t`: ping (~12)
- Loopback, IPv4 and IPv6: header, per-reply lines, statistics, rtt line, sizes 0 and
  1472, stdin not a terminal, usage errors (exit 2), an unknown name. Ctrl-C with
  statistics and the terminal restored: `test_terminal.py`.
- Left out: losses and errors with Wi-Fi down, duplicates, a corrupted payload (host
  test only), real hosts (by hand).

### `net.t`: nc and host (~15)
- Loopback: TCP both ways, a ~70 KB transfer (`cmp`), IPv6, UDP, `-z` (one port, a
  range), refused, `-v` lines, usage, unknown names, `host` on numbers.
- Left out: `-w` timing against a silent host, the dual-stack listener, real hosts.

### `luasocket.t`: LuaSocket (~8)
- `/sys/lualib` layout, and `/sd/tests/luasocket.lua` (58 checks): load every module;
  TCP, 64 KB both ways, shutdown, refused; timeouts and partial results; select; UDP;
  IPv6; DNS without a network; url/mime/ltn12; `socket.http` against a second `lua`
  (Content-Length and chunked); collector closing sockets.
- Left out: Ctrl-C in `receive`, ftp/smtp beyond loading, a real network (by hand).

### `lua.t`: Lua 5.5.1 (~30)
- `ace.reboot` and `ace.halt` exist (they are not called).
- Version, arithmetic and integer/float types, strings and `string.format`,
  tables, `gsub`, `utf8`, coroutines, `pcall`/`error`, an uncaught error's
  exit status, 50 000 strings (memory and GC).
- `os.time`, `os.clock`, `os.getenv`, `os.date`; `io.open`/`io.lines`, error
  results, `io.tmpfile`, `os.remove`, `os.rename`.
- `os.execute` (exit code), scripts with arguments and `os.exit`, a syntax
  error in a script, reading stdin, `lua -`.
- `/sd/tests/dltest.lua` (C modules through `require`), `require` of a Lua
  file, a missing module.
- `/sd/tests/syscalls.lua` (100 checks of the `posix` and `ace` modules: fds, nonblock, dup, openpty, getentropy, fsync, audio (skipped without it) and I2C,
  dirs, pipes, spawn/wait/kill, termios, clock, ps, mounts, SD info), the
  modules in `/sys/lualib`. Not checked: `ace.eject`/`mount`/`format`/`kshell`,
  `posix.clock_settime`, `tcsetpgrp`.

### `ntp.t`: NTP (~15)
- No network needed: built-in settings; no offset and a bad offset (both UTC, NTP not waiting for it), a good offset (-03:00 and +05:30: `os.date` vs `!` differ by the offset), off, a bad interval falling back to 3600; usage; Lua `ace.ntp_status`/`ntp_sync`. `/sd/etc/system.conf` is saved and put back.
- Left out: a real NTP server (by hand), the periodic sync, the sync on a new address, a backward step.

### `telnet.t`: telnet (11)
- Loopback, `nc -l` as the server: a plain service, Enter as CR LF and no Telnet bytes sent unasked, negotiation (TTYPE, NAWS, SGA, an unknown option), usage and errors. The protocol itself: 46 host checks.
- Left out: raw mode (after WILL ECHO), Ctrl-] in both modes, NAWS after a font change, real servers (by hand).

### `httpd.t`: the HTTP file server (8.6b)
- On loopback with `fetch`: usage and setup errors, GET/HEAD of files and folder listings, Basic auth (missing at once, wrong after 2 s), error answers, PUT (create 201, replace 204, refused), MKCOL, MOVE, DELETE of a three-level tree, the page's script and body attributes, an upload cut short (the old file stays, no `.part`), the log. Host tests cover the request parser, paths, listing and LAN filter.
- Left out: the LAN filter on a real LAN, a browser (by hand, below), a refused 2 MB PUT without `Expect` (checked once by hand: full 403 through CONN_DRAIN).

### `fetch.t`: fetch (67)
- Loopback, `nc -l` as the server: plain GET, no scheme or path, chunked and read-to-close bodies, `-o`/`-O` and a 64 KB body, `-i -I -v`, `-d -X -H`, `-f`, `-L` (303 turns POST into GET; a loop stops), truncated bodies, errors and usage, a non-HTTP server, an unwritable output.
- Left out: a timeout (there is none), real servers (https: `tls.t`, `test_tls.py`).

### `ftp.t`: ftp and the FTP library (17.2b, 40)
- Loopback against `/sd/tests/ftpserv.lua` (`-once`, one port per case): get byte-exact (70 KB) and to stdout, MLSD / LIST / DOS listings, `-l`, the PASV fallback, a folder URL without its slash, upload to a file and to a folder URL, errors (missing file, user refused with 530, refused port, `-drop` removing the partial file), usage, and the prompt scripted from a file (open, cd, pwd, ls, mkdir, put, rename, size, get, rm, rmdir, close, not connected, last status).
- Left out: a real server over Wi-Fi, the password prompt hiding input, the progress meter (the battery's terminal is a tty, so cases use `-q`), `-v` output, stalls (`-slow`, the idle timeout: host-tested in the library).

### `gopher.t`: gopher -p (21)
- Loopback, `nc -l` as the server: a menu (labels, URLs, the dot line), text with unescaped dots, search (selector TAB query), a binary unchanged, usage and errors.
- Left out: the full-screen browser (by hand: menus, paging, search, download, telnet items, resize, cancelling a slow fetch, non-ASCII text).

### `tls.t` and `test_tls.py`: TLS (task 8.11)
- `tls.t`, no network: `/sd/tests/tlstest` on loopback (errno cases, handshakes failing against plain-text servers, the handshake timeout) and fetch's https errors against `nc`: not TLS, the CA file, usage, `-k`/`--cacert` meaning nothing to http.
- `test_tls.py`, a Python TLS server on the Pi over Wi-Fi (skipped without Wi-Fi or a route to the Pi): verified fetch with `--cacert`, unknown CA, `-k`, another host, expired, TLS 1.2 only, `fetch -v` lines, a 256 KB body, the 8-session limit (ENFILE, against a silent TCP server: on loopback it would need 17 lwIP sockets). Its `test_lua_*` cases cover Lua `ssl`.
- Left out: a handshake on a program's default 8 KB stack.

### `luasec.t`: Lua `ssl` (~5)
- `/sys/lualib` layout and `/sd/tests/luasec.lua` on loopback: argument checks, refused and failed handshakes, the handshake timeout, `socket.http` routed to `ssl.https`. Real handshakes: `test_tls.py`. `lua.t` and `luasocket.t` list `ssl` and `ssl.lua` too.
- Left out: a scheme-changing redirect keeping `cafile`/`verify`.

### `vterm.t`: libvterm (13)
- `/sd/tests/vtdump` on the board: text and line breaks, cursor position, clear and move, wrap and scroll, a wide UTF-8 character, `-a` pen runs (palette and RGB colors, bold, underline), a 50x160 screen, `-m` printing a memory figure, usage errors (exit 2). Escape-sequence behavior is host-tested (`sdk/vterm/test/`).
- Left out: replies (DA, DSR; vtdump discards them), alternate screen and resize on the board.

### `pty.t`: pseudo-terminals (task 15.3)
- `/sd/tests/ptytest` (~100 checks) on the board: `openpty` on both sides, echo and line editing, Ctrl-C and Ctrl-D, window size, hang-up both ways, flow control, the 8-pty limit, `sh` on a pty, no child left behind (`ace_proc_list`). Then the UART terminal still answers `echo`. Ring buffer on the host (`test_pty_ring`).
- Left out: `TIOCSWINSZ` on the UART, a flood on the mirror, controlling-terminal behavior (none exists).

### `term.t`: GUI terminal (task 9.3a; skipped without the card)
- `term` against the real WM and card: usage error (exit 2), no WM (exit 1), a command that ends (its status becomes term's: 0, 7, 127 for a missing command; the window goes with it, `wm list` shows none), term killed while a command runs (the pty hangs up: the command is gone), the WM refused nothing (its log), then the card is back in terminal mode.
- Left out: typing, colors, `vi` inside, resize, selection, scrollback, the wheel and mouse reports (the widget is host-tested in `sdk/ui/test/test_ui_term.c`; the rest by hand).

### `files.t`: file manager (task 9.9c; skipped without the card)
- `files`: usage error (exit 2), no WM (exit 1), a folder that doesn't exist (exit 1), a window titled "/sys - File Manager" in `wm list`, the no-argument start in `$HOME` ("/sd/home - File Manager"), gone when the program is killed, the WM refused nothing (its log), then the card is back in terminal mode.
- Left out (by hand): the tree (sys and sd as roots, lazy expansion, an empty folder losing its [+]); a click, Enter or double-click on a folder entering it, Backspace and F5; Open on a `.txt` (Notepad once it exists; a double-click on one reset the board by a stack overflow, 18.18.1), an ELF (term) and a binary (error box about hexedit until 9.16); New Folder, Rename and Delete in `/sd` (Delete with a confirmation, a folder with files, the status bar note), all greyed in `/sys` and `/`; the context menus on rows, empty list area and tree nodes; and (9.9d) the whole plan's by-hand list: Copy/Paste (twice, into the same folder gives "Copy of"), Cut/Paste (instant on one volume), a cross-volume copy of ~200 KB showing the progress dialog and Cancel leaving no partial file, Yes/No/Cancel on a name clash, drags onto a tree folder, a folder row, with Ctrl and Shift, refused over `/sys`, onto itself and into its own subfolder, Esc during a drag. The path rules, open table, clipboard and copy/move/delete engine are host-tested (`programs/files/test/test_files.c`).

### `pixed.t`: pixel editor (task 9.10b; skipped without the card)
- `pixed`: usage error (exit 2), no WM (exit 1), a window titled "Untitled - Pixel Editor", "px.fvb - Pixel Editor" for a file that does not exist yet (the file is not created), gone when the program is killed, the WM refused nothing (its log).
- Left out (by hand): every tool with both buttons (pencil drag fast: no gaps; line and rectangle rubber band; fill inside a ring; Pick); undo/redo of each; zoom keeping the center, grid on/off, scroll bars and the wheel (Shift: sideways); transparency set/none and the checkerboard; Canvas Size grow/shrink and undo; flips; Clear; New with a bad size; Save/Open round trip, raw and RLE (a flat and a noisy image), Save As adding `.fvb`; the unsaved prompt on close, New, Open; a bad file (`echo hi > x.fvb`) giving an error box; the preview after kshell (UI_LOST); a saved file on the card (`uidemo` image); the file manager opening `.fvb`; Start menu Accessories entry; 9.10c: save `/sd/a.fvb.gz`, `gunzip -k /sd/a.fvb.gz`, open `/sd/a.fvb` (same image), reopen the `.gz` from the dialog (filter `FVB images`), the file manager opening `.fvb.gz` in pixed. The core is host-tested (`programs/pixed/test/test_pixed.c`).

### `calc.t`: calculator (task 9.4c; skipped without the card)
- `calc`: usage error (exit 2), no WM (exit 1), a window titled "Calculator" in `wm list` in Standard and with `-p` in Programmer, gone when the program is killed, the WM refused nothing (its log), then the card is back in terminal mode.
- Left out: the buttons, the keyboard and the View menu switch (by hand: `2 + 3 * 4 =` gives 20 in Standard and 14 in Programmer; width, sign and base changes with an expression pending; a 64-bit BIN value fitting; the greyed digits; Start menu Accessories). The engines are host-tested (`programs/calc/test/test_calc_std.c`, `test_calc_prog.c`).

### `ftpwin.t`: FTP window (task 17.2c; skipped without the card)
- `ftpwin`: usage (exit 2), a bad URL (exit 2 with the message), no WM (exit 1); with the WM and `ftpserv.lua` on loopback: a window titled "127.0.0.1 - FTP" once connected, the log line `ftpwin: LIST /sub: 2 entries`, the server's LOG has the `MLSD /sub`, config `ftp.host`, gone with the program; a refused port: the window stays titled "FTP" and the log has the CONNECT error; the WM refused nothing. Host: `test_ftp_job` (worker against a fake server thread: connect, list, GET, PUT, failure text, cancel of a stalled LIST and a backed-up PUT in under 1 s, reconnect after a cancel, refused port), `test_ftp_pane` (sort, row text, paths, local listing), `test_ftp_queue`, `test_ftp_walk` (a three-level tree in depth-first order, links skipped and counted, depth limit, a failing callback); `test_ftp_job` also runs DELE, RMD and RENAME.
- Left out (by hand): the look of both panes (Name and Size only, Name not cut short: 17.2g) and the buttons between them; resizing the split; the Connect dialog (fields, bad port, password focused for a URL with a user); browsing a real server; Stop during a slow listing; a double click on a link; **transfers (17.2c2)**: `>` and `<` enabled only with selected files, a download and an upload byte-exact (`cmp`), several files with the `(2 of 5)` status line and the summary, Yes/No/Cancel on an existing target, Stop deleting the partial download, the server dropping a transfer (`ftpserv.lua -drop`), a refused remote browse during a transfer, quitting during a transfer; **folders, operations and drag and drop (17.2c3)**: a folder tree downloaded and uploaded (`diff -r` against the server's folder; the board checked it once by hand through a temporary hook: 4 files, nested folders, byte-exact both ways), Scanning status and Stop during a scan, `Yes` to a replace inside a merged folder, links skipped count, New Folder, Rename (a name with `/` refused), Delete of files and of a folder with files (and Stop in the middle), the right-click menu, dragging both ways, dropping on a folder row and on the pane, `..` not draggable, the dim menu items. The battery cannot click or press keys in a window, so none of this is driven. **Opening files (17.2h2)**, by hand: a remote `.txt` opens in notepad from `/tmp/ftpwin`; a local `.md` opens in mdview; a remote file over 1 MB asks first; a file bigger than the free space is refused with the Download hint; Stop during the download opens nothing and leaves no partial file; a double click while busy says "Busy"; restarting ftpwin empties `/tmp/ftpwin`. Host: `fp_open_check`, an `FQ_OPEN` item in `test_ftp_queue`. **Bookmarks (17.2e2)**: `ftpwin.t` writes a `.ftp-bookmarks` (a good line, a line without a tab, a bad URL) into `HOME` and starts `ftpwin` on the good server: the window is listed, `LIST /sub` is logged, and the file is unchanged. By hand (17.2i): Add after a user login, reopen it from the menu (no Connect dialog), the file holds the password, Organize with an empty title shows `user@host`. By hand: Add (title and the URL written; anonymous and with a user; port 21 left out), opening a bookmark on the same server (folder only) and on another (reconnect; password dialog for a user), Organize (rename, move, delete, Open), the menu after a restart, 31 bookmarks shows "More...", a busy window refusing a pick, no HOME. `ftpwin.t` failed on a garbled link (the typed line's echo wrong 5 times) in the runs of this task, with Wi-Fi on and with it off; the files before the failing line passed.

### `gopherwin.t`: Gopher window (task 17.1d; skipped without the card)
- `gopherwin`: usage (two arguments, exit 2), a bad URL (exit 2 with the reason), no WM (exit 1); with the WM and `nc -l` on loopback: the window titled `127.0.0.1:5300/1/dir - Gopher`, the request `/dir\r\n` as received, the log line `gopherwin: URL: N bytes`; a refused port: the window stays titled `Gopher` and the log has the error line; the WM refused nothing. Host: `test_gopher_job` (worker against a loopback server thread: PROGRESS then DONE with the bytes, cancel of a stalled fetch in under 1 s, refused port names the host; file mode (17.1e): binary bytes with `\0` and `.\r\n` lines arrive whole, cancel and failure remove the file, an uncreatable path fails at start), `test_gopher_md`.
- Left out (by hand, Checks by hand "Gopher window"): links, Back/Forward, Stop, the toolbar and the look. The battery cannot click or press keys in a window.

### `weather.t`: Weather window (tasks 17.17b-c, 18.14.1; skipped without the card)
- Usage, no WM, the first place's forecast fetched at start from `nc -l` (request, log line, title), a refused port (error line, window stays), `weather.units` default, Settings opening by itself with no places file. 18.14.1: after the answer `wm reload` must leave the window's `.in` queue empty (the window still reads events; it hung on a blocking read of the fetcher's pipe). The file restores `HOME` at its end (later files in the session read it).
- Left out (by hand): the look, switching places, the 7-day list, a real forecast, and a real place search and Add (no server for geocoding in the test).

### `images.t`: image library (task 17.6b; no card needed)
- `imgsmoke -c W H`: usage (exit 2); the five 64x48 fixtures convert to 32x24; a picture that fits stays 64x48; `big.jpg` (800x600) keeps 4:3 at 320x240 and 100x75; a text file gives `error: ...`, exit 1. Host: `sdk/image/test/test_image.c` (decode, EFBIG/EINVAL, alpha, palette, dithering, fit, FVB). The look of the dithering is not checked.

- 16.50b-d: `images.t` also checks the scaled decode on the board fixtures `photo.jpg` (baseline), `photop.jpg` (progressive: a 1/8 preview) and `wide.png` (PNG shrunk while reading); the decoders' arithmetic is in host `test_image` (scales, progressive, gray, limits, PNG against a naive block average, alpha, interlaced, truncated).

### `mdview.t`: Markdown viewer (task 9.11; skipped without the card)
- `mdview`: usage error (exit 2), no WM (exit 1), a window titled "page.md - Viewer", gone when the program is killed, the WM refused nothing (its log). Host: `programs/mdview/test/test_mdview.c` (link classification).
- Left out (by hand): a page with `#anchor` links, a relative `../x.md#sec` link, an `https://` link and a `.png` link (scroll, new window, box, box); `mdview /sys/doc/README.md` (Edit greyed) and a file on `/sd` (Edit starts Notepad, or a box while Notepad is missing); `mdview /sd/missing.md` (error box, Open dialog, Cancel exits 1); `mdview` alone (Open dialog, Cancel exits 0); Ctrl+O, F5 keeping the scroll, resize, Help menu (box until 9.12c); the file manager opening `.md`.

### `help.t`: Help (task 9.12c; skipped without the card)
- `help`: usage error (exit 2), no WM (exit 1), a window titled "Help - Contents", `help user/apps/gui/term.md` titled "Help - term", gone with the program, the WM refused nothing. Host: `programs/help/test/test_help_tree.c`.
- Left out (by hand): click through the tree at three depths, incl. a leaf from a multi-link row (`wifi`): page and title follow; a link between pages (gui README to `term.md`): node selected and branch opened; an `#anchor` link then Back (scroll restored); Back, Back, Forward; a new link after Back greys Forward; a link out of `doc/` (`https://`, `../kernel/...`): the box; `help nosuch.md` (error box, then Contents); the look and the resize; View > Show Tree / Ctrl+B (hides the tree, the page fills the window, the check mark follows, keys still scroll the page, a resize keeps it hidden, showing it again keeps the selection; not in `help.t`).

### `games.t`: the games (task 9.4e; skipped without the card)
- `snake`, `drop`, `lander`, `swarm` and `solitaire` (`-3 -s 1`; `solitaire x` and `solitaire -s` exit 2) against the real WM and card: usage error (exit 2), no WM (exit 1), the window titled "Snake" in `wm list`, gone when the program is killed, the WM refused nothing (its log), the card back in terminal mode. Each later game adds a stanza.
- Left out: playing (rules, drawing, sound, pause, focus loss, high scores) is by hand. The rules and `common/` are host-tested (`test_snake`, `test_drop`, `test_lander`, `test_swarm`, `test_klondike`, `test_sol_layout`, `test_games_common`).

### `wificonf.t`: Wi-Fi config app (task 9.4a; skipped without the card)
- `wificonf` against the real WM and card: usage error (exit 2), no WM (exit 1), the window titled "Wi-Fi" in `wm list` while the start-up scan runs, gone when the program is killed, the WM refused nothing (its log), then the card is back in terminal mode.
- Left out: the list contents, connecting (right and wrong password, open network), the check box, Forget, and the drop-down's Configure... and its raise of a running copy (by hand). The texts are host-tested (`programs/wificonf/test/test_wificonf.c`), the drop-down's items in `test_wm_start.c`.

### `git.t` and `test_git_net.py`: git (task 14.24)
- `git.t` (39, offline, in the scratch directory): init, add, status, commit, log, diff; a bare clone; two clones pushing to it and pulling from it: fast-forward, a merge commit, a conflict (markers, exit 1), fixing it, commit, push.
- `test_git_net.py`: HTTPS `clone --depth 1` of octocat/Hello-World (skipped without Wi-Fi).
- Left out: the other lg2 commands (blame, cat-file, tag, describe, for-each-ref, rev-list, rev-parse, stash, checkout, merge, ls-remote: run once by hand), push to GitHub, the credential prompt.

### `gpu.t`: graphics card (2; skipped without the card)
- The window size comes from the card's report; `acetest gpu` puts the card
  back in terminal mode.

### `wm.t`: window manager (tasks 9.0.3, 9.1.1-9.1.3, 9.2.12a, 9.2.13; skipped without the card)
- Without a WM, `wm list` and `wm reload` say they can't reach it (exit 1).
- `wmtest` (132+ checks) starts `/sys/wm/wm` itself and checks connecting,
  windows, drawing batches, ownership, slots, uploads, cleanup after a
  killed, half-done or hung client, `wm list`, popups, menus (`MENU_SET`
  and its refusals: EPERM, EINVAL for bad depth, duplicate shortcut or F10,
  EMSGSIZE), the bar's strip, window states (maximize, minimize, restore,
  the focus after a minimize, refusals, fixed windows), `wm reload` with a
  bad value (logged), modal dialogs (centered over the owner, focused
  instead of it, `wm list`'s `owner`, refusals, minimized/restored with the
  owner, destroyed with it), a v1 client refused, the window budget (card's minus
  4) and clients after the WM is killed. Then sh's screen is back.
  `test_double` (9.17f1): a 320x240 window with `double_buffer` and `frames`: one Expose, 30 swaps give 30 `WM_EV_FRAME`s in order within 2 VSyncs each (fps in the output), the client x even also after a configure to an odd x, `fc_scroll` without error, minimized: no event and no error, no events without `frames`, windows made until one gets `ENOMEM` (it still draws), memory back after destroying them. Host: `wm_double_fits` edges, the create flags round trip, the frame event's encoding.
- `wm -s` (a session started by init: no Quit GUI) runs and answers `wm list`.
- Clipboard (9.2.13): `wm clip` against a WM logging to a file: set from words and stdin, clear, a 64 KB round trip, 64 KB + 1 (EFBIG) and invalid UTF-8 refused with the clipboard kept, usage, the refusal in the WM log; `uitest clip` (`ui_clip_*`).

### `ui.t`: widget library (tasks 9.2.1-9.2.12b; skipped without the card)
- `uitest` (339+ checks) starts `/sys/wm/wm` itself and checks, against the real WM and card: `ui_init`; windows (created, retitled, menus, destroyed); widgets drawn (label, buttons, circle, check boxes and radios, text fields, scrollbars, list boxes, drop-downs, group box, image, progress bar, slider, text areas with a log capped at 1 KB under 200 appends, dialogs centered over the owner and focused, `ui_dialog_run` results, a message box and an input box, ECANCELED when the owner goes: every batch reaches the card, nothing refused); `THEME_GET` against the `[ui]`/`[wm]` settings and `THEME_CHANGED` after `config set ui.face 7` and a reload (old value put back); timers in order and on time; a drop-down's popup window appearing and going; popup menus (opened by the WM, not listed as windows, one closing the other, refusals); an fd watch; `ui_run` ending with the last window; no window left by a killed program. Then sh's screen is back (`winsize` answers, `/mq` lists).
- Left out: routing, focus, painting and widget behavior (host-tested in `sdk/ui/test/`); the look and feel on screen (`uidemo`, by hand).
- Newer widgets (host tests in `sdk/ui/test/`, uitest `test_*` against the card): `test_code_buf`, `test_code_syntax`, `test_code_fold`, `test_code_vi` (engine, `.`, text objects, regex, `:s`), `test_ui_code` (widget, vi, options), `test_ui_hex`, `test_ui_tabs`, `test_ui_split`, `test_ui_view*`, and the folder mode of the file dialog; `programs/ide/test/test_ide.c` (2692 checks: `.project`, recent list, file kinds, error scanner). Left out: every look on screen (see Checks by hand).
- Host tests (`make test`): `sdk/ui/test/` (core, widgets, field, scroll, list, drop-down, context menus, group/image/progress, slider, rows, text area, dialogs, message/input box, clipboard) over a fake backend; the WM's popup-menu set, layout and navigation in `programs/wm/test/test_wm_menu.c`.

### `uilua.t`: Lua ui binding (task 9.2.14a; skipped without the card)
- `/sd/tests/uilua.lua` against the real WM and card: `require 'ui'`, one widget of each kind, a menu bar, a popup menu, timers, the clipboard, a dialog ended by a timer, `ui.run` ending with the last window. Left out: behavior of each kind (host-tested in `programs/lualib/ui.so/test/*.lua` over the fake WM, `make test`); custom widgets and images (9.2.14b).

### `game.t`: game library (task 9.17a; skipped without the card)
- `gametest` starts `/sys/wm/wm` itself and checks, against the real WM and card: `game_open` (ENOENT with no WM; a fixed 320x240 window with motion, titled as asked, in `wm list`; EISCONN when open), one frame of every draw call accepted (no error event), image upload/size/free (the client's slot count), a bad FVB header (EINVAL) and a missing file (ENOENT), `game_scroll` (0, no error event), `game_run` at 60 fps for 2 s (120 +- 10 updates, `game_fps` >= 50 in the double-buffered window; the line `gametest: N updates, M frames...` records what the window reached), nothing left after `game_close`; 1 s minimized (50-70 updates on the 100 ms fallback, no error). Host: `game_scroll` queues `fc_scroll`'s bytes. The window backend (swap, `WM_EV_FRAME` pacing, ENOMEM log) is board-only (the host tests fake it).
- `gametest` also checks samples (9.17h3): a WAV built in code loaded from `/tmp` and from memory, played, freed; a missing file (ENOENT), a stale handle (EBADF); skipped when no PCM stream is free. Host: `test_gmix` (mixer), `test_game_audio` (handles, stealing, ENOSPC, EBUSY, pause).
- `gametest` also checks the run-time switch (9.17e2): `game_fullscreen(true)` (twice), an image drawn in full screen, `game_fullscreen(false)`, the window back in `wm list`, the same handle drawn with no error event; `gametest nowm`: `game_fullscreen(false)` is -1/ENOENT. Host: `test_switch`, `test_toggle_key` (images follow, KEY_UP, one EXPOSE, Ctrl+Enter swallowed with its release, toggle off, ENOMEM/EPERM/ENOENT, WM gone).
- Sound (9.17h1): bad wave EINVAL, a 200 ms slide, `game_beep`, 17 held sfx (16 or 17 start, EBUSY otherwise), pause. By hand: listen to the Catch tutorial's catch and miss sounds. Host: `test_game_audio.c`.
- Music files (9.17h4): `gametest` sound mode: the WAV as music, missing file ENOENT, non-looping ends (`playing` false), looping stays, `tone.mod` as music, MOD sample load EBUSY meanwhile. Host: `test_game_audio.c` (once, loop, level, pause, replace, errors). By hand: an MP3 track behind a game with effects, no stutter in the drawing.
- Music (9.17h2): a bad tune EINVAL, a valid one plays, pause/resume, level, stop (no sound check). By hand: hear the tutorial's tune. Host: `test_mml.c` (parser: every command, errors with voice and column, limits), `test_game_audio.c` (events at their times, LOW priority, EBUSY skip, loop and stall, level, pause shift, replace).
- Left out: the loop math, event translation, key state, command bytes and re-upload on LOST (host-tested in `sdk/game/test/test_game.c`, `make test`); smoothness and flicker (`gamedemo`, by hand).

### `gamelua.t`: Lua game binding (task 9.17g1; skipped without the card)
- `/sd/tests/gamelua.lua` against the real WM and card: `require 'game'`, `conf` defaults, `load`, ~90 updates and draws in 1.5 s with shapes, text, an image and a quad, `setFullscreen(true)` then `(false)` (both `true`), the WM refused nothing; `game.audio` (9.17h5): a tune plays and stops, a bad tune and a missing sample raise, beep. Left out: each function's behavior, callbacks, key names, argument errors and errors in callbacks (host-tested in `programs/lualib/game.so/test/*.lua`, `make test`). By hand: a LÖVE-style script (the tutorial's Catch translated) plays; flicker and fps in a window.

### `test_terminal.py`: typing at the terminal (29)
- **sh's line editor:** Ctrl-A, Ctrl-E, Ctrl-K, Ctrl-U, Backspace, Delete,
  Home, End, Left/Right with insertion, Backspace erasing a whole UTF-8
  character, history Up/Down.
- **Tab:** completes a file, a program; lists choices on a second Tab;
  escapes spaces.
- **Control keys:** Ctrl-L clears the screen; Ctrl-C drops a typed line,
  stops a program, a 3-command pipeline (exit 130, prompt back within 2 s)
  and `sleep` at once; Ctrl-D ends a program's input; Ctrl-D on an empty
  line exits a nested sh.
- **Programs reading the terminal:** the TTY's own line editing (Ctrl-U,
  Backspace) in canonical mode; typed lines to `upper`; `ISIG` off reading
  Ctrl-C as byte 0x03.
- **sh start-up and jobs:** `.shrc` runs at start, reports a failing line
  and keeps going; a new top-level sh starts in `$HOME` (`/sd/home`, 3.13);
  the `[N] done` notice of a background job.
- **Output and files:** `ls` colors directories on a terminal and not in a
  pipe; `tail -f` follows a file another process appends to; a file being
  written by another process can be read.
- **Terminal protocol:** a size report in the middle of a typed line changes
  the size and never reaches sh; a ~500-byte unpaced burst (a paste; fails only if the TTY got far fewer bytes, an overrun: garbled bytes are a skip)
  arrives intact.

### `test_vi.py`: vi (11)
New file and save (`i`, Esc, `:wq`); `dd`; `:q!` discards; `:q` refuses with
changes; `:%s///g`, `/` search, `x`, `u`, `G`; `o` with `3.`; `yy`, `j`,
`p`; Ctrl-C as Esc; `:!` refused; UTF-8 text with `0x`; Page Down/Up
(`ESC[6~`/`ESC[5~`) scroll like Ctrl-F/Ctrl-B.

### `test_kshell.py`: kshell (9)
Runs with Wi-Fi off (settings file restored at once, so only until the next boot): kshell over a UART with the radio on garbles nearly every line. kshell lines are echo-checked too, and `leave()` retries `exit` so a lost byte can't strand later tests in kshell.
- `kshell` from sh shows the banner on the alternate screen; `exit` returns
  to sh in the same directory.
- Its commands: `ram`, `heap`, `tasks`, `ps`, `part`, `sd`, `mount`, `help`,
  `mmap`, `pwd`, `date`, an unknown command; files: `cd`, `write`, `cat`,
  `catb`, `cp`, `mv`, `mkdir`, `ls`, `rmdir`, `rm` (and sh sees the result).
- `ps` shows a job started in sh; `kill` marks it `to kill` and it ends
  after `exit` (sh reports it); `kill` of a pid that isn't running.
- `audio`: `audio tone 440 200` grows the frame count by at least 8820; `audio speaker off`/`on` show in `audio` (11.2b; the sound itself is a check by hand).
- `audio mixtest` (`test_audio_mixer`, 11.2c): the mixer is idle, the block count grows by 165-190 after the tone, `audio volume 30` shows and is restored. Host `test_mix`: sum, volume ramp, limiter and its release, clamp, idle detection, `mix_parse_volume`.
- Image decoder (17.6a, `sdk/stb/`): no battery test; `imgsmoke /sd/tests/img.png ... big.jpg` is run by hand (like `mp3smoke`) until 17.6b's `images.t`; expected: six lines, no `error`, exit 0, `big.jpg` well under a second.
- MP3 reader (11.11b, `sdk/mp3/`): host `test_mp3` only (Info/Xing/no-header lengths, MPEG-1 and 2, ID3v2/v1 skipped, odd read sizes, memory source, seek by TOC and proportional, errors, truncated file); no board test, the board decode is `mp3smoke`.
- WAV reader (11.10a, `sdk/wav/`): host `test_wav` only (PCM 8/16/24/32, float, extensible, >2 channels, chunk skipping, odd data sizes, errors, seek, a temp-file read across refills, a truncated file); no board test.
- `audio synthtest` (`test_audio_synth`, 11.3b1): `audio` shows `synth 0 of 16`, 1-2 channels busy within 1 s of the scale starting, 0 after 3 s. Host `test_synth`: handles, allocation and stealing order, owners, error codes, sustain 0, envelope times, `release_owner`, sine pitch, noise, generation wrap, the steal fade.
- The freeze: a background `count` prints nothing while kshell is up and
  goes on with the next number after `exit`, with no catching up.
- `ls` on the card three times while a job (`seq | tee`) writes there
  (priority inheritance; no hang).
- `edit`: a new file typed and saved, reopened, changed (Down, End, typing),
  Ctrl-Q's question answered no, saved, quit; `cat` shows both versions.
- `gpu` (with the card).

### `test_destructive.py`: only with `--destructive` (5)
- `acetest eject`: ejects and remounts the card, and rewrites its last
  sector with the same bytes.
- `reboot` (task 9.1.2): a file written before it is there after the board
  boots again (the card was unmounted cleanly).
- `halt`: prints "You can turn off the power now.", no prompt comes back,
  a reset boots again.
- Sets the clock to 2030, checks it, puts the PC's UTC time back (to the
  minute; skipped if the board isn't on UTC).
- `mv` of a directory to `/sd2`: only if `/sd2/BOARD-TEST-SCRATCH` exists
  (a file you create to mark a spare partition).

- The runner itself reports what a file leaves behind (processes, internal RAM, settings) and resets before the next file (16.65b).

## Not covered

On purpose, or not possible from the UART:
- **The BOOT button** entering kshell, and anything seen only on the screen
  or typed on the real keyboard (vi's look, drawing in graphics mode). Try
  those by hand.
- **Formatting** a partition (kshell's `format`, `ace_fs_format`), raw SD
  writes beyond `acetest eject`, swapping or removing the card.
- **Programs from `/sd`** and Lua modules from `/sd/lib/lua/` (they need
  files built with the SDK and copied to the card).
- **Joining a Wi-Fi network** (`wifi.t` covers the rest; `ntp.t`, `test_tls.py` use the bench's when it is up), sound, and the parts of the graphics card beyond terminal
  mode: not built yet.
- **Time:** the clock keeping time across a power cycle, the date prompt
  when the DS1307 has never been set.
- **Limits under load:** running out of PSRAM, the process table, more than
  4 open files on one partition, `xargs -P`, three busy processes at once.
- **Known-broken features** (listed in `.claude/STATUS.md`): sh's redraw of
  lines wider than the screen, `VMIN`=0 reads.
- **kshell's** `sdr`, `wram`, `eject` and `date` errors, setting the date
  from kshell, `edit`'s PgUp/PgDn, sideways scrolling, a file over 64 KB,
  and a resize while editing.

### `usenet.t`: the newsreader window (17.20c)
No NNTP server on the board. Without the WM it exits 1; with no `[usenet]` server the Options dialog opens and the status line says "No server set up"; with a refused port and a subscribed group in `.newsrc` the window stays and the connection error is on the status line (and `.newsrc` is untouched); with no subscribed group the line says "No groups". Left out: the Subscribe dialog and its tree (a menu item; 17.20e was driven by hand on the board with a fake NNTP server and 40,000 groups, no clicks), the group list, the thread tree, the article and the article window of New post and Follow-up (menu items: no key injection on the board; by hand).

## Checks by hand
- Wide windows (18.19.1): open `ide`, `news`, `ftpwin`, `frotz`: the close box is visible; dragging a window partly off the screen still works.
- Frotz Theme dialog (18.9.3): open `frotz` with a story, View > Theme..., Cancel, close. It must not reboot (frotz overflowed its 8 KB stack at 9.8 KB peak; now 16 KB). `bt.lua` cannot click a menu, so the battery cannot cover it.
- Terminal window (18.7.2): type and erase with Backspace in the terminal; the line must not flicker (the battery cannot see the screen).
- Start menu (18.3.2): press F10 or click the Start button; Terminal is the first entry, with a separator under it, and it opens a terminal. `wm.t` does not look at the menu.
- Wiki big article (18.11.2): with Wi-Fi, `wiki "United States"` opens by sections with a status line saying so (no error). `test_wiki_api.c` covers the parse errors.
- Web entities (18.12.2): `web` on textfiles.com shows `&nbsp`, `&copy` without `;` decoded. The unit tests cover the tokenizer.
- Live board (16.69): `kernel/tools/attach.sh` on a running board shows ps and memwatch with no boot banner and uptime keeps growing (the smoke test passed; `make monitor` is not tested and may reset).
- Board runner, lost card (16.65c): unplug the card's power during `run.py wm notepad calc`; the report shows one failing file, then `card lost after X.t` skips and `graphics card: lost after X.t`.
- CP/M (14.26c): the Start menu entry `Emulators` > `CP/M` opens `cpm` in a terminal window; play Zork a bit; edit a file in WordStar and save it on B:; compile a program in Turbo Pascal; start `cpm` with no SD card (drive B: unavailable). `test_cpm.py` covers the prompt, `DIR` of the ROM drive, Zork's start and quit, MBASIC saving to B:, the R/O error on A:.
- CP/M speed (18.8.6): `test_cpm.py` checks the `-m` usage errors and that `-m 1` is slower. By hand: Start > Emulators > `CP/M (slow)`, `D:`, `CATCHUM` is playable.
- CP/M games (18.8.2a): in `term`, Ladder and CatChum play with 8/2/4/6 and Sargon Chess draws its board right (block-graphic pieces, each square lined up); none was hand-checked. `test_cpm.py` starts each, sees its screen and leaves it; it also checks Sargon draws `█`, that high bytes arrive as CP437 (`test_high_bytes_are_cp437`) and that a bare LF arrives as `ESC D` (`test_bare_lf_keeps_the_column`).
- 9.15 art (hand): a window's four title-bar boxes (minimize, maximize, restore, close) are 11 px wide and 2 px closer; the weather window's feels-like number is in the big bold font.

- **Settings Memory page (9.28b)**: `settings.t` only starts and ends the app (it cannot select a page). By hand: the four bars fit without clipping (legend rows against the font), the colors read apart, the dotted Fragmentation next to black Free reads well (Andre picks another color if not), the bars move when a big program starts (`imgview` on a large photo), fragmentation shows after opening and closing a few windows. Leave the page open for 1 min: titles and legends stay crisp (16.64). Start `imgview` on a large photo, then quit it: the "PSRAM by process" legend gains a row and then loses it, with no leftover text. Switch to another page and back: still clean.
- **Wiki pictures (17.15e)**: `wiki.t` only opens and closes the window (no network). By hand: `wiki Cat` shows the lead picture (dithered, not enlarged) and more as you scroll; later ones stay `[alt]` once the 192 KB budget is full; a math formula shows as text; Back to an article seen lately shows its pictures at once (image cache); View > Images off and on; stderr has `wiki: images N in N ms`. The 32-fd limit needs no hand check (`fdtest` has it).
- **HTML pages on the view worker (18.16.5c)**: not in the battery (no IMAP server, no Wikipedia on the board). By hand: a big newsletter in `mail`, `wiki` on "Brazil" and "World War II", `web` on en.m.wikipedia.org/wiki/Brazil; the window keeps answering (move it during the load), no "hung" warning from the WM.
- **PSRAM with shared libraries (16.58c)**: open five window programs at once and compare `ps` PSRAM with before 16.58c (each process now holds all of `libui`, ~130 KB, instead of the part it used).
- **Shared libraries in `ps` and backtraces (16.58a)**: not in the battery. By hand: while a program that uses a library runs (`dltest` is too quick; after 16.58c any window program), `ps` (or Settings, Processes) shows a size that includes its libraries; a crash inside a library's code logs `<library>:0x<offset>` in the backtrace.

- **HTML forms (17.3f)**: host `test_ui_view` (controls made, placed, moved with the scroll, Tab order, Enter and the encoding, reset, multipart) and `test_ui_view_layout`/`test_ui_html_doc` check the logic; by hand, `mdview /sys/demos/html/forms.html` and the `uidemo html` window: the look of every control (text, password, check box, radio, drop-down, text area, buttons, the "(not supported)" file button), Tab/Shift+Tab order across links and fields, typing, Enter in a field and clicking Go/Log in/Send show the right `METHOD action: data` under the page (spaces as `+`, `&` and `=` escaped, hidden `next` field, unchecked box missing, pressed button's name=value), Reset restores the values, and scrolling with a focused field (no flicker, a field leaving the view disappears). The multipart form's Upload button is greyed.

- **Card drawing commands (16.5b)**: the host tests check the bytes; by hand, `uidemo` windows: a focused button, a tree view with dotted lines, sunken fields and the list header bevels look as before (`kernel/tools/screenshot.py` before/after if convenient); the tree's dots may shift by one pixel when its origin is odd.

- **sh long lines (16.53)**: host `test_edit` checks the editor against a fake 10-column screen; on the real terminal, in the `term` window and over the UART, type a line over two rows, run it, press Up, then Left all the way to the prompt, Home/End, insert in the middle, Backspace across a row boundary; recall a long line after a short one and the reverse (no leftover rows); Tab's list on a long line; Ctrl-L.

- **Wide code blocks (16.49)**: host `test_ui_view` and `test_ui_view_layout` check layout, offsets, clamping, pointer mapping and Find; by hand, in `mdview` and in Help, open a page with a fenced line wider than the window: the block does not wrap, an 8 px bar shows under it, drag its thumb, click the track and Shift+wheel over the block (8 cells at a time); resize the window and check the offset is clamped; Find on a match inside the hidden part scrolls it into view.

- **Card setup menu, event 12 (16.46a)**: with the WM running (log: `wm log` or the WM's output), press Ctrl+F12, change the aspect 4:3 <-> 16:9 and close the menu: one WM log line `the monitor is now ...: asking the card` per change and none when only the keyboard layout changes; no `event stream out of sync` lines; keyboard and mouse work after the menu closes. A 16:9 -> 4:3 change with a 16:9 resolution makes the WM redraw (`the card changed resolution`; unlikely today: the WM asks for 640x480). The battery (`gfx.t`, `wm.t`) only checks protocol 7 and that the WM runs; host `test_fc_events` checks the parser.

- **Desktop follows the aspect (16.46c)**: with notepad and a maximized window open, Ctrl+F12 4:3 -> 16:9: the desktop becomes 848x480 (WM log `screen 640x480 -> 848x480`), the windows are back, the maximized one wide; a message box opened afterwards is centered on 848; Start with the monitor already 16:9 gives 848x480 at once. Back to 4:3: windows past 640 are moved in, the maximized one narrow again, programs redraw (`wm_screen()` follows `WM_EV_SCREEN`). A full-screen game during a change keeps running pillarboxed; on quitting, the WM comes back at the right size. Note the info answer's free memory at 848x480 with many windows.

- **Gopher window (17.1d)**: `gopherwin` on floodgap's menus (Start menu > Internet > Gopher, Wi-Fi on): ASCII art lines up; links by click and by Tab + Enter; Back/Forward (buttons, Alt+Left/Right, Backspace) return to the same scroll position, and greyed at the ends; Stop (button and Esc) during a slow fetch leaves the old page and says `Stopped`; Reload keeps the scroll; Ctrl+L and typing a URL; resize; Copy from the page and from the address field. **Item actions (17.1e)**, against floodgap (the battery cannot click): a Veronica search (the box asks with the item's text, the result is a menu, Back returns); a binary download (Save dialog starts in the folder of the last save, the status counts KB then `Saved NAME`) and one stopped with Stop/Esc (no file left); an `h` item (status `Web link copied: URL`, Ctrl+V in Notepad pastes it); a telnet item (the Yes/No box, then a `term` running telnet; No does nothing); a CSO item says `Can't open [CSO] items`; Edit > Find (Ctrl+F) with Match case, Whole word and Wrap, F3 repeats, a miss says `Not found: TEXT`; File > Save Page As (Ctrl+S) on a fresh page and on one reached by Back (fetched again), greyed on the empty start page; Edit > Copy Page URL. Stack peaks not measured (the debug link was garbled): note them from the `used N of 32768 bytes of stack` line when gopherwin quits.
- Settings RAM drive page (9.4h; `settings.t` only checks that the app runs): toggle *Create at startup* and Apply, reboot and see `/tmp`; *Create now* with a size picked but not applied; *Delete now* with a file open (`vi /tmp/x`): the second question, and that vi then gets errors; a `fs.tmp_size = 1536K` in the file shows "Custom (1536K)".
- Files after 17.2h1 (the open table moved to `sdk/util/open_util`, host `test_open_util`): on the card, open a `.txt` (notepad), a `.md` (mdview), a binary (hexedit) and an executable from Files; an unreadable file and a missing program show "Can't open ..." (no board run could click them unattended).
- **Terminal inset (16.42)**: `term` with Side inset 2 and Top inset 1 (Edit > Settings): the scroll bar stays at the window's right edge, full height; empty space on all four sides of the text; selecting by dragging from the empty space works.
- **Fast window drag (9.25a)**: drag the Calculator around very fast for a while with the UART console open. Expected: no plain block left on the desktop and no `event ring full: dropped N Exposes` warning. A block without the warning means the loss is elsewhere (TASKS 9.25b). Non-Expose drops only are harmless.

- Home root (9.21): the house icon is drawn well; `home` is first in the tree; entering a folder from `sd > home` moves the selection to `home > ...`; a New Folder in home refreshes an expanded `sd > home` too; Rename, Delete and Cut are greyed on `$HOME` itself from both copies.

- Maximized windows (9.20): the three buttons appear right of the clock only while a maximized window has the focus (click the desktop, Alt+Tab to a normal window: they go); each button works; the pressed look; a double-click on an empty part of the bar restores; a maximized `term`/`ide` fills the screen edge to edge with no gap; a dialog opened over a maximized window (close activates the dialog); `wm reload` with another font while maximized (the restore rectangle keeps its client size); F10 skips the buttons. 9.27: the bar turns blue with white text and icons while the maximized window has the focus, white again on focus to a normal window or the desktop; an open menu title, the current desktop cell and a pressed button show as a white tab; the Wi-Fi off and muted marks stay readable.

- About Ace of Clubs (9.19): the card is drawn with transparent corners left of the text, the text is centered against it, and the URL line fits. At 640 wide it does (431 px); at 424 and 320 wide the URL line makes the dialog wider than the screen (not clipped by code).

- Window programs without a terminal (9.22): host `test_files` (`fg_is_gui`: ELF section, `#!` to an ELF, marker lines, malformed ELFs; `fo_open_with` with `gui`). By hand, in File Manager: double-click Notepad, a game (`/sys/games/snake`) and a Lua `ui` script with `-- ace: gui` and the execute bit: no terminal; `/sys/sh/ls` still opens in `term`.
- `ls` in a terminal shows programs green; double-click in Files on an executable (opens in term), a non-executable ELF (hexedit) and a `#!` script (term) (16.7c).

What only Andre can check (real keyboard, mouse and screen; outside networks). Moved from STATUS.md 2026-12-13; remove items once checked.


- Git (14.24d): `git push` to GitHub with a token in `$HOME/.git-credentials`; the user/password prompt (not echoed); a wrong token ("authentication failed for <url>").
- Git in the IDE (14.24e; `ide.t` can't drive the menus): Commit + Push on a project cloned from a local bare repo, once from GitHub with `.git-credentials` and once typing the token in the pane; nothing to commit; an empty message; Pull fast-forward reloading an open tab; Pull with a conflict opening the file; a Git item while Play runs; a folder without `.git` (items grey, buttons hidden); the ⇡/⇣ glyphs and button widths.
- Go to Definition in the IDE (5.4g3; the menus and clicks can't be driven): Ctrl+click and F12 in a Teal project (a name from a `require`d module, a record method, a local) and in a Lua project; the "Indexing..." wait on the first click and its time; a click elsewhere during the wait cancels the jump; an unsaved tab uses the text scan; "No definition found" in the status bar.
- IDE output pane header (after Run): it shows "Output" and an `x`; `x` hides the pane and Ctrl+J brings it back; the terminal's rows fit under the header (no cut line); dragging the bar above still resizes; does Ctrl+J still reach the IDE while the pane has focus (a terminal may take it as line feed)?
- IDE Stop and hang-up (16.44): Play a program that loops forever (`while true do end`), Stop it, wait 5 s: no blank lines in the output pane and no `waitpid 0` on the debug console; Play again: it keeps running past 5 s; then a short program twice in a row.
- Teal Play build in the IDE (5.4k; `ide.t` can't drive the menus): Play a Teal project twice (the second starts without a build delay); edit one file and Play (one `Wrote:` line); a runtime error's `.compiled/X.lua:N` location links (F4, Ctrl+click) to the `X.tl` line; a type error shows `[build failed]` and nothing runs. The Play step runs `lua` with `LUA_PATH` set around the spawn (fix b34f668 after an ENOTSUP): check that it starts at all, and that a `require` of a project module finds it in `.compiled/`.
- Teal stdlib snapshot speed (5.4l; `tl.t` checks only that it is there and matches `tl`): `tl check /sys/demos/catchtl/main.tl` takes about 3 s (5.7 s with `lua -e 'TL_NO_SNAPSHOT=true' /sys/sh/tl check ...`), and Play of a Teal project in the IDE starts that much sooner; no `tl: stdlib snapshot not used` line.
- Play on the RAM drive (14.25c; `ide.t` can't press Play): Play a Teal project with `/tmp` mounted: the build goes to `/tmp/ide/<project path>/` and the program runs; F4 on a runtime error opens the `.tl`; `ramdisk -d` (or no RAM drive) and Play again: `.compiled/` is used; Build to Lua always writes `.compiled/`. `tl.t` covers `tl_build.lua --out`.
- Teal in the IDE (5.4e; `ide.t` can't drive the menus): New Project with Language Teal (`main.tl` written and opened); Run of it (`▶ main.tl`, output, `[exited 0]`); a type error stops the run and F4 opens the line and column; a project with both `main.lua` and `main.tl` runs `main.lua`; neither: the box; Run > Check (Ctrl+F7) passing and failing (`[check passed]`/`[check failed]`, F4); Build to Lua writing the `.lua` files and the tree refreshed; "No Teal files in this project."; Check and Build greyed while a program runs.
- HTTP file server page (8.6b4): `httpd` on the board, open it in Firefox and Chrome: browse, upload (button and drag & drop of files; a dropped folder is named in the status line and skipped), new folder, rename, delete, `/` and `/sys` read-only; a big download keeps its checksum. Done (8.6b3): `kernel/tools/ace-upload.sh` with one file, three files, a name with space and accent, a wrong password (exit 1), a 2 MB file with matching md5 in ~6 s.
- Player spectrum (11.10c2): the bars follow the music and look in step with the sound; the screenshot in `doc/user/apps/gui/player.md` shows no playing song yet (`tone.wav` is 0.5 s).
- Title-bar double click (9.17c, protocol 6): double-clicking a window's title bar maximizes or restores it, and nothing else bad happens.
- Services at boot (3.14): `config set init.services telnetd`, reboot, `service` shows telnetd running and `telnet` to the board works; then `config unset init.services`.

- Player (11.10c1): host `test_player` (segments, title scroll, playlist, prev rule, seek mapping) and `test_files` (`.wav` opens the player). Left out: the window (no board test; the battery runs without the WM). By hand: the look; seek bar click and drag; the volume wedge against the WM's volume bar (11.8b); Space/arrows/n/p/s/Ctrl+O; auto-advance through a folder of WAVs; Files opens a `.wav`; the pause lag.
- Synthesizer program (11.9b; `synth_app.t` checks usage, no WM, the window "Synthesizer" going away, nothing refused; `test_synth_keys` the key map, pitches and curve). Play by ear: chords, each waveform, slow attack and long release, octave ends (1 and 7), auto-repeat does not retrigger, Alt+Tab away while holding a key silences it, a click on a slider while holding a key silences it, mouse notes on black and white keys; and judge the 11.3b "Synth numbers" (OPEN_QUESTIONS).
- Slider (11.9a; `test_ui_slider` and uitest's `test_slider` check the behavior and that the card accepts the drawing): `uidemo slider`: the three sliders look right (sunken track, raised thumb, dotted focus rectangle), the thumb follows a drag and the number next to it follows the thumb; arrows, PgUp/PgDn, Home/End and the wheel move it.
- Synthesizer (11.3b1): `audio synthtest` in kshell, then `exit`: a clean C major scale of 8 square notes, no click between notes.
- Mixer (11.2c): `audio mixtest` in kshell, then `exit`: 1 s of a 440 Hz tone plays with no click at its start or end; `audio volume 30` is quieter, and the volume survives a reboot.
- Audio output (11.2b): in kshell `audio tone 440 500` sounds in the headphones and in the speaker; `audio speaker off` silences only the speaker; no pop at boot.
- System monitor public IP (9.18c): with Wi-Fi connected the `Public` line shows an address within ~10 s (and `Public -` when `wm.public_ip_url` is empty or the server is down; the WM logs one failure line). Not in the battery (no text view of the panel); host `test_wm_pubip` covers the URL and answer rules.
- System monitor panel's look (9.18b): top right under the bar, the three charts scrolling left once a second, labels and lines readable in the default colors (white on the green dotted desktop), the panel redrawn without the pattern behind it, a window dragged over it and away leaves it whole; `config set wm show_monitor no` + `wm reload` removes it and the pattern comes back; Settings → Appearance lists "System monitor" and "System monitor background".
- Start-in-home (3.13): boot with no card, or with no `/sd/home`: init logs one line on the UART (`init: home /sd/home: <error>; starting in /`), printed once per change, and `pwd` in the first sh prints `/`.
- Desktops on the bar and in the Windows menu (9.14b): the highlighted number follows Alt+1..4 and clicks on the numbers; the Windows menu groups windows under "Desktop N" across desktops; "Move to desktop" moves the focused window (its own desktop greyed; menu greyed with no focus); the program's titles don't run under the numbers.
- Virtual desktops (9.14a): switch with windows on 2 desktops, each keeping its own focus; move a window with Alt+Shift+2 and bring it back with Alt+2 (it redraws); a minimized window stays minimized across switches; Alt+Tab lists only this desktop; a combo box drop-down closes when switching; after kshell the windows are still on their desktops; a Start menu item for a program running on another desktop switches there.

- Code editor, tabs, split and folder dialog (9.2.19, 9.5a-d): in `uidemo` (windows `code`, `tabs`, `split`, `hex`; "Select folder..."): syntax colors and bold, fold boxes and the " ... " marker, bracket boxes, the vi block cursor, visual highlight and status label, tab look (bevel, close box, arrows, modified dot), the split bar drag, the folder dialog; and a 3,000-line file for speed (OPEN_QUESTIONS "Code editor").
- Settings > Processes (9.4g): bars and numbers look right and move; run `term` from the Start menu, it appears within 2 s; select it, Kill, Yes: it closes and its row goes; select `wm`, Kill: the question has the extra sentence (answer No); `init` has Kill disabled; Apply/Revert/Restore are disabled on this page and come back on another page.
- Games, 2026-12-16 changes: Lander is landable now (easy enough, or still too hard or too easy? limits in `lander_rules.h`); Drop's Korobeiniki sounds right (tune, tempo 140 at level 1, faster per level, no stutter next to the sfx).
- `hexedit` width (16.48): open a file with `hexedit`: the window grows to show a full 16-byte row (574 px at font 0) a moment after it appears (it may show at 520 px first), no horizontal scroll.
- Clock UTC (16.51): a chip last set before 16.51 reads off by the offset until the first NTP sync or `date`; after that, `date` shows local time and Settings "Set clock" does not shift it when the zone changes.
- Inline pictures (17.1h1): a Markdown file with a 12x12 FVB in the middle of a sentence, opened in `mdview`: the picture sits on the line, wraps like a word, a link around it is clickable; the same picture twice on a page is asked once.
- Gopher icons (17.1h2): `gopherwin` on gopher.floodgap.com: each item type shows its 12x12 icon (a bad one falls back to its text label), info lines still line up.
- Image Viewer (16.50d): `imgview /sd/tests/photo.jpg` shows the picture with its size in the status line; `photop.jpg` shows a small picture marked "preview"; `wide.png` fits the screen.
- `memwatch` (16.52): `memwatch -l /sd/tmp/m.csv -i 60 &` during daily use; the CSV grows one row per interval (`memwatch.t` covers the one-line form and the logger's start).
- Hex view and `hexedit` status bar (16.47): no flicker while dragging a selection or moving with the keys (4 KB file).
- Games (9.4e): play each of `snake`, `drop`, `lander`, `swarm`, `solitaire` (`-3`): controls, sound and tunes, M mute, P pause, pause on focus loss, a new best score, Solitaire drag, double-click, undo, auto-complete and a won game; flicker (Solitaire has no back buffer).
- Game library (9.17f2/g2/h1/h2): fps and flicker of `gamedemo` with 20 sprites in a window and full screen; `game /sys/demos/catch` plays and Ctrl+Enter switches; hear the tutorial's catch/miss sounds and tune; WM full-screen handover shows no terminal flash and the desktop comes back.
- Game library switch (9.17e2): Ctrl+Enter in `gamedemo` back and forth 10 times: sprites keep moving, no stale images, the desktop comes back each time.
- Game library (9.17a): `gamedemo` (and `gamedemo -n 100`) in the WM: sprites bounce smoothly, the fps shows in the corner, the arrows move the boxed sprite, Esc and the close box quit; no flicker (9.17f2: double-buffered window), dragging windows over and around it leaves no holes, fps near 60 with 20 sprites (record it in `modules/apps/game.md` Open).
- Try by hand: `uidemo` (Dialogs window, message/input boxes, modal behavior, Edit menu cut/copy/paste in the field and text area; see OPEN_QUESTIONS "Dialog look"); the window manager with `wmdemo` on the real card, mouse and keyboard (menus: press-drag-release, click-click, F10, shortcuts; Start menu, About, kshell, Quit GUI, Restart/Turn off; clock, Wi-Fi icon going red with `wifi off`; minimize/maximize boxes, Windows menu, Alt+Tab; `config set wm.font 2` + `wm reload`); `files` (9.9c: see its Left out list; Start menu entry), `pixed` (9.10b: the list under `pixed.t`), `calc` (9.4c: both modes with mouse and keyboard, the View menu, Accessories submenu); the games (9.4e: play, pause with P and by focus loss, M mute, hear the sounds and the tune, a new best in `$HOME/.scores`); `wificonf` from the Wi-Fi drop-down (Configure... twice, a real connect with the right and a wrong password, Forget, the check box); the new network programs on the real keyboard and screen over Wi-Fi (`telnet` raw mode against telehack.com; the `gopher` browser on floodgap; `fetch` https; a real NTP sync (check `date` and the bar clock follow `clock.utc_offset`, and that a chip set before 16.51 is off by the offset until the first sync); joining a real network, a wrong password, router off/on); `vi` (Esc and arrows over the UART, resize, long lines); `term` from the Start menu (typing, colors, `vi` inside it, resize, closing with a job running; mouse selection, wheel, Shift+PgUp, paste, `vi` with the mouse; File > New Terminal; `[term]` settings; Edit > Settings... (9.3c3): scheme pick fills the colors, a color change moves the scheme to Custom, Change... font keeps rows x cols and resizes the window (not when maximized), a bad scrollback gives a message and keeps the dialog, OK saves to `[term]` and a new terminal uses it); the BOOT button (during `sh`, and while a program draws); kshell's `edit` on the real screen.

- Screenshots (12.3b): `kernel/tools/screenshot.py out.png` (full screen) and `-w` (focused window) over the debug USB port with the WM running; checked 2026-12-13 on `uidemo` (640x480 and 304x253, PNG and FVB looked right; `-w` with no focused window gives ENOENT). Not checked: `fvb-convert` reading the `.fvb` back; the colors against the monitor (see OPEN_QUESTIONS "Window screenshot colors"). Not in the battery (it runs without the WM); host tests `test_wm_shot`, `test_screenshot.py`, `test_wm_proto`.

### Not checked on the board

Neither by the battery nor by hand yet.

- Needs a file copied to the card: a program run from `/sd`; a Lua module from `/sd/lib/lua/` (`make -C sdk/example`, copy `build/hellomod.so`).
- `ace_fs_format` from a program.
- Eject refused with files open, from kshell; non-ASCII file names (kshell; sh's completion); `date` set from kshell.
- sh editor: `VMIN`=0 reads, wide (wrapped) lines redraw wrongly.
- `mv` to another writable volume; big directories; `xargs -P`; a resize while `vi` runs.

- Master volume (11.3d): `volume` in `audio.t` (set, +N/-N clamping, errors, the file after 2 s) and `test_audio_volume_save` (ten sets, one write). Hand check: `volume 10` then `volume 100` while `pcmtest tone` or a synth note plays changes the loudness without a click; the volume survives a reboot (wait 2 s first).
- `play` (11.10b): `audio.t` runs `play -q` on `tone.wav`, a missing file, a non-WAV file and no arguments (status and messages); `test_play` covers the time/info text, seek and keys. Hand check: a 44.1 kHz stereo song sounds clean; pause, left/right, `n` and `q` work; the progress line updates; how loud a WAV is next to a `beep` (OPEN_QUESTIONS "PCM level": tell Andre).
- Speaker switch (11.8a): `volume speaker [on|off]` in `audio.t` (read, set, the file after 2 s, usage errors). Hand check: `volume speaker off` silences the speaker but not the headphones during `beep`; it stays off after a reboot (wait 2 s first).
- Volume button on the bar (11.8b; `wm_volume` host tests cover the rules, the board battery cannot open bar drop-downs): the icon's waves follow `volume 0/20/50/90` within 2 s; `volume speaker off` shows the headphones; click and drag on the slider (live loudness while `pcmtest` plays, beep on release, none at 0); Speaker toggles the amp and the icon; F10 to it, then Left/Right/Home/End/Up/Down/Space/Esc; on a board without audio only "No audio". Check the bar's right side on the card's screen: with the extra title, the program's menus and the right titles may overlap.
- `ftp` (17.2b), over Wi-Fi against a real server: `ftp ftp://ftp.gnu.org/gnu/` lists, a small `get` works, a big one shows the progress meter and cleans its line; `ftp ftp://user@host/` asks for the password with echo off and restores the terminal (also after Ctrl-D); `ftp -v` trace.
- fetch connect timeout (16.26a): `fetch http://10.255.255.1/` fails after ~10 s with "Connection timed out" (not in the battery: it needs an unreachable address and costs 10 s).
- Markdown selection flicker (16.41): in Help or mdview, drag-select text across lines and watch for flicker (the host test checks which lines are repainted, not how it looks).
- I2S format follows the speaker (16.39b): speaker on, play a WAV and a MOD at volume 50: clean, no wrap-around distortion; `volume speaker off` with the headphones plugged in: clean, the speaker silent; toggle both ways while playing: one click, then clean. Say whether volume 50 is too loud (then lower `AUDIO_VOLUME_DEFAULT`).
- XM playback (16.39d): `player` plays a real XM (a song of 4 to 16 channels): sound clean, no crackle, seek bar jumps land on the right notes, the title and the `44.1kHz XM 8ch` line show; next to a busy game it keeps up (libxm costs ~0.8 us a frame per channel, TASKS 16.39c).
- Terminal inset (16.42): set `inset_h` to 3 in Terminal Settings: the empty space is at the left, the scroll bar stays at the window's right edge (also after a resize and with a new font); the right side has no extra gap between text and bar.
- Palette file (`sdk/ace.pal`): load it in GrafX2 (Palette > Load): the 16 colors of the card in slots 0-15, the rest black (a1cf5ca).
- **Usenet against a real server (17.20c)**: `usenet` with an Eternal September account (is the server still up in 2026? if not, pick another free text server): Options > Test connection says posting is allowed; Subscribe... downloads the group list (status line counts; how long and how big is unknown), shows it as a tree, the top level shows `comp humanities misc news rec sci soc talk alt`, then `----------`, then the rest (the line cannot be subscribed; `config set usenet.major "de comp"` puts `de` first), opening `comp` then `comp.lang` works, Filter `lang` narrows it, Subscribe on a group adds it with a count (`*` in the tree), Refresh downloads again, `~/.newsgroups` exists and the next opening is at once; opening it shows the thread tree (replies indented, `*` unread), an article shows its header block and quotes as blockquotes, Load older articles adds a page, Mark group read zeroes the count, quit and reopen keep the marks (`~/.newsrc`). Posting (17.20d): New post (Ctrl+N) opens a window with the current group and the signature; Follow-up (Ctrl+R) has the groups locked, `Re: ` subject and the quoted text; Post on `misc.test` shows "Posted to misc.test." and the article appears after Refresh; Followup-To: poster says so on the status line; Close with typed text asks first.
