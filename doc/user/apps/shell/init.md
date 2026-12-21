# init

The first program (process 1).

## Synopsis

`init` is started by the kernel at boot; you do not run it.

## Description

Before anything else it creates the RAM drive `/tmp` with the size in `fs.tmp_size` (`1M` by
default; empty or `0`: none). A bad value or a failed create is reported on the serial terminal
and boot goes on. See [ramdisk](ramdisk.md).

`init` sets the environment (`PATH=/sys/sh:/sys/wm:/sd/bin`, `HOME=/sd/home`), starts `sh` on the
serial terminal in `$HOME` (`/sd/home`; if that can't be entered, in `/`, with one line
on the serial terminal saying so), and starts it again each time it ends (after a 5-second pause
when it ended within 2 seconds, so a broken shell does not spin). When
`init.session` is `wm` (the default) it also starts the window manager, `wm -s`,
and restarts it too (also in `$HOME`), but gives up after two endings in a row within 2 seconds,
leaving the shell. `init` itself never ends and cannot be killed. If `init`
cannot start, the computer boots into [kshell](../../kshell.md).

## Services

`init` also starts and keeps running the **services**: long-running programs such
as [telnetd](telnetd.md), defined in `system.conf`'s `[services]` section, one per
line, at most 8:

```
[services]
telnetd = /sys/sh/telnetd
httpd = /sys/sh/httpd
web = /sd/bin/myserver -p 8080
```

The name is 1-15 letters, digits, `_` and `-`; the command is a program's path and
its arguments, split on spaces (no quotes). A bad line is skipped, with one line on
the serial terminal at boot. `telnetd` and [httpd](httpd.md) are defined in the built-in file; add your own
in `/sd/etc/system.conf` (`config set services.web '/sd/bin/myserver -p 8080'`).

The services named in `init.services` (separated by spaces) are started at boot,
after `sh` and the window manager:

```sh
config set init.services telnetd
```

Others are started by hand with the [service](service.md) command, or by programs that use the service library
([service.h](../../../developer/service-h.md)). `init` reads `[services]` again on
each request, so a service added with `config set` can be started without a reboot.

A service that ends by itself is handled by its exit code:

- **0**: it finished; it stays stopped.
- **Not 0**, after running 2 seconds or more: it is started again at once.
- **Not 0**, within 2 seconds: started again after a 5-second pause (state
  *waiting*); a second such ending in a row makes it *failed*, and it is not
  started again until started by hand.

A program that cannot be started at all also makes it failed. Each start, ending and
giving up is one line on the serial terminal, such as
`init: service telnetd ended (exit 1); starting it again in 5 s`.

A service runs in `/`, in its own process group (Ctrl-C on the terminal does not
reach it), with standard input at end-of-file. Its output goes to
`/sd/var/log/NAME.log`, added to the end; when the log is over 64 KB at a start, it
is renamed `NAME.log.1` (replacing the older one) and a new one begins. Read it with
`tail /sd/var/log/telnetd.log`. Without an SD card the output goes to the serial
terminal.
