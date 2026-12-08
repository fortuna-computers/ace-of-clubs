# Plan: 9.2.16 Lua fd watches (`ui.watch`)

## Goal
Let a Lua GUI script have `ui.run()` (and every nested loop: blocking dialogs and
boxes) also serve its own fds: LuaSocket sockets, `ssl` connections, `posix` fds
(pipes, message queues, terminals) and plain integer fds. Without it a script must
block (windows freeze) or write its own `posix.poll` + `ui.dispatch` loop. Built
on the C library's `ui_watch_fd`/`ui_unwatch_fd` (`sdk/ui/ui_loop.c`). Needs
9.2.14a (`ui.so`, plan `ui-lua.md`) done first: this plan uses its object,
pending-error and test machinery, and names its files.

## Decisions (Andre, 2026-12-08)
1. **Shape.** `ui.watch(target, events, fn)` → a watch object; `fn(watch, ev)`.
   `watch:cancel()`; fields `target` (r: what was given), `events` (rw),
   `active` (r: false once canceled or auto-canceled).
2. **Events are letter strings**, like `io.open` modes. Asked: `'r'` (readable,
   POLLIN), `'w'` (writable, POLLOUT), `'rw'`; any order, no repeats, nothing
   else (raise). Delivered `ev`: the letters that happened, in the fixed order
   `r w h e` (`h` POLLHUP, `e` POLLERR), e.g. `'r'`, `'rh'`, `'h'`. Setting
   `w.events = 'rw'` changes what is watched (e.g. `'w'` while a non-blocking
   connect finishes, then `'r'`).
3. **Targets**: an integer fd ≥ 0, a `posix.fd` (through its `fileno` method), or
   any value with a `getfd` method (LuaSocket objects, `ssl` connections). A
   `getfd` that returns -1 (closed socket) or anything else raises. The fd is
   read once, at `ui.watch`.
4. **Buffered data is the binding's job.** LuaSocket reads up to 8 KB into its own
   buffer, so data can sit there while the kernel's poll says "not readable".
   After any Lua handler returns (widget handler, timer, watch), the binding
   checks each active watch that asks `r` and whose target has a `dirty` method;
   if `target:dirty()` is true, that watch fires again with `'r'` before the
   loop sleeps. (TLS needs nothing more: the kernel's poll already counts
   decrypted bytes; `ssl` connections forward `dirty` to their socket.)
5. **A closed fd still watched is a script bug, raised noisily.** On POLLNVAL the
   binding cancels the watch and sets the pending error
   `ui.watch: fd N was closed while watched (cancel the watch first)`;
   `ui.run` (or the blocking call running) raises it, as for handler errors.
6. **Hang-up auto-cancels once drained.** `fn` gets `'h'`/`'e'` like any event.
   If the delivered events contain `h` or `e` but not `r`, the binding cancels the
   watch after `fn` returns (`active` false). With `'rh'` the watch stays, so the
   last data is not lost; it ends on a later `'h'`.
7. **Lifetime.** A watch lives until `cancel()`, auto-cancel, or `ui.exit()`,
   whatever Lua holds (like widgets: the loop owns it). While active it keeps
   `target` and `fn` referenced (no GC closing the socket under it). `cancel()`
   on an inactive watch does nothing (no error), so scripts can cancel in
   `'h'` handlers without checking.

## Steps
1. **`lui_watch.c`** in `programs/lualib/ui.so/` (add one line to `lui.h`'s file
   list). Watch userdata `{ int id; int fd; short events; bool active; }`, its user
   value holding `target` and `fn`; a registry table `id → userdata` (strong ref
   while active). Metatable with `__index`/`__newindex` for `target`, `events`,
   `active`, method `cancel`; unknown fields raise like widget properties.
   - `ui.watch(target, events, fn)`: resolve the fd (decision 3), parse events
     (decision 2), `ui_watch_fd(fd, ev, watch_cb, NULL)` (user = the id, cast; or
     the userdata pointer, kept alive by the registry); C failure raises with the
     errno text (`ui.watch: ...`). Needs the WM like other loop calls (connect
     through 9.2.14a's lazy `ui.init`).
   - Setting `events`: `ui_unwatch_fd` + `ui_watch_fd` with the new mask (the C
     library has no modify call; the id changes internally, invisible to Lua).
   - `watch_cb(fd, revents, user)`: POLLNVAL → decision 5. Else build `ev`, call
     `fn(watch, ev)` through 9.2.14a's protected call (traceback, pending error,
     `ui_quit`), then auto-cancel per decision 6 (only if still active: `fn` may
     have canceled it).
   - `ui.exit` and the module `__gc`: mark every watch inactive and drop the
     registry (the C side already drops its watches in `ui_exit`).
