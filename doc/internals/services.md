# Services

How `init` supervises services and answers the service manager's requests. What a
user sees is in [init](../user/apps/shell/init.md#services); the client library is
[service.h](../developer/service-h.md).

## The parts

```
 program (service command,      init (process 1)
 Settings app)                  +----------------------------+
 +-----------------+  request   | init_ctl.c    queue /init  |
 | service.h       | ---------> |   |                        |
 | service_client.c|            |   v                        |
 |                 | <--------- | init_service.c  the table, |
 +-----------------+  replies   |   the rules                |
     queue /svc.<pid>           |   |                        |
                                | init_child.c   spawn, kill,|
                                |   log files                |
                                +----------------------------+
```

- `sdk/service/`: `service.h` (the library's interface), `service_client.c`, and
  `service_proto.[ch]`, the wire format, compiled into both sides.
- `programs/init/`: `init.c` (the main loop, sh and wm), `init_service.c` (the table
  of services and the supervision rules, plain C that the host tests run on a fake
  clock), `init_child.c` (starting and ending a service's program, its log file),
  `init_ctl.c` (the queue).

## The loop

`init` runs one loop every 100 ms:

1. `waitpid(-1, WNOHANG)`: an ending goes to sh or wm if it is theirs, else to the
   service with that pid, with its exit code (a kill shows as 128 + the signal).
2. sh and wm are started again when due; on the first pass, after them, every
   service named in `init.services`.
3. Services waiting out their pause are started when it is over.
4. The requests waiting on `/init` are answered, all of them, without blocking.

A `stop` request blocks the loop while the program ends (at most about 2 seconds,
when the kernel forces it); sh and wm endings in that time are seen on the next pass.

## The wire format

`init` creates `/init` at start (10 messages of 1024 bytes, the default). A client
creates its own queue `/svc.<pid>`, sends one text message (no NUL) and waits up to
5 seconds for the reply on its queue, then removes it.

```
request:   <reply-queue> <verb> [name]     /svc.12 start telnetd
verbs:     list | status NAME | start NAME | stop NAME | restart NAME
reply:     ok                               done
           ok <service line>                status; list: one per service
           ok end                           after the last line of a list
           err <ERRNO-NAME>                 err ENOENT
line:      name state pid started restarts last_exit boot command
           telnetd running 23 1797285397 0 -1 0 /sys/sh/telnetd
```

The command comes last because it holds spaces; `started` is seconds since 1970
(0: never); `boot` is 1 or 0. An errno name the client does not know reads as `EIO`.
`init` does the work before replying, so a client that went away does not undo a
start; if its queue is gone or full the reply is dropped, with one line on `init`'s
standard error. The queues can be watched from the shell with
[mq](../user/apps/shell/mq.md):

```sh
mq recv -c 2 -t 5 /me &
mq send /init /me list
```

## The rules

For a service that ends without a `stop`:

| It ended | Then |
|---|---|
| with code 0 | stopped (it finished on purpose) |
| nonzero, after running 2 s or more | started again at once; `restarts` + 1 |
| nonzero, within 2 s | waiting: started again after 5 s |
| within 2 s, the second time in a row | failed: not started again |

A program that cannot be started at all (missing, not a program) makes the service
failed at once. A start by hand (`start`, `restart`) clears the count of quick
endings but not `restarts`. `stop` of a waiting service just makes it stopped.

Each request reads `[services]` and `init.services` again: a new definition can be
started at once, a changed command applies at the next start, and a service whose
definition is gone is forgotten once it is not running.

## The child

A service's program starts with `posix_spawn` in a new process group (a Ctrl-C on
the terminal does not reach it), in `/`, with `init`'s environment. Its standard
input is the read end of a pipe nobody writes to, so a read gets end-of-file at once
(the kernel gives every child fds 0-2, so 0 can't just be closed). Standard output
and error go to `/sd/var/log/NAME.log`, opened for appending; `init` creates the
folders. At each start a log over 64 KB is first renamed `NAME.log.1`, replacing the
older one. Without an SD card the program writes to `init`'s own terminal (one line
on it says so).
