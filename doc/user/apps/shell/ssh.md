# ssh

An SSH-2 client: a remote shell or command, with a password login.

## Synopsis

```
ssh [-p PORT] [-l USER] [USER@]HOST [COMMAND...]
```

## Description

Connects to HOST (default port 22) and runs a shell, or COMMAND (the words
after the host, joined with spaces), on it. The user is `USER@`, else `-l`,
else the setting `ssh.user` (`config set ssh.user NAME`); with none of them
`ssh` stops.

Supported: key exchange curve25519-sha256, host keys ssh-ed25519, cipher
chacha20-poly1305@openssh.com, login by password or keyboard-interactive (three
tries). Not supported yet: key login, `-i`, `-o`, port forwarding, rekeying (a
server that asks to rekey ends the session).

With no COMMAND and a terminal on stdin, `ssh` asks for a pty (TERM from the
environment, `xterm` if unset) and keeps the remote window size in step with
the terminal's. With a COMMAND there is no pty: stdin is sent until its end,
then the remote command sees end of file (`echo hi | ssh host cat`). Remote
stdout goes to stdout and remote stderr to stderr.

### Host keys

Known hosts are in `$HOME/.ssh/known_hosts`, in OpenSSH's format (the name is
`host` for port 22, `[host]:PORT` otherwise, as typed). A host not in the file
is asked about, with its SHA256 fingerprint; `yes` adds it to the file. A host
whose key changed is refused, with no way to override: remove the old line from
the file yourself. Without a terminal an unknown host is refused. Hashed
entries (`|1|...`) are skipped.

### Escapes

Only with a pty, typed right after Enter (or at the start):

| Keys | Action |
|---|---|
| `~.` | disconnect |
| `~?` | list the escapes |
| `~~` | send one `~` |

## Exit status

The remote command's. 255 for `ssh`'s own errors (and a dropped connection, or
a remote command killed by a signal).

## Examples

```sh
config set ssh.user pi
ssh 192.168.1.10
ssh pi@192.168.1.10 ls /home
echo hi | ssh pi@192.168.1.10 cat
```
