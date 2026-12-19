# Plan: the `sshd` program (14.12c)

## Goal
`sshd [-p PORT]`: an SSH server on the board. It gives a shell (with a pty), runs a command (`ssh ace 'ls /sd'`), and takes logins by Ed25519 key or by the remote password. Needs 14.12b2 (plan `sshd-engine.md`). SFTP is 14.12d/e (plan `sftp.md`): here the `sftp` subsystem is refused.

## Decisions
See networking.md "SSH server (14.12) planned" (`.claude/modules/kernel/networking.md`, Decisions). What the code needs beyond it:
- Shape: copy telnetd's (`programs/sh/telnetd/telnetd.c`):
  - one `poll` loop
  - a `calloc`ed session table of 4 (a static table in `.bss` came up as garbage: OPEN_QUESTIONS "telnetd (8.6a)")
  - `pending_reap` for shells that outlive their session (`telnetd.c:57,84`)
  - the shell spawned with `posix_spawn`, its own process group, the pty slave on fds 0-2 (`telnetd.c:134-151`)
  - `TIOCSWINSZ` on window change (`telnetd.c:170`)
- Config: `remote_conf_load` (`programs/lib/remote/remote.h`) fails when `remote.password` is unset, but `sshd` may run with keys only. Add `remote_conf_load_opt(prog, default_port, c)` to `programs/lib/remote/`: the same, except an unset password leaves `c->password` empty. `test_remote` covers it if the pure part allows; otherwise it is board-tested like `remote_conf_load`.
- Files:
  - `/sd/etc/ssh/ssh_host_ed25519_key`, plus `.pub`. The private key is made on first start with `getentropy` and `hostkey_file.c` (14.12b1). `sshd` creates `/sd/etc/ssh/` if it is missing.
  - `/sd/home/.ssh/authorized_keys`. Use `$HOME` if set, else `/sd/home`. It is re-read at each login try, so an edit applies without a restart.
- Login policy:
  - 3 wrong tries, counted by the engine.
  - A 2 s pause before answering a wrong password: hold the `sshd_auth_reply`, and keep a per-session `reply_at`, as telnetd's login wait does.
  - 60 s from connect to `SSHD_EV_AUTH_OK`, else DISCONNECT "login timed out".
  - Compare the password with `remote_secure_equal`. With no password set, every password try is wrong (and logged as such).
  - A connection from outside `remote.allow`: close right after accept, logged, before any SSH bytes.
  - A 5th connection: the engine is created and DISCONNECTs 11 "too many sessions" right away, so the client sees a reason.
- Startup refusals, each a one-line error on stderr and exit 1:
  - no SD card (no `/sd`)
  - host key unreadable or corrupt (do not overwrite it)
  - no password and no `authorized_keys` file
  - the port is taken
