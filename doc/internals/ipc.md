# IPC

Processes talk through pipes, message queues, pseudo-terminals and sockets (see
[Networking](networking.md)). All are file descriptors.

## Pipes

`pipe()` makes two files on one pipe.

- The buffer is **4 KB in PSRAM**, a ring buffer (the logic is plain C, host-tested).
- Reads return what is there, waiting while the pipe is empty; once it is empty and
  every write end is closed, they return 0 (end of file).
- Writes wait until all is written. Writes up to 512 bytes go in whole, so short
  lines from two writers never mix.
- A write with the read end closed fails with `EPIPE`, and the kernel ends the
  writer with exit 141.
- A pipe frees when the last end closes. Descriptors and processes share an end
  through the file's reference count, so the reader sees end of file only when
  *every* copy of the write end is closed.

## Message queues

POSIX queues (`mq_open`...), implemented in `kernel/ipc/`: a table of up to 32
queues in the system, each with a ring of messages and two binary semaphores
(readable, writable) under one mutex. A queue is **freed when its last descriptor
closes**, also at process exit or after a crash (not POSIX, on purpose: nothing
leaks); `mq_unlink` only removes the name.

- Defaults: 10 messages of 1 KB; at most 64 messages and 8 KB each. Priority 0 only.
- Names are `/name`; the queues are listed in the virtual directory `/mq`
  (`ls /mq`; `rm /mq/x` is `mq_unlink`).
- A queue descriptor works with `poll`, `read` and `write`.
- Blocked calls wait in 100 ms steps and end on Ctrl-C and `kill`.
- `init` holds the queue `/init` for the service manager's requests
  ([Services](services.md)).

## Pseudo-terminals

`openpty` extends the terminal driver: a pty is a TTY created at run time whose
backend is a 4 KB output buffer read through a **master** descriptor. The slave
behaves like the serial terminal: line editing, echo, Ctrl-C to its foreground
group, a window size, flow control, and a hang-up when the master closes. The
`term` program runs `sh` on a pty and the terminal widget shows what it prints.

Pages: [kernel-ipc](modules/kernel-ipc.md), [kernel-file](modules/kernel-file.md),
[drv-pty](drivers/drv-pty.md).
