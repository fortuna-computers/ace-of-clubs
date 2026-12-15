# 16.7c Executable bit in the programs: sh, ls, Files, httpd

Decision: filesystem.md DECISIONS "Executable bit (16.7)" (`.claude/modules/kernel/filesystem.md`,
`## Decisions`). Needs 16.7a (`exec-bit.md`: modes, `access(X_OK)`, `EACCES` on spawn, the
`chmod` tool) and 16.7b (`shebang.md`: `#!` in spawn). Four small program changes, one commit.

## 1. sh (`programs/sh/sh/`)
- `is_file` (`sh.c:~373`) is what `find_program` (`sh.c:380`) tests for the current
  directory and each `PATH` entry: make it "regular file **and** `access(path, X_OK) == 0`"
  (rename it `is_program`). A name containing `/` is still tried as given, so spawn reports
  `EACCES` for it.
- A name without `/` that matches a non-executable file in the current directory or `PATH`, and
  no executable one: still `command not found` (127), as bash does. (Keep it simple: no
  "found but not executable" hint for PATH hits.)
- `spawn_failed` (`sh.c:399`): new case `EACCES` -> `sh: NAME: permission denied (chmod +x
  NAME?)`, exit `EXIT_CANNOT_RUN` (126).
- Tab completion of the first word (`sh_complete.c:129`, the `PATH` walk, and the
  current-directory case if it completes commands there): offer only executable files (folders
  still complete, for paths).
- Host tests (`programs/sh/sh/test/`): if `find_program`/`is_program` are not reachable from the
  host tests, test them on the board only.

## 2. ls (`programs/sbase/ls.c`, the `ACE PATCH` at `:136`)
- `printcolored`: a regular file with any of `0111` gets green (`\033[1;32m`, GNU ls's
  default for executables). Update the patch comment (execute bits exist now) and
  `.claude/modules/apps/coreutils.md`'s decision "`ls` colors by patching sbase" (one line: now
  executables too). `-F` already appends `*` (sbase), nothing to do.

## 3. Files (`programs/wm/files/`)
- `fo_open_with(name, head, n)` (`files_open.c:37`) gets a `bool exec` parameter (the caller,
  `files.c:250`, has the path: `access(path, X_OK) == 0` on a regular file). New order: `exec`
  -> `FO_TERM` (an executable ELF or `#!` script runs in a terminal, as ELFs did); then the
  table as today, **without** the ELF-magic line: a non-executable ELF has NULs, so it opens
  in `hexedit`.
  - GUI programs on the SD card open in `term`, which then starts them; that is what happens
    today for ELFs. No change.
- Copy (`files_ops.c:346`, `open(..., 0666)`): create with `0666 | (source mode & 0111)`
  (the job has the source's `stat`, or take one), so a copied program stays executable (16.7a
  sets the bit from the create mode). Moves on the same volume are `rename()` and keep it.
- Host test `programs/wm/files/test/test_files.c:156-164`: update calls, add: exec ELF -> term,
  non-exec ELF -> hexedit, exec `x.lua` (a `#!` script) -> term, non-exec `x.lua` -> notepad.
- Doc `doc/user/apps/gui/files.md`: what Open does with programs and scripts.

## 4. httpd (`programs/sh/httpd/httpd.c`)
- After a finished upload (`close` + `rename(c->part, fs)`, `httpd.c:401`): if the body began
  with `\x7fELF` or `#!`, `chmod(fs, 0755)`. Keep the first 4 bytes as they arrive in the body
  handler (a `head[4]`, `head_len` in the connection) rather than reopening the file. A
  `chmod` failure is logged to stderr (`httpd: PEER: chmod PATH: ...`) and the upload still
  succeeds.
- `kernel/tools/ace-upload.sh` uploads through httpd: nothing to change there.
- Doc `doc/user/apps/shell/httpd.md`: "uploaded programs and `#!` scripts are marked
  executable".

## 5. Other launchers (check only)
- `wm_start.c:129` (Start menu entries), `ide_run.c:342`, `term.c:128`, `mdview.c:92`: they
  start programs in `/sys` or files the user picks; with `EACCES` they already show an error
  (check each error text names the file; if one shows a bare number, use `strerror`). No other
  change.

## Tests
- `test/board/exec.t` (16.7a's file) gets:
  - `cp /sys/sh/echo /sd/t/e; chmod -x /sd/t/e; cd /sd/t; e hi` -> `sh: e: command not found`,
    `? 127` (current directory skips it); `./e hi` -> `sh: ./e: permission denied (chmod +x
    ./e?)`, `? 126`; `chmod +x e; e hi` -> `hi`.
  - `PATH=/sd/t:$PATH` (sh's syntax for it: check `sh.md`) with a non-exec `/sd/t/ls`
    copy: `ls` still runs `/sys/sh/ls` (skipped in PATH). Restore PATH.
  - `ls -F /sd/t` shows `e*`.
- `httpd.t`: upload an ELF (`/sys/sh/echo` read back over HTTP, or `ace-upload.sh`'s way in
  the test) and a text file; `ls -l` shows `-rwxr-xr-x` and `-rw-r--r--`; run the uploaded
  program. Upload a `#!/sys/sh/lua` script; it runs.
- `files.t`: if it drives Open on a program (check), keep it passing; the host test covers the
  table.
- Check by hand (add to COVERAGE "Checks by hand"): `ls` in a terminal shows programs green;
  double-click in Files on an executable, a non-executable ELF, and a `#!` script.
- Rerun `sh.t`, `sbase.t`, `files.t`, `httpd.t`, `exec.t`.

## Docs (DEVELOP updates them in the same commit)
- `doc/user/apps/shell/sh.md`: command lookup (current dir, then PATH, executables only), exit
  126 and the message, tab completion.
- `doc/user/apps/posix/sbase.md`: `ls` colors executables.
- `doc/user/apps/gui/files.md`, `doc/user/apps/shell/httpd.md` as above.
- `.claude/modules/apps/shell.md`, `files.md`, `coreutils.md`: decisions/Code map lines only
  where they state the old behavior (grep "ELF magic", "no execute bits").
- `.claude/COVERAGE.md`.

## Open
- None.
