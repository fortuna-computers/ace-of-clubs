# Plan: Lua bindings, part b: `posix` gaps (5.2b)

## Goal

`posix.so` gains the standard calls it still lacks: nonblocking mode, `dup`/`dup2`, `openpty`, `getentropy`, `fsync`.

## Decisions

Settled: `modules/apps/interpreter.md`, "Lua bindings for the rest of the system (5.2)". What the code needs beyond it:

- Conventions are `posix.c`'s own (`programs/lualib/posix.so/posix.c`): `fail`/`result` (posix.c:37, :50), `push_fd` makes a `posix.fd` (:60), `check_fd` accepts a `posix.fd` or an integer (:69). Methods on `posix.fd` go in its `__index` table, next to `read`/`write`/`seek`...
- `posix.nonblock(fd [, on])` → boolean, the state after the call. With `on` (a boolean) it sets or clears `O_NONBLOCK` (`fcntl F_GETFL`, then `F_SETFL`, keeping the other flags); without, it only reports. Also `fd:nonblock([on])`. A blocking `posix.read` on a nonblocking fd with nothing waiting gives `nil, msg, EAGAIN` (no change needed in `l_read` if it already goes through `fail`; check).
- `posix.dup(fd)` → a new `posix.fd` (lowest free number). `posix.dup2(fd, n)` → `true`; `n` is an integer and stays the caller's to manage (no `posix.fd` is made, so 0/1/2 are never closed by the GC). Also `fd:dup()`.
- `posix.openpty([rows, cols])` → `master, slave` (both `posix.fd`). `openpty(&m, &s, NULL, NULL, ws)` with `ws` NULL when no size is given; with a size, `struct winsize { rows, cols }` (both integers ≥ 1, else raise). See `doc/developer/posix/pty.md`.
- `posix.getentropy(n)` → string of `n` bytes; `n` 0..256 passed to C (`getentropy` fails with EINVAL above 256 → `nil, msg, EINVAL`); negative raises. Use a 256-byte stack buffer; check `n <= 256` before writing into it (set `errno = EINVAL` and `fail` yourself if over, without calling C).
- `posix.fsync(fd)` → `true`. Also `fd:sync()`.

## Steps

1. `posix.c`: the functions, registered in the module table and the `posix.fd` methods. Keep one file: these add about 100 lines.
2. Tests in `programs/tests/syscalls.lua` (run by `test/board/lua.t:73`, from `/sd`):
   - nonblock: `r, w = posix.pipe()`; `posix.nonblock(r)` false; `posix.nonblock(r, true)` true; `r:read()` → nil with EAGAIN (compare errno the way the file already does); `r:nonblock(false)` false; `w:write("x")`, `r:read()` "x".
   - dup: `d = posix.dup(w)`; write through `d`, read from `r`; close `w` and `d`, then `r:read()` "" (end of file needs both copies closed). `posix.dup2` onto a fresh pipe's fd number: `r2, w2 = posix.pipe(); posix.dup2(w, w2:fileno())` true, writing to `w2` lands in `r`. `posix.dup(99)` → nil, EBADF.
   - openpty: `m, s = posix.openpty(24, 80)`; `posix.winsize(s)` gives 24, 80 (check `l_winsize`'s return shape); `m:write("hi\n")`, `s:read()` "hi\n"; `s:write("ok")`, `m:read()` contains "ok"; `posix.openpty(0, 80)` raises.
   - getentropy: `#posix.getentropy(16) == 16`; two calls differ; `posix.getentropy(0) == ""`; `posix.getentropy(257)` → nil, EINVAL.
   - fsync: on a file in `/sd` → true; `fd:sync()` true; on a pipe → nil, EINVAL.
3. Docs: `doc/developer/lua/lua-posix.md`: `nonblock`, `dup`/`dup2` and `fsync` under "File descriptors", `openpty` under "Terminal", `getentropy` in its own short section or under "Time" (pick the clearer: a "Random bytes" section). Links to `fcntl.md`, `unistd.md`, `pty.md`.
4. `.claude/COVERAGE.md`: syscalls.lua's new checks.
5. `make` (kernel), `BOARD_TEST_ARGS="lua" make board-test`. TASKS.md: 5.2b done, and 5.2 itself (both parts done) moves to Part 2; delete this plan.

## Tests

As step 2.

## Open

- Nothing provisional.