2. **Dirty re-fire** (decision 4). A hook `lui_watch_after_handler(L)` called by
   9.2.14a's protected-call wrapper after every Lua handler (skip it when a pending
   error is set, and don't recurse: a re-fired watch's own return runs the check
   once more, which is what drains a buffer line by line). It walks active
   `r` watches whose target has `dirty` (look it up with `lua_getfield` on the
   target; a `dirty` that raises is a handler error); for the first dirty one it
   arms a one-shot `ui_timer(0, refire_cb, ...)` if none is armed; `refire_cb`
   calls that watch's `fn(watch, 'r')` (then the hook runs again and re-arms for
   the next dirty one). A 0 ms timer makes the loop's poll not sleep, so nothing
   in the C library changes. Cancel the armed timer on `ui.exit`.
3. **Host tests** (`make test`; 9.2.14a's harness `programs/lualib/ui.so/test/
   test_lui.c`). Add to the harness's `fake` table: `pipe()` → read fd, write fd
   (integers), `write(fd, s)`, `close(fd)` (thin wrappers over the host's calls).
   New script `test/watch.lua`:
   - a pipe watched `'r'`: write, `ui.dispatch()` → `fn` called once with `'r'`,
     the right `watch` and `target`; no write → not called.
   - `'w'` on the write end fires; `w.events = 'r'` stops it.
   - `cancel()` inside `fn`; cancel twice (no error); `active` false afterwards.
   - closing the write end: `'h'` (or `'rh'` with data left: the watch stays
     until drained, then auto-cancels); `active` false.
   - closing the watched fd without cancel → `ui.run` raises the decision-5
     message, naming the fd.
   - an error in `fn` comes out of `ui.run` (and out of a blocking message box's
     nested run, once).
   - dirty re-fire: a Lua table target with `getfd` (the pipe's read fd) and a
     `dirty` that returns true twice then false → `fn` gets three calls from one
     write; no `dirty` method → one call.
   - targets: integer, table with `getfd`, a `getfd` returning -1, a string,
     events `''`, `'x'`, `'rr'` all raise; `fn` not a function raises.
   - GC: drop the only Lua reference, `collectgarbage()`, write → still fires.
   - `ui.exit()` → every watch inactive, no call after reconnecting.
4. **Board test**: add a "watch" section to `programs/tests/uilua.lua` (board file
   `test/board/uilua.t`, from 9.2.14a), its checks counted in the summary line:
   - LuaSocket loopback TCP (`socket.bind('127.0.0.1', 0)`, connect, accept): the
     server sends three lines in one `send`; the client watch reads one
     `receive('*l')` per call and gets all three (the dirty path on the real
     LuaSocket); then the server closes → `'h'`/`'rh'`, the watch auto-cancels.
   - `posix.pipe()` with `posix.fd` objects as targets: write, fire, close the
     write end → auto-cancel.
   - `ui.run` ends with the last window while watches are active (no hang).
   Update COVERAGE.md's `uilua.t` entry.
5. **Docs** (same commit): `.claude/modules/apps/ui.md` "Lua binding" section:
   `ui.watch`, the events letters, the dirty rule, auto-cancel, and
   `lui_watch.c` in its Code map; `.claude/modules/apps/interpreter.md` if it
   lists the `ui` functions. Delete this plan file.

## Size
Small: ~200 lines of C, ~150 of Lua tests.

## Open (provisional, record in OPEN_QUESTIONS "Lua ui watches" if kept)
- The fd is read once at `ui.watch`: a LuaSocket `setfd` afterwards is not followed.
- Only the first dirty watch is re-fired per turn (one 0 ms timer); the others
  follow on the next turns. Fair enough for a handful of sockets.
- `cancel()` on an inactive watch is silent.