- Session:
  - `shell` with a pty: spawn `sh` with `TERM` from `pty-req` and the window size, starting in `$HOME` (or `/`), as telnetd does.
  - `exec` with a pty: `sh -c CMD` on the pty.
  - `shell` or `exec` without a pty: three pipes (stdin, stdout, stderr), with stderr sent as stream 1.
  - Client EOF closes the write end of the pipe; with a pty it is ignored, as OpenSSH does (the shell sees Ctrl-D only if typed).
  - When the child exits and its output is drained: `exit-status` (the `WEXITSTATUS`, or 128+signal number when signalled: our sh's convention, check `doc/user/apps/shell/sh.md`), then EOF and CLOSE.
  - Flow control: read from the pty or pipes only while `sshd_send` takes bytes. Data from the client waits in a per-session buffer (like telnetd's `TO_PTY_SIZE`) and the engine's window is what limits the client. Writes to the pty go in chunks of at most 64 bytes (`telnetd.c:37`, `PTY_WRITE_MAX`).
- Log: one line per event on stderr, which goes to `/sd/var/log/sshd.log` as a service:
  - start (port, and the host key's fingerprint)
  - connected (peer)
  - rejected (peer, why)
  - login OK (peer, method, key comment or `password`)
  - login failed (peer, method)
  - session start (shell / exec CMD)
  - exit status
  - closed (why)

  Never log passwords; exec commands are cut to their first 80 characters.
- Service: add `sshd = /sys/sh/sshd` to `[services]` in `programs/etc/system.conf`, next to telnetd and httpd. Not in `init.services`.
- Build: `rom.cmake` gets `program_sources_sshd` (the lib/ssh files, Monocypher, the remote lib, `ACE_UTIL_NET`, `ACE_UTIL_B64`), `program_cflags_sshd` (`-w` and the include folders, as ssh has, `rom.cmake:55-60`), and `program_stack_size_sshd 16384`. Measure the peak and record it there.

## Steps
1. `programs/sh/sshd/sshd_keys.[ch]` (pure, host-tested):
   - `ak_find(text, len, key_blob, blob_len, char *comment, size_t cap)`: 1 if an `ssh-ed25519` line of the `authorized_keys` text holds that blob (the comment is copied out); 0 otherwise.
   - Lines with options (the first word is not a key type), other key types, bad base64 and comments are skipped. The skipped-with-options lines are reported through a callback or a count, so the program can log "line N: options not supported".
2. `remote_conf_load_opt` in `programs/lib/remote/`.
3. `programs/sh/sshd/sshd.c`: argument parsing (`-p` through `remote_parse_port`), startup checks, the host key load-or-create, the loop, sessions (pty and pipe paths), the log.
4. `system.conf` service entry; `rom.cmake`.
5. Host test `programs/sh/sshd/test/test_sshd_keys.c` (in `test/host.mk`):
   - a match with a comment, and without one
   - a key that is not in the file
   - an options line skipped and counted
   - `ssh-rsa` lines skipped
   - CRLF line endings
   - an empty file
   - a last line with no newline
6. Board tests:
   - `test/board/sshd.t` (sh side): `sshd -p 0` and a bad port print usage; with no password and no `authorized_keys`, it refuses with that message. Fixture: rename the file if present and restore it.
   - `test/board/test_sshd.py` (Pi side, like `test_ssh.py`): the battery writes the `remote.password` it needs and a throwaway key's `.pub` line into the board's `authorized_keys` (through sh, `echo '...' >> file`; the UART runner's echo check copes with ~100-character lines), then starts `sshd -p 2222 &`. Each check uses the Pi's stock `ssh` with `-o UserKnownHostsFile=<tmp> -o StrictHostKeyChecking=accept-new -p 2222`:
     - key login: `ssh -i key ace 'echo hi'` prints `hi`, exit 0
     - `ssh ace 'exit 3'` returns 3
     - `ssh ace 'ls /nope'` puts the error on stderr, not stdout
     - `echo abc | ssh ace 'cat'` gives `abc` (stdin through a pipe, then EOF)
     - `ssh -tt ace` (pty): type `echo $TERM`, see the client's TERM; send `exit`
     - password login through `SSH_ASKPASS=<script> SSH_ASKPASS_REQUIRE=force` with `-o PubkeyAuthentication=no`: the right password works; a wrong one fails after 3 tries (and takes ≥ 6 s)
     - a key not in the file → `Permission denied`
     - `ssh -L 1:localhost:1` → the forwarding is refused but the shell still works
     - 5 connections at once: the 5th sees "too many sessions"
     - `sftp` is refused (until 14.12e)
     - restart `sshd`: same host key (the known_hosts entry still matches)
   - Restore `authorized_keys` and the password after the run.
7. `doc/`:
   - new `doc/user/apps/shell/sshd.md`, in the style of `telnetd.md`: synopsis, description, login (keys, password), files, settings (`sshd.port`, `remote.*`), log, examples (add a key from the PC: `ssh-copy-id` does not work because there is no `~/.ssh` handling on our side, so show `cat ~/.ssh/id_ed25519.pub | ssh ace 'cat >> /sd/home/.ssh/authorized_keys'` after a password login), exit status
   - add it to `doc/README.md` and the shell programs' index (`doc/user/apps/shell/README.md`)
   - `doc/user/configuration.md`: `sshd.port`; the `remote.*` rows now name `sshd` too, and the password row says it is optional for `sshd`
   - `doc/user/apps/shell/telnetd.md`: one line pointing to `sshd` as the encrypted alternative
8. Code map in `networking.md` ("SSH server" section): `programs/sh/sshd/` files; `test_sshd.py`, `sshd.t`. COVERAGE: add `sshd.t` and `test_sshd.py`.

## Open
- `ssh-copy-id`: it runs `sh -c` with `mkdir -p ~/.ssh` and `cat >>` etc.; our sh may or may not handle its script. Try it by hand once; if it works, use it in the doc.
- Exit status for a signal-killed child: confirm what our sh and kernel report before coding 128+N.
