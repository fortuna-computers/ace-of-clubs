# init

The first program (process 1).

## Synopsis

`init` is started by the kernel at boot; you do not run it.

## Description

`init` sets the environment (`PATH=/sys/sh:/sys/wm`, `HOME=/sd/home`), starts `sh` on the
serial terminal in `$HOME` (`/sd/home`; if that can't be entered, in `/`, with one line
on the serial terminal saying so), and starts it again each time it ends (after a 5-second pause
when it ended within 2 seconds, so a broken shell does not spin). When
`init.session` is `wm` (the default) it also starts the window manager, `wm -s`,
and restarts it too (also in `$HOME`), but gives up after two endings in a row within 2 seconds,
leaving the shell. `init` itself never ends and cannot be killed. If `init`
cannot start, the computer boots into [kshell](../../kshell.md).
