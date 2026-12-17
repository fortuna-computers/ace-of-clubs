# 17.2b: `ftp`, the command-line FTP client, and its test server

## Goal
`/sys/sh/ftp`: one-shot downloads, listings and uploads by URL, and an interactive `ftp>` prompt with the BSD commands. Plus the test-only server `/sys/tests/ftpserv.lua` and the board test `ftp.t`, which also covers the 17.2a library on the board.

Needs 17.2a2.

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP (17.2)": both styles in one program, the test server, the CLI defaults (password prompt, `get` naming and overwrite, progress, no `mget`).
- Usage (exit 2 and a usage line on stderr for anything else):
  ```
  ftp [-qv] URL [FILE]       a file URL: download to FILE (default: the base name; "-": stdout)
                             a folder URL (empty path or ending in /): list it, one name per line
  ftp [-qv] -l URL           list in long form: type, size, date, name
  ftp [-qv] -u FILE URL      upload FILE; a URL ending in / gets FILE's base name
  ftp [-v] [HOST [PORT]]     interactive (also: no argument)
  ```
  `-q` no progress meter; `-v` trace the dialog on stderr (`ftp_set_trace`). A file URL whose RETR fails with ENOENT but whose path `ftp_cwd` accepts is listed instead (a folder given without the slash).
- Password: the URL's user without a password -> `Password: ` on stderr with echo off (`tcgetattr`/`tcsetattr` clearing ECHO, the way `programs/sh/ssh/ssh.c:47` changes the mode; restored on every exit path); not a tty -> the password is "".
- Progress: when stderr is a tty and not `-q` and the output isn't stdout, one line rewritten with `\r`: `NAME  123 KB / 456 KB  27%  45 KB/s` (total unknown: no percent), cleared at the end (fetch's meter, `programs/sh/fetch/fetch.c:306`, is the model; check if its formatting can be shared through `sdk/util/` before writing a second one — ask if that means moving code).
- Messages: `ftp: HOST: reason` or `ftp: PATH: server text` (`ftp_error`), exit 1. A download that fails removes the partial file (not stdout).
- Long listing line: `d          -  2026-12-17 10:04  name` / `-      12345  2026-12-17 10:04  name` / `l` for links (date in local time, "?" for unknown, `-` for unknown size). Listings print in server order.
- Interactive: prompt `ftp> ` on stdout only when stdin is a tty; commands read with `fgets` (one per line, words split on spaces, `"..."` quotes a name with spaces). Commands: `open HOST [PORT]`, `user NAME [PASS]` (asks when PASS is missing), `close`, `ls [PATH]`, `dir [PATH]` (long form), `cd PATH`, `pwd`, `lcd [PATH]` (no path: `$HOME`), `lpwd`, `get REMOTE [LOCAL]`, `put LOCAL [REMOTE]`, `mkdir`, `rmdir`, `rm`, `rename FROM TO`, `size PATH`, `verbose` (toggles the trace), `help`, `quit`/`bye`/EOF. `open` logs in anonymously; `user` logs in again as NAME (a new session). A command needing a session without one: `not connected`. A dead session (ENOTCONN after a failure) says `connection lost; use open` and closes it. Errors print and the prompt continues; the exit code is 1 if the last command failed, else 0 (so a here-document script can be checked).
- Stack: `set(program_stack_size_ftp 16384)` in `kernel/main/rom.cmake` (like fetch, `:31`); measure and record the peak.
- `programs/tests/ftpserv.lua` (LuaSocket and `posix.so`; packed into `/sys/tests` as a plain file): `lua /sys/tests/ftpserv.lua PORT ROOT [FLAG...]`, one client at a time, loopback only, until killed or `-once` ends it after the first client's QUIT. Commands: USER, PASS (any user; user `bad` gets 530), SYST, FEAT, OPTS, TYPE, PWD, CWD, CDUP, EPSV, PASV, LIST, NLST, MLSD, RETR, STOR, SIZE, DELE, MKD, RMD, RNFR, RNTO, NOOP, QUIT; others 502. Paths confined to ROOT (`..` above it: 550). Flags: `-nomlsd` (no MLSD in FEAT, MLSD 500), `-noepsv` (EPSV 500), `-dos` (LIST in DOS format), `-drop` (RETR closes the data connection after 1 KB and replies 426), `-slow` (RETR sends 1 KB per second). It prints one line per command on stdout (`> CMD ARG`, PASS as `****`) for the test to check. Model: the server half of `programs/tests/luasocket.lua:11`.

## Steps
1. `programs/sh/ftp/ftp.c` (arguments, one-shot), `ftp_shell.[ch]` (the interactive loop and its command table: name, min/max args, handler, help text), `ftp_fmt.[ch]` (pure: long-listing line, quoted-word splitting; host-tested in `programs/sh/ftp/test/test_ftp_cli.c`, entry in `test/host.mk`).
2. `kernel/main/rom.cmake`: `set(program_sources_ftp ${ACE_FTP})` (next to fetch's, `:80`) and the stack size.
3. `programs/tests/ftpserv.lua` as above.
4. Board test `test/board/ftp.t` (no Wi-Fi; `% timeout 60`; each case starts `lua /sys/tests/ftpserv.lua 5400 $PWD/ftproot [flags] > LOG &` then `sleep 2`, and kills it at the end; scratch files in the test's current folder, as `gopher.t` keeps `MENU` and `REQ`; check how `run.py` sets that folder):
   - get: a 70 KB file byte-exact (`cmp`); to stdout (`-`) through `wc -c`; LOG shows `> TYPE I`, `> EPSV`, `> RETR /big.bin`.
   - list: folder URL prints names; `-l` long form with a `d` line; `-nomlsd` uses LIST (LOG has `> LIST`) with the same names; `-dos` the same names; `-noepsv` falls back (LOG has `> PASV`).
   - folder URL without the slash is listed.
   - upload with `-u`, then `cmp` in ROOT; to a folder URL ending in `/`.
   - errors: missing file -> exit 1, message has the server text, no partial file; user `bad` -> exit 1 with `530`'s text; refused port -> exit 1 `ftp: 127.0.0.1: ...`; `-drop` -> exit 1, the partial file removed.
   - interactive by here-document: `open`, `cd sub`, `pwd`, `ls`, `mkdir new`, `put`, `rename`, `rm`, `rmdir`, `size`, `get`, `quit`; the checks see each result and the final ROOT state; a command after `close` -> `not connected`.
   - usage: `ftp -u` alone -> exit 2.
   - Add the file to `.claude/COVERAGE.md` and the hand checks to "Checks by hand": a real server over Wi-Fi (e.g. `ftp://ftp.gnu.org/gnu/` listing and a small get), the password prompt hiding input, the progress meter.
5. Docs: new `doc/user/apps/shell/ftp.md` (usage, the one-shot forms, the interactive commands, password prompt, limits: passive only, binary only, plain FTP sends the password unencrypted); link it from `doc/README.md`'s shell list (`:25`, after fetch), `doc/user/apps/shell/README.md` and `doc/user/network.md`'s program table. `doc/developer/lua/` gets nothing. `ftpserv.lua` is mentioned in `test/board/README.md` if it lists the test helpers.
6. Code map in `.claude/modules/apps/ftp.md`: the program's files, the test, `ftpserv.lua`, the stack peak.

## Open
Nothing new.
