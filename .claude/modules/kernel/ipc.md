# IPC

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for processes to talk to each other. Pipes (task 2.4, [open files](files.md)) and `kill()` signals exist; task 6.3 adds POSIX message queues (DECISIONS 2026-12-06, "IPC message queues"). Not built yet: this file is the plan.

## Interface (programs)

- `<mqueue.h>` (ours, `sdk/include/`; the toolchain has none): `mq_open`, `mq_close`, `mq_unlink`, `mq_send`, `mq_receive`, `mq_timedsend`, `mq_timedreceive`, `mq_getattr`, `mq_setattr`. `mqd_t` is an fd: `close()` works, spawn rules are the usual ones (a child gets fds 0–2), the future `poll()` (task 6.4) waits on it.
- Names: `"/name"`, flat, in a kernel table; listed as a read-only virtual mount `/mq` (`ls /mq`, `stat` size = messages waiting, `rm /mq/x` = `mq_unlink`; `open` there is EACCES).
- Lifetime: a queue and its messages are freed when its last fd closes (also by exit and crash cleanup). `mq_unlink` only removes the name; open fds keep working. Not POSIX, on purpose: nothing leaks.
- Limits: default 10 messages × 1 KB; caps 64 messages and 8 KB per message (EINVAL above); 32 queues in the system.
- Priority 0 only (any other: EINVAL). Full + `O_NONBLOCK`: EAGAIN; empty + `O_NONBLOCK`: EAGAIN; buffer smaller than `mq_msgsize`: EMSGSIZE; timeouts are absolute `CLOCK_REALTIME` (ETIMEDOUT).
- Blocked sends and receives still end on Ctrl-C and `kill` (they wait in 100 ms steps and ask the wait check, as pipes do).
- Userland: a `mq` command (`create`, `send`, `recv`, `info`) and `mq_*` in Lua's `posix` module.

## Inside

- `kernel/ipc.h`, `kernel/ipc/`: the queue table (name or none once unlinked, `maxmsg`, `msgsize`, refcount), a FreeRTOS queue per queue (slots of length + `msgsize` bytes, in PSRAM), and the `/mq` VFS driver (registered at boot next to `/rom`; modeled on `kernel/fs/fs_root.c`). Name, limit and refcount rules are plain C with host tests in `kernel/ipc/test/`.
- `kernel/file/file_mq.c`: the queue file kind (`file_open_mq`). Each fd has its own access mode and `O_NONBLOCK`; `read`/`write` receive/send at priority 0; `close` lets go of the queue; `stat` is `S_IFIFO`.
- `kernel/proc/proc_mq.c`: the `mq_*` calls on the fd table (`sdk/symbols.txt`).

## Open questions

- [ ] Shared memory for bulk data (pixel buffers), and how the window manager learns that a client is gone and replies to it: for 9.0.3.
- [ ] Provisional choices: see OPEN_QUESTIONS "Message queues".
