# Plan: `ps` and `kill` in the shell (18.6.1)

## Goal

Two shell commands: `ps` lists the processes, `kill` stops one. Decision:
`modules/apps/coreutils.md` "ps and kill (18.6.1)".

## Facts (checked)

- `ace_proc_list` and `ace_proc_info_t` (`sdk/include/ace/proc.h:14-29`): pid, parent, pgid,
  name (15 chars), state (RUNNING / EXITED / KILLED), exit code, PSRAM and fast RAM bytes,
  threads. At most 16 processes.
- Stopping one is the standard `kill()` (`proc.h:1-2`; `doc/developer/posix/signal.md` lists the
  signals that exist).
- kshell already has `ps` and `kill` (`kernel/kshell/kshell.c:353-356`): look at its columns,
  for a familiar layout.
- sbase's `kill.c` is in `programs/sbase/` and not ported (`kernel/main/rom.cmake:322-324`,
  `sbase_tools`). A program is a folder under `programs/sh/` (`rom.cmake:3`).
- Settings > Processes uses the same call (`programs/wm/settings/page_processes.c`).

## Steps

1. `programs/sh/ps/ps.c`: `ps` with no options. Columns `PID PPID STATE THR MEM NAME`;
   STATE `run`, `exit N`, `killed`; MEM is PSRAM + fast in KB (`fmt_size` style from
   `sdk/util/size_util.h` or `fmt_util.h` if it links simply), sorted by pid. Unknown
   option: usage on stderr, exit 1. A pure `ps_format_row()` for the host test.
2. Port sbase `kill`: add it to `sbase_tools`; fix what it needs (signal names table: check
   what `<signal.h>` defines; `kill -l` lists those). A signal the kernel lacks gives
   `kill: SIGxxx: invalid signal` (sbase's own message).
3. Check no `sh` builtin named `kill` shadows it (grep `programs/sh/sh/` for builtins).
4. Tests: host test for `ps_format_row`; board, in the shell/coreutils `.t`:
   `sleep 30 &`, `ps | grep sleep` shows it, `kill PID`, `ps | grep -c sleep` is 0;
   `kill -l` lists `TERM` and `KILL`; `kill 9999` fails with exit 1.
5. Docs: `doc/user/apps/shell/ps.md` and `kill.md` (new pages, listed in
   `doc/user/apps/shell/README.md` and `doc/README.md`), following `.claude/DOCUMENTATION.md`.
