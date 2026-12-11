# Plan: the `ssh` program (task 8.12c)

Last of three tasks for the SSH client (8.12). Needs 8.12a (`ssh-crypto.md`:
`getentropy`, Monocypher, crypto helpers) and 8.12b (`ssh-proto.md`: the
I/O-free engine `ssh_proto` and `known_hosts`). Key login and `ssh-keygen`
are task 8.12d (not planned).
Decisions: DECISIONS "SSH client (8.12)". Read it first.

## Goal

`/sys/ssh`, a C program in `programs/ssh/` that does the I/O around the
engine: name lookup and connect, the host-key question and
`known_hosts`, password prompts, the terminal (raw mode, window size,
OpenSSH's `~` escapes), and the exit status. No libvterm: like `telnet`,
`ssh` passes bytes through and the terminal it runs in (the card's, or
`term`) does the escape sequences.

## Behavior (Andre's choices)

- `ssh [-p port] [-l user] [user@]host [command...]`. Words after the host
  are joined with spaces into the remote command (as OpenSSH does).
  User: `user@`, else `-l`, else config key `ssh.user`, else error
  `ssh: no user name: use user@host or config set ssh.user NAME`.
  No default for `ssh.user` in `/sys/etc/system.conf` (just document the key
  in a comment there, like other keys).
- Pty: asked for when there is no command and stdin is a tty; TERM from the
  environment (`xterm` if unset), size from `TIOCGWINSZ` (80x24 if that
  fails), rechecked every second (no SIGWINCH), sent as `window-change`.
  No command and stdin not a tty: shell without a pty, plus OpenSSH's note
  "Pseudo-terminal will not be allocated because stdin is not a terminal."
- With a command: no pty, stdin is forwarded until EOF, then `CHANNEL_EOF`
  (so `echo hi | ssh h cat` works). Remote stdout → our stdout, remote
  stderr → our stderr.
- Exit status: the remote command's; 255 for ssh's own errors (OpenSSH's
  convention), and for a remote `exit-signal` (message "ssh: remote command
  killed by signal TERM").
- **Host keys**: `$HOME/.ssh/known_hosts` in OpenSSH's format (8.12b's
  `kh_*`). Name `host` for port 22, `[host]:port` otherwise; the host as
  typed (not the resolved address).
  - Unknown (or only other key types, with a line saying so):
    ```
    The authenticity of host 'NAME (ADDR)' can't be established.
    ED25519 key fingerprint is SHA256:....
    Are you sure you want to continue connecting (yes/no)?
    ```
    `yes` saves and goes on, `no` or EOF ends (255, "Host key verification
    failed."), anything else asks "Please type 'yes' or 'no': ". Without a
    terminal on stdin: no question, end with "ssh: host key for NAME is not
    known and there is no terminal to ask" (255).
    Saving: create `$HOME/.ssh` if missing, append `kh_line`, then
    "Warning: Permanently added 'NAME' (ED25519) to the list of known hosts."
    on stderr. No `$HOME` (no SD card) or a write error: ask anyway, then say
    "ssh: not saved: <why>" and go on.
  - Changed: refuse loudly, no override:
    ```
    @@@ WARNING: THE HOST KEY FOR NAME HAS CHANGED @@@
    Someone could be eavesdropping on you (man-in-the-middle), or the
    server's key was replaced. New key fingerprint: SHA256:...
    If you trust the change, remove the old line for NAME from
    /sd/home/.ssh/known_hosts.
    Host key verification failed.
    ```
    (the real path of the file), exit 255.
- **Password / keyboard-interactive prompts**: on the terminal, echo off,
  read byte by byte in raw mode by our own small reader (Enter ends,
  Backspace erases, Ctrl-U clears, Ctrl-C or Ctrl-D aborts with 255 after
  restoring the terminal), at most 255 bytes, wiped after use. Prompts with
  echo on read the same way but echo. Without a terminal: "ssh: no terminal
  to ask for a password" (255). After a failed try:
  "Permission denied, please try again." (OpenSSH's text).
- **Escapes** (OpenSSH's, only with a pty): recognized right after Enter
  (CR or LF sent) or at the session's start. `~.` disconnects
  ("Connection to NAME closed."), `~~` sends one `~`, `~?` prints the list
  (`~.`, `~?`, `~~`) with CR LF line ends; `~` + anything else sends both.
- Raw mode during the pty session: as telnet does (`programs/telnet/telnet.c`:
  `ICANON | ECHO | ISIG` off), restored before every exit path and before
  printing the closing message. No `atexit` in the SDK: restore explicitly.
- Timeouts: 30 s from connect to the end of key exchange ("ssh: timed out
  waiting for NAME"). No timeout after that.
- Messages name what failed: "ssh: cannot resolve NAME: ...",
  "ssh: connect to NAME port P: Connection refused", the engine's
  `ssh_error()` text prefixed with "ssh: ".

## Steps

1. `programs/ssh/ssh_args.c/.h` (pure, host-tested): parse argv into host,
   port (1-65535, else "bad port"), user, command (joined); `user@host`
   split at the last `@`; usage text. Errors exit 255.
2. `programs/ssh/ssh.c`: main, connect (`getaddrinfo` + `connect`, every
   address in turn), the poll loop (socket + stdin, 1 s timeout for the
   window-size check, POLLOUT while `ssh_output` has bytes), event handling,
   the terminal and escape logic (escape state machine in `ssh_args.c` or a
   tiny `ssh_escape.c`, host-tested), known_hosts file I/O (read whole file,
   at most 64 KB; larger → "known_hosts too big", treated as unreadable).
3. Build: add `ssh` to the ROM programs (`kernel/main/rom.cmake`):
   `program_sources_ssh` with `sdk/monocypher/*.c`; warnings: if Monocypher
   trips `-Werror` under `-Wextra`, use `program_cflags_ssh -w` with a
   comment as for `vtdump`, and keep our files warning-free through
   `make test`'s `HOST_CFLAGS`. `program_stack_size_ssh 16384` to start;
   measure the peak (as fetch's comment did) and record it.
4. `/sys/etc/system.conf`: a comment for `ssh.user`.
5. Board tests (below), host tests for args and escapes.
6. Code map in `networking.md` "SSH client (8.12)"; add a short `ssh`
   paragraph like telnet's there (options, files, exit codes, tests).

## Tests

**Host** (`make test`): `test_ssh_args.c` (forms: `h`, `u@h`, `a@b@h` →
user `a@b`, `-l` with `user@` (`user@` wins), `-p 0`, `-p 70000`,
`-p x`, missing host, command words joined, `--`), escapes (`~.` at start,
after CR, after LF, not mid-line; `~~`; `~?`; `~x` → `~x` sent; a `~` at the
end of a read buffer followed by `.` in the next read).

**Board, no network** (`test/board/ssh.t`, loopback, like `telnet.t`):
usage (no args → 255 and the usage line); no user and no `ssh.user` → the
message; `config set ssh.user` then the resolve error for `nosuch.invalid`
(unset at the end); `-p 1 127.0.0.1` → connection refused; a `nc -l` server
sending `hello\r\n` then closing → "not an SSH server". (The 30 s timeout
is too long for the battery: by hand only.)

**Board, real OpenSSH** (`test/board/test_ssh.py`, like `test_tls.py`:
skipped unless the board is on Wi-Fi and reaches the Pi). The test starts a
private `sshd` as the user running the battery (no root): `/usr/sbin/sshd
-D -e -f CONFIG -p 2222` with a config in a temp dir (`HostKey` made at
start with `ssh-keygen -t ed25519 -N ''`, `PidFile none`, `UsePAM no`,
`PasswordAuthentication yes`, `KbdInteractiveAuthentication no`,
`PubkeyAuthentication no`), and stops it at the end. A non-root sshd can't
check passwords, so every login fails: that is expected (decided with
Andre; real logins are by hand until 8.12d). The tests point `HOME` at a
scratch directory on the card (`/sd/tmp/sshtest`, removed at the end), so
the board's real `known_hosts` is untouched; check how sh sets a variable
for one command or use `export` and restore it.
1. First connect, answer `no`: the fingerprint equals `ssh-keygen -lf` of
   the host key; exit 255; no known_hosts file.
2. Answer `yes`: the "Permanently added" line; the file has
   `[PI]:2222 ssh-ed25519 <base64 of the .pub>`; the password prompt
   `USER@PI's password:` appears; three wrong passwords → "Permission
   denied", 255. (That this works at all proves version, strict kex, ECDH,
   signature, NEWKEYS, the cipher both ways and the auth messages against
   OpenSSH 10.)
3. Second connect: no question, straight to the password prompt; Ctrl-C
   there → 255, and the terminal echoes again (type `echo ok`, see it).
4. Changed key: restart sshd with a new host key → the warning, 255, the
   file unchanged.
5. `HostKeyAlgorithms rsa-sha2-256` (with an RSA key) → "no common host key
   algorithm" naming the server's list; `Ciphers aes128-ctr` → "no common
   cipher".
6. No terminal: `echo | ssh -p 2222 u@PI true` with a fresh `HOME` → the
   "no terminal to ask" message, 255.

**By hand (Andre, listed in STATUS)**: log in to the Pi's real sshd (port
22) with a password; `ls`, `vi` and `top` over it; resize the `term` window
while `vi` runs; `~?`, `~.`, `~~`; `ssh pi false; echo $?` → 1;
`ssh pi 'cat /usr/share/dict/words' | wc -l` (flow control over many
windows); `echo hi | ssh pi cat`; `ssh pi 'kill -TERM $$'` → 255 and the
signal message; a server that drops (unplug the Pi's network) and Ctrl-C.

## Open

- No `-i`, `-o`, `-t`/`-T`, `-v`, port forwarding or agent; added when
  needed (key login with `-i` is 8.12d).
- Hashed known_hosts entries (OpenSSH's `HashKnownHosts`) are skipped, not
  matched: a file copied from Debian (which hashes by default) won't
  vouch for hosts. Matching them needs HMAC-SHA1.
