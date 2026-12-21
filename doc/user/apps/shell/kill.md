# kill

Send a signal to processes, which stops them by default.

## Synopsis

```
kill [-s NAME | -NUM | -NAME] PID...
kill -l [NUM]
```

## Description

`kill` sends the signal to every PID given; the default is `TERM`. Find the PID with [ps](ps.md). The signal can be written `-s KILL`, `-KILL` or by number (`-9`); names are case-insensitive and written without the `SIG` prefix. Signal 0 only checks that the process exists.

`kill -l` lists the signal names, one per line; with a number it prints that signal's name.

This is the sbase `kill` (see [the Unix tools](../posix/sbase.md)). Which signals a program can catch is in [signal](../../../developer/posix/signal.md).

```
$ sleep 30 &
[14]
$ ps | grep sleep
   14     2 run         1      4K sleep
$ kill 14
```

To find a PID, see [ps](ps.md).

## Errors

An unknown name prints `kill: NAME: bad signal name`. A PID that does not exist prints `kill: kill PID: No such process`.

## Exit status

0 when every signal was sent, 1 when one failed or the arguments are wrong.
