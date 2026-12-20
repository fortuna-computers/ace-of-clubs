# telnetd

A Telnet server: a shell over the network.

## Synopsis

```
telnetd [-p PORT]
```

## Description

Listens for Telnet connections and gives each client a `sh` on a pseudo-terminal,
so you can reach the board from the Pi or a laptop with `telnet HOST`. It runs
in the foreground until it is killed; start it by hand (`telnetd &`), or let `init` run it as a service: it is
defined as one (`services.telnetd`), and `config set init.services telnetd` starts
it at every boot ([init](init.md#services)).

Up to 4 sessions at once; a fifth client is told `too many sessions` and
disconnected. A client logs in with one password (no user name): 3 tries, 2
seconds of pause after each wrong one (what is typed in the pause is thrown away),
60 seconds from connecting. The password is not echoed. Backspace is not special
at the password prompt: a typo is a wrong try.

The server asks the client for its terminal type (it becomes `TERM`; without an
answer, `xterm-16color`) and its window size, and follows resizes. Ctrl-C, Backspace and
line kill sent by the client as Telnet commands work too. Each shell starts in
`$HOME` (or `/`).

For an encrypted login use [sshd](sshd.md) instead.

**Telnet is clear text**, so the password and everything typed cross the network
unprotected. For that reason only addresses on the local network are accepted
by default (see `allow`). Don't expose the board to the Internet.

The log (one line per event: connected, logged in, login failed, timed out,
closed, rejected) goes to standard error. Passwords are never logged.

`kshell` typed in a session is not blocked: it freezes the whole computer and
opens on the UART and the screen, not over Telnet.

## Options

| Option | Meaning |
|---|---|
| `-p PORT` | the port to listen on (default: `telnetd.port`, else 23) |

## Settings

The password and the address filter are in the `[remote]` section, shared by every
remote-access server ([httpd](httpd.md) uses the same two settings).

| Key | Meaning |
|---|---|
| `remote.password` | the password, 1 to 64 bytes. **Required**: without it `telnetd` refuses to start |
| `remote.allow` | `lan` (the default): only 127/8, 10/8, 172.16/12, 192.168/16 and 169.254/16 may connect (others are closed at once, with no bytes sent). `any`: every address |
| `telnetd.port` | the port (default 23) |

## Exit status

0 never (it runs until killed), 1 for a setup error (no password, a bad
setting, the port can't be bound), 2 for a usage error.

## Examples

```sh
config set remote.password 'my secret'
telnetd &
# from another machine:
#   telnet ace-of-clubs
```
