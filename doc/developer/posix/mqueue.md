# mqueue.h

POSIX message queues, to send messages between processes.

## Functions

**Supported:** `mq_open`, `mq_close`, `mq_unlink`, `mq_send`, `mq_receive`, `mq_timedsend`, `mq_timedreceive`, `mq_getattr`, `mq_setattr`

**Not supported:** `mq_notify`

## Different from POSIX

- An `mqd_t` is a file descriptor, so `poll` and `read`/`write` work on it (at priority 0).
- Names are `/` plus up to 31 characters with no other `/`. The queues that exist are listed in `/mq`.
- A queue is freed when its last holder closes it.
- `mq_notify` fails with `ENOSYS` (no signals). `mode` is ignored. `mq_setattr` changes only `O_NONBLOCK`. A full table gives `ENOSPC`.
- A blocked call that the system stops fails with `EINTR`.

## Example

See [the message queue example](../examples/ex-mq.md).
