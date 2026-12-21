# sshd

An SSH server: a shell or a command over the network, encrypted.

## Synopsis

```
sshd [-p PORT]
```

## Description

Listens for SSH-2 connections and runs `sh` (or `sh -c COMMAND`) for each client, so you can reach the
board with `ssh HOST` or `ssh HOST 'ls /sd'` from the PC. It runs in the foreground until it is killed;
start it by hand (`sshd &`), or as a service: it is defined as one (`services.sshd`), and
`config set init.services sshd` starts it at every boot ([init](init.md#services)). As a service its log is
`/sd/var/log/sshd.log`.

Algorithms (the same as the [ssh](ssh.md) client's): key exchange curve25519-sha256, host key
ssh-ed25519, cipher chacha20-poly1305@openssh.com. A client that offers none of them (an old
RSA-only or AES-only one) cannot connect. No rekeying: a client that asks for it is disconnected.
Port forwarding, agent and X11 forwarding, `env` and subsystems other than `sftp` are refused;
the shell still works when a client asks for them.

The SD card is needed: the host key and the authorized keys are kept there. Without it `sshd` stops.

### Login

The user name is ignored. A client logs in with one of:

- **a key**: an `ssh-ed25519` line in `$HOME/.ssh/authorized_keys` (`/sd/home/.ssh/authorized_keys` when
  `HOME` is not set). The file is read at each login, so a new key works without restarting `sshd`. Lines
  that start with options (`command="..."`, `from=...`) and other key types are skipped; the log says
  how many option lines were skipped.
- **the password** `remote.password`.

A client gets 3 wrong tries (a key the file does not list is not a try until the client proves it
holds it), with 2 seconds of pause after each wrong password, and 60 seconds from connecting to log in.
Up to 4 connections at once; a fifth is told `too many sessions` and disconnected. Only addresses
allowed by `remote.allow` may connect (others are closed at once, with no bytes sent).

`sshd` refuses to start with neither a password nor an `authorized_keys` file.

### Sessions

Each connection has one session, a shell or a command:

- With a terminal (`ssh` asks for one for a shell, `ssh -t` for a command) the program runs on a pty,
  with the client's `TERM` (`xterm-16color` if it sends none), its window size, kept in step when it
  changes. The client's end of input is ignored, as OpenSSH's server does: the shell ends when it exits
  or on `exit`.
- Without a terminal the program's stdin, stdout and stderr are three pipes; stderr reaches the client's
  stderr. The client's end of input closes the program's stdin (`echo hi | ssh HOST cat`).

The shell starts in `$HOME` (or `/`). The client gets the program's exit status. **Memory limits:**
a program started by a session needs its own stack in the board's scarce internal RAM, so only one or
two sessions with a running shell fit at a time. A session that cannot start its program tells the
client `can't start the session` and gives exit status 1. Descriptors are no limit: a session on pipes
takes 5 of the 32 a process has (its connection and 4 for the pipes; a pty session, 3).

### File transfer

The `sftp` subsystem (SFTP version 3, the one OpenSSH speaks) works, so `sftp` and `scp` (which
uses SFTP in current OpenSSH) copy files to and from the board:

```sh
scp song.mp3 ace:/sd/music/
scp -r photos ace:/sd/home/
scp ace:/sd/home/notes.txt .
sftp ace
sftp> ls /sd
sftp> put report.txt /sd/home/report.txt
```

- The client sees the same tree as [httpd](httpd.md): `/` lists `sd` and `sys`. Relative paths
  start at the home folder (`$HOME`, default `/sd/home`).
- `/sys` is read-only (`Permission denied`), and `/sd` and `/sys` can't be removed or renamed.
- Files are written in place, with no temporary copy: a transfer cut halfway leaves a short file.
- No symbolic links, and permissions and times are not kept: `chmod`, `scp -p` and `sftp`'s
  `chmod`/`chown`/`touch` are accepted and ignored. Folders show as `drwxr-xr-x`, files as `-rw-r--r--`.
- Up to 8 open files or folders per session. Each removal, rename, `mkdir` and `rmdir` is logged.
- Speed is about 170 KB/s, like the other file servers; a big transfer stalls the other sessions
  for the length of one 32 KB read or write.

### Host key

The host key is `/sd/etc/ssh/ssh_host_ed25519_key` (OpenSSH's unencrypted format) with its public line in
`ssh_host_ed25519_key.pub`. It is made on the first start; its fingerprint is in the log at every start.
A key file that is there but cannot be read is an error: `sshd` never overwrites it. Delete both files
to make a new key (clients then see "host key changed").

### Adding your key

From the PC, after a first login with the password:

```
cat ~/.ssh/id_ed25519.pub | ssh USER@HOST 'cat >> /sd/home/.ssh/authorized_keys'
```

(`ssh-copy-id` does not work: it needs a Unix account's `~/.ssh` handling.) The `.ssh` folder must exist:
`mkdir /sd/home/.ssh` once.

### Log

One line per event on standard error: start (port and host key fingerprint), connected, rejected, login
OK (method, and the key's comment), login failed, the session (`shell` or `exec` with the first 80
characters of the command), the exit status, closed. Passwords are never logged.

The other remote-access servers are [telnetd](telnetd.md) and [httpd](httpd.md); [ssh](ssh.md) is the client; [init](init.md#services) can start it at boot.

## Options

| Option | Meaning |
|---|---|
| `-p PORT` | the port to listen on (default: `sshd.port`, else 22) |

## Settings

| Key | Meaning |
|---|---|
| `remote.password` | the password (1 to 64 bytes); optional for `sshd` when `authorized_keys` exists |
| `remote.allow` | `lan` (the default) or `any`, as for [telnetd](telnetd.md#settings) |
| `sshd.port` | the port (default 22) |

## Exit status

0 never (it runs until killed), 1 for a setup error (no SD card, nothing to log in with, an unreadable
host key, a bad setting, the port can't be bound), 2 for a usage error.
