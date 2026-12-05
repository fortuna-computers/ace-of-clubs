# Done

Finished roadmap sections, moved here whole from `doc/TASKS.md` once every task in them is checked. Numbers stay as they were.

## Track A: software

### 2. Process environment
What the shell (3) needs from the kernel.
- [x] 2.1 TTY: end of file (Ctrl-D) in canonical mode; today no program can see end of input (Lua's REPL is left with `os.exit()`).
- [x] 2.2 Per-process current directory, so programs take relative paths (`lua t.lua`, Lua's `./?.lua`). kshell only passes its current directory to the programs it starts; no new kshell commands.
- [x] 2.3 Per-process fd table, with `open`/`read`/`write`/`close` exported to programs.
- [x] 2.4 Pipes (first piece of IPC; the shell's `|` needs them).
- [x] 2.5 Audit sbase's ABI needs: read sbase (tools in 3.3 and its `libutil`/`libutf`) and list the libc and POSIX calls they use that we don't export yet. Sets the scope of 2.6 and feeds 4.1. Result in `doc/modules/apps/coreutils.md`.
- [x] 2.6 `stat`, `opendir`/`readdir`, `errno` exported to programs, plus what 2.5 found that the shell and first tools need. Moved: each call is exported by the 3.3 task that first needs it (each lists its needs; DECISIONS 2026-12-05). `errno` already works (`__errno`).
