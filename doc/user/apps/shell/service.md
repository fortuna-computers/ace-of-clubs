# service

Lists the services [init](init.md#services) keeps, and starts, stops and restarts them.

## Synopsis

```
service
service status NAME
service start NAME
service stop NAME
service restart NAME
```

## Description

- `service`: one line per service, after a header: name, state (`stopped`, `running`, `waiting` or `failed`), process id (0 when not running), `yes` if it starts at boot (`init.services`), and the command.
- `service status NAME`: `key: value` lines: `name`, `command`, `state`, `pid`, `started` (local time `%Y-%m-%d %H:%M:%S`, or `never`), `restarts` (automatic ones since boot), `last exit` (the exit code of the last ending, or `none`), `boot` and `log` (`/sd/var/log/NAME.log`).
- `service start NAME`: starts it. A failed service is cleared and started.
- `service stop NAME`: stops it with SIGTERM (last exit 143) and returns when it has ended. Stopping a stopped service is not an error.
- `service restart NAME`: stop (if running), then start.

Services are defined in `system.conf`; see [init](init.md#services) for the definitions, the restart rules and the log.

## Errors

Errors go to standard error as `service: VERB NAME: reason`, with exit status 1: `no such service`, `already running` (start of a running one), `init is not answering`, or the system's message (for example when the program cannot be started; no reply from init in 5 seconds is `Connection timed out`). A bad verb or a wrong number of arguments prints `usage: service [status|start|stop|restart NAME]` and exits with 2.

## Examples

```
$ service
NAME            STATE      PID BOOT COMMAND
telnetd         running     12 yes  /sys/sh/telnetd
$ service stop telnetd
$ service status telnetd
name: telnetd
command: /sys/sh/telnetd
state: stopped
pid: 0
started: 2026-12-14 09:12:30
restarts: 0
last exit: 143
boot: yes
log: /sd/var/log/telnetd.log
$ service start nosuch
service: start nosuch: no such service
```

The Settings app's Services page does the same from the window manager (`doc/user/apps/gui/settings.md`).
