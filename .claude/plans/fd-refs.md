# 16.9 fd references in threaded processes

Source: the 2026-12-15 code review (`.claude/QUEUE_REPORT.md`, finding 1). Andre chose option (a).

## The bug
`proc_file_at` (`kernel/proc/proc_files.c`) looks the `file_t` up under the process lock, unlocks,
and returns it with no reference. If thread B calls `close(fd)` while thread A is blocked in
`read(fd)` (pipe, socket, pty, mq), the last `file_close` frees the file under A. 20 call sites
(`proc_read`, `proc_write`, `proc_lseek`, `proc_fstat`, `proc_poll`, `proc_mq`, `proc_paths`,
`proc_spawn`, `proc_dir`...).

## Semantics (Linux's)
`close(fd)` frees the fd slot at once; a syscall already running keeps the old file alive until it
returns. Nothing wakes the blocked call.

## Design
1. `proc_file_at` takes a reference (`refs` is already atomic in `file_t`) under the process lock.
   Callers release it with `file_close` when done. A `PROC_FILE_AUTO` macro (`__attribute__((cleanup))`)
   makes the release automatic on every return path. `proc_file_peek` keeps the old no-ref lookup
   for the two callers that only return a `tty_t`.
2. Each held reference is a node on the syscall's own stack: `{ file_t *f; TaskHandle_t task; node *next }`,
   linked into a per-process list `rec->in_use` under the process lock. The cleanup unlinks the node
   and calls `file_close`. No heap allocation.
3. When a task is deleted from outside a syscall (`stop_other_threads`, `force_stop`, and any other
   `vTaskDeleteWithCaps(task)` of another task in `proc.c`), the deleter walks `rec->in_use` after the
   task is suspended and before it is deleted, unlinks the nodes whose `task` matches (all of them in
   `force_stop`), and calls `file_close` on each. The nodes are on the dead task's stack, still valid
   until the delete. The task never runs again, so it never double-releases.
   The existing caveat stays: a lock the killed task held inside a driver stays taken
   (the warning already says so).
4. The self-ending path (`end_self`, `vanish`) runs on the task's own stack unwinding or at a
   syscall check point, so its nodes are already released by the cleanups; `proc_io_check` ends
   the caller from inside a syscall, so it must release the caller's own nodes first (walk the list
   for `xTaskGetCurrentTaskHandle()` before `vTaskDeleteWithCaps(NULL)`).

## Tests
- `threadtest`: close a pipe fd from one thread during a blocking read in another (the case in the
  stash `queue: fix code review results skipped`: `git stash show -p stash@{1}`, only the
  `test/` and `threadtest` part; the stash may be at another index, check `git stash list`).
- New: kill a process whose thread is blocked in `accept`/`recv`, then bind the same port again
  (the regression `sock.t:525` caught) and a pty case (the `pty.t` timeout).
- Board: `threads`, `sock`, `pty`, plus `ipc` (mq) and `wm` (pipes).
- Host: if `proc_files` has host tests, a refcount test (lookup, close, release frees once).

## Docs
`doc/` internals page on processes and the `close` entry in the SDK docs: say that closing an fd
another thread is blocked on is safe and does not wake the other thread. A Decisions entry in
`modules/kernel/processes.md` ("fd references").

## Open
- Where the list head lives: `proc_rec_t` (preferred, one lock) or per thread slot. Decide when coding.
- Does `proc_poll` hold refs for the whole wait? It must (it blocks); same macro, an array of nodes.

Effort: M. Model: Opus (kill path and process state).
