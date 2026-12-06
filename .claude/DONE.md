# Done

Finished roadmap sections, moved here whole from `.claude/TASKS.md` once every task in them is checked. Numbers stay as they were.

## Track A: software

### 2. Process environment
What the shell (3) needs from the kernel.
- [x] 2.1 TTY: end of file (Ctrl-D) in canonical mode; today no program can see end of input (Lua's REPL is left with `os.exit()`).
- [x] 2.2 Per-process current directory, so programs take relative paths (`lua t.lua`, Lua's `./?.lua`). kshell only passes its current directory to the programs it starts; no new kshell commands.
- [x] 2.3 Per-process fd table, with `open`/`read`/`write`/`close` exported to programs.
- [x] 2.4 Pipes (first piece of IPC; the shell's `|` needs them).
- [x] 2.5 Audit sbase's ABI needs: read sbase (tools in 3.3 and its `libutil`/`libutf`) and list the libc and POSIX calls they use that we don't export yet. Sets the scope of 2.6 and feeds 4.1. Result in `.claude/modules/apps/coreutils.md`.
- [x] 2.6 `stat`, `opendir`/`readdir`, `errno` exported to programs, plus what 2.5 found that the shell and first tools need. Moved: each call is exported by the 3.3 task that first needs it (each lists its needs; DECISIONS 2026-12-05). `errno` already works (`__errno`).

### 3.7 Init and boot
- [x] 3.7 `init` replaces kshell as process 1 (kshell runs as process 1 today only so it can wait for its children). **Done 2026-12-05: `/rom/init` is pid 1 and runs `sh`; kshell is entered on demand (BOOT button, sh's `kshell`) on its own virtual TTY.**
- [x] 3.8 Boot runs the shell on the terminal instead of kshell; kshell stays reachable for emergencies (when the shell exits, or a key; settle when reached). **Done with 3.7: init starts a new `sh` when it exits; the BOOT button or sh's `kshell` enters kshell.**
- [x] 3.9 sh aliases and a start file. **Done 2026-12-05: `alias`/`unalias`, `$HOME/.shrc` (`HOME=/sd/home` from init; DECISIONS).**

### 4. Stable OS API v1 → needs 2, 3
- [x] 4.1 Review `symbols.txt` together (a separate discussion; also the program build flags, `<ace.h>`, the libc calls with nothing behind them and `clock()`, see OPEN_QUESTIONS), then write it down as a documented, versioned ABI (`.claude/modules/kernel/syscalls.md`). **Done 2026-12-06: decisions in DECISIONS 2026-12-05/06; `syscalls.md` documents v1 (a draft until frozen, OPEN_QUESTIONS "ABI v1 freeze").**
- [x] 4.2 Program SDK: headers plus a build snippet to compile a program outside the firmware tree. Picks the SDK folder and moves `src/programs/include/` (`<ace.h>`, `<ace/AREA.h>`, our `termios.h`, `sys/ioctl.h`) there (DECISIONS 2026-12-05). **Done 2026-12-06: `sdk/` (headers, `symbols.txt`, `ace.mk` and `ace-program.cmake`, `example/`; `sdk/README.md`).**
