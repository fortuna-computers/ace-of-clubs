# IPC

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for processes to talk to each other. Pipes (task 2.4, [open files](files.md)) and `kill()` signals exist; task 6.3 added POSIX message queues (DECISIONS 2026-12-06, "IPC message queues").

## Interface (programs)

What programs and users see (`<mqueue.h>`, `/mq`, lifetime, limits, `mq`): `doc/developer/posix/mqueue.md`, `doc/internals/ipc.md`, `doc/user/apps/shell/mq.md`. Beyond those:

- In `/mq`, `stat` size is the messages waiting; `open` there is EACCES. A non-zero priority is EINVAL; a buffer smaller than `mq_msgsize` EMSGSIZE; timeouts are absolute `CLOCK_REALTIME`.
- `mq send` refuses a queue no one holds (ENOENT): the message would be freed with it. No `mq create`: with "freed on last close" a queue made by a command that then exits is gone at once.

## Inside

- `kernel/ipc.h`, `kernel/ipc/`: `ipc_mq.c` is the queue table (name or "" once unlinked, holders) under one mutex, held only to copy a message or change the table; each queue has two binary semaphores (readable, writable), and whoever finds more messages (or room) after its turn gives it again, so several waiters all get woken. `mq_buf.c` keeps the messages: a ring of `maxmsg` slots (a 2-byte length + `msgsize` bytes) in PSRAM, plus the name and size rules; plain C, host-tested (`kernel/ipc/test/test_mq_buf.c`, `make test`). Not a FreeRTOS queue: copying a short message into one reads a whole slot past the sender's buffer. `ipc_vfs.c` is `/mq` (open EACCES, stat size = messages, unlink, a directory snapshot), mounted by `ipc_init()` at boot through `fs_mount_virtual()`, which also lists it in `/`.
- `kernel/file/file_mq.c`: the queue file kind (`file_open_mq`). Each fd has its own access mode and `O_NONBLOCK`; `read`/`write` receive/send at priority 0; `close` lets go of the queue; `stat` is `S_IFIFO`. Waits ask the wait check every 100 ms: a kill ends a blocked process, otherwise the call fails with EINTR.
- `kernel/proc/proc_mq.c`: the `mq_*` calls on the fd table (`sdk/symbols.txt`; `mq_close` is `close`); timeouts through `proc_ticks_until`. Tests: `/sys/tests/mqtest`, `test/board/ipc.t`.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-06, IPC message queues (task 6.3) interface.** POSIX message queues, meant for every use (GUI client ↔ window manager, daemons, programs and scripts): `mq_open/close/unlink/send/receive/timedsend/timedreceive/getattr/setattr` in our own `<mqueue.h>`, `mqd_t` an fd (so the future `poll()` waits on queues, pipes, TTY and sockets together). Names are flat POSIX `"/name"` in a kernel table, also shown as a read-only virtual mount `/mq` (`ls /mq`; `rm /mq/x` is `mq_unlink`). A queue and its messages are freed when its last fd closes (exit and crash cleanup included); `mq_unlink` only removes the name (not POSIX: nothing leaks). Default 10 messages × 1 KB; caps 64 messages, 8 KB each (EINVAL above); 32 queues in the system. Priority 0 only (others EINVAL): FIFO. Queue fds follow the usual spawn rules (a child gets fds 0–2). `poll()` is a separate task (6.4). A `mq` command in `/sys` and `mq_*` in Lua's `posix` module. New kernel module `ipc` (queues, `/mq` driver); `file` gets a queue file kind, `proc` the calls. Andre's choices; design in `.claude/modules/kernel/ipc.md`.

## Open questions

- [ ] Shared memory for bulk data (pixel buffers), and how the window manager learns that a client is gone and replies to it: for 9.0.3.
- [ ] Provisional choices: see OPEN_QUESTIONS "Message queues".
