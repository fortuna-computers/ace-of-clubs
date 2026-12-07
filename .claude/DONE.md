# Done

Finished roadmap tasks, moved here from `.claude/TASKS.md` under their section heading. Numbers stay as they were.

## Track A: software

### 1. Housekeeping
- [x] 1.1 Check `gpu` on the board: loopback jumper GPIO 11→13 with BUSY (18) to GND (`gpu send` returns what it sent), then the real card (`gpu send f3 2a ff ff` → `2A` back; `gpu demo`).
- [x] 1.2 Report upstream: the elf_loader `.text` rounding bug and the GNU ld 2.45 `.eh_frame` crash (`.claude/modules/kernel/loader.md`). Dropped: kept as permanent workarounds (DECISIONS 2026-12-05).
- [x] 1.3 Review `.claude/OPEN_QUESTIONS.md` (TTY input choices, kshell choices).
- [x] 1.4 kshell: more inspection commands (heap, tasks); Ctrl-C to stop its own long output (`ram`, `cat`).

### 2. Process environment
What the shell (3) needs from the kernel.
- [x] 2.1 TTY: end of file (Ctrl-D) in canonical mode; today no program can see end of input (Lua's REPL is left with `os.exit()`).
- [x] 2.2 Per-process current directory, so programs take relative paths (`lua t.lua`, Lua's `./?.lua`). kshell only passes its current directory to the programs it starts; no new kshell commands.
- [x] 2.3 Per-process fd table, with `open`/`read`/`write`/`close` exported to programs.
- [x] 2.4 Pipes (first piece of IPC; the shell's `|` needs them).
- [x] 2.5 Audit sbase's ABI needs: read sbase (tools in 3.3 and its `libutil`/`libutf`) and list the libc and POSIX calls they use that we don't export yet. Sets the scope of 2.6 and feeds 4.1. Result in `.claude/modules/apps/coreutils.md`.
- [x] 2.6 `stat`, `opendir`/`readdir`, `errno` exported to programs, plus what 2.5 found that the shell and first tools need. Moved: each call is exported by the 3.3 task that first needs it (each lists its needs; DECISIONS 2026-12-05). `errno` already works (`__errno`).

### 3. Shell → needs 2
- [x] 3.1 Environment variables (`getenv`); PATH needs them.
- [x] 3.2 Userland shell, our own (no reused shell; DECISIONS 2026-12-05): quoted arguments (`lua -e "print(1)"`), PATH search (programs in `/sys` from any directory), `|`, `<`/`>`, `&`, exit codes. Parser modeled on xv6's `sh.c` (tokenizer → command tree → runner), commands started with spawn, no `fork`. Needs `stat` or `access` for the PATH search. Variable PS1 determines the shell, we can set things like \w = current dir.
  - [x] 3.2.1 How spawn gives the child its fds (the shell rewires 0/1/2 with `dup2` around the spawn, or `proc_spawn_file` takes an fd map like `posix_spawn_file_actions`); settles `dup`/`dup2`. Major interface decision. Kernel side settled in 2.4: `proc_spawn_file` takes the caller's three fds for 0/1/2 (DECISIONS 2026-12-05, "Spawn passes three fds"); left: the program-facing spawn/wait and `dup`/`dup2`.
- [x] 3.3 coreutils from sbase (suckless, MIT; DECISIONS 2026-12-05): separate small programs, ported one at a time; each task exports the calls it needs (from the 2.5 audit, `.claude/modules/apps/coreutils.md`). Tools sbase lacks are borrowed from OpenBSD. sbase has every tool below (checked in 2.5); check options when starting each.
  - [x] 3.3.1 Port setup: sbase's shared libraries (`libutil`, `libutf`) and a build rule that makes each tool its own ELF in `/sys` (ABI list done in 2.5). Also the port's compat header (newlib gaps: `getline` declaration, `SSIZE_MAX`, `_POSIX_ARG_MAX`, `UTIME_NOW`/`UTIME_OMIT`, `<sys/sysmacros.h>`) and a fix for newlib calls that allocate inside (`strndup`, `getline`, `regcomp`, `fmemopen`, `tsearch`, `setenv`) bypassing tracked memory (coreutils.md).
  - [x] 3.3.2 `echo`: print its arguments. Needs no new exports.
  - [x] 3.3.3 `true` / `false`: exit 0 / 1 (for exit-code tests in the shell). Needs no new exports.
  - [x] 3.3.4 `cat`: copy files (or stdin) to stdout. Needs no new exports.
  - [x] 3.3.5 `ls`: list directory contents, `-l` with size and date. Needs: `stat`, `lstat`, `opendir`/`readdir`/`closedir`, `readlink`, `strndup`, `getpwuid`/`getgrgid` (stubs).
  - [x] 3.3.6 `pwd`: print the current directory. Needs: `stat`.
  - [x] 3.3.7 `mkdir`: create directories (`-p` for parents). Needs: `mkdir`, `stat`, `umask` (stub).
  - [x] 3.3.8 `rmdir`: remove empty directories. Needs: `rmdir`, `dirname`.
  - [x] 3.3.9 `rm`: remove files (`-r` for trees). Needs: `stat`, `strndup`, and for `-r` the `*at` calls (`openat`, `fstatat`, `faccessat`, `unlinkat`, `fdopendir`, `readdir`/`closedir`): directory fds in the kernel, or rewrite `libutil`'s `recurse.c`/`rm.c` on paths (decide when reached).
  - [x] 3.3.10 `cp`: copy files (`-r` for trees). Needs: `stat`, `mkdir`, `unlink`, `access`, `creat`, `basename`, `opendir`/`readdir`/`closedir`, `readlink`, `fstatat`, `utimensat`; stubs for `chmod`, `chown`, `lchown`, `symlink`, `mknod`; `-r` needs the `*at` choice (3.3.9).
  - [x] 3.3.11 `mv`: move or rename files. Needs: what `cp` (3.3.10) and `rm` (3.3.9) need (cross-volume moves copy then remove), plus `strndup`.
  - [x] 3.3.12 `touch`: create an empty file or update its time. Needs: `stat`, `utimensat`, `futimens`, `strptime`, `strtoll`; patch for `tm_gmtoff`/`tm_zone` (newlib's `struct tm` lacks them).
  - [x] 3.3.13 `head`: first lines of a file. Needs: `getline`, `strtoll`.
  - [x] 3.3.14 `tail`: last lines of a file. Needs: `fstat`, `strndup`, `strtoll`.
  - [x] 3.3.15 `wc`: count lines, words and bytes. Needs no new exports.
  - [x] 3.3.16 `grep`: print lines matching a regular expression (needs `regcomp`). Needs: `regcomp`/`regexec`/`regerror`, `fmemopen`, `getline`, `strcasecmp`, `strncasecmp`, `strndup`.
  - [x] 3.3.17 `sed`: stream editor: substitute and edit lines (needs `regcomp`). Needs: `regcomp`/`regexec`/`regerror`/`regfree`, `fmemopen`, `getline`, `strndup`.
  - [x] 3.3.18 `sort`: sort lines. Needs: `getline`, `strndup`.
  - [x] 3.3.19 `uniq`: drop or count repeated adjacent lines. Needs: `getline`, `strndup`, `strtoll`.
  - [x] 3.3.20 `cut`: pick fields or columns from each line. Needs: `getline`.
  - [x] 3.3.21 `tr`: translate or delete characters. Needs no new exports.
  - [x] 3.3.22 `tee`: copy stdin to stdout and to files. Needs: `strndup`.
  - [x] 3.3.23 `od`: dump a file in hex/octal (`od -A x -t x1z` for a hexdump; replaces kshell's `catb`). Done: sbase has no `z`; `od -A x -t x1 -t c` instead. Needs: `strndup`.
  - [x] 3.3.24 `cmp`: compare two files byte by byte. Needs no new exports.
  - [x] 3.3.25 `basename` / `dirname`: strip a path to its last part / its directory. Needs: `basename`, `dirname` (not in newlib).
  - [x] 3.3.26 `date`: print the date and time (setting it stays with `clock`). Needs: `strtoll`, `setenv` (3.1); `clock_settime` for `-s` (may just fail: setting stays with `clock`).
  - [x] 3.3.27 `sleep`: wait N seconds. Needs: `strtoll`.
  - [x] 3.3.28 `printf`: formatted output from the shell. Needs: `strndup`, `strtoll`.
  - [x] 3.3.29 `test` / `[`: check files and compare values; exit code is the answer. Needs: `stat`, `lstat`, `faccessat`, `strtoll`.
  - [x] 3.3.30 `env` / `printenv`: show the environment (needs 3.1); `env` running a command needs spawn instead of `exec`. Needs: `environ`, `putenv`, `unsetenv` (3.1); `env CMD` needs `execvp` replaced by spawn (3.2.1).
  - [x] 3.3.31 `which`: show which file PATH finds for a command. Needs: `faccessat`, `fstatat`, `strndup`.
  - [x] 3.3.32 `find`: walk directories and select files (`-exec` needs spawn instead of `fork`). Needs: `stat`, `lstat`, `opendir`/`readdir`/`closedir`, `fnmatch`, `basename`, `strndup`, `umask`, `getpwnam`/`getgrnam`/`getpwuid`/`getgrgid` (stubs), `environ`; `-exec` replaces `fork`/`execvp`/`waitpid` with spawn (3.2.1); `sysconf`.
  - [x] 3.3.33 `xargs`: build command lines from stdin and run them (uses spawn instead of `fork`). Needs: `strndup`, `strtoll`, `sysconf`; `fork`/`execvp`/`waitpid` replaced by spawn (3.2.1).
  - [x] 3.3.34 `du`: disk usage of files and directories. Needs: `fstatat`, `openat`, `fdopendir`, `readdir`/`closedir`, `strndup`, `strtoll`, `tsearch`; the `*at` choice (3.3.9).
  - [x] 3.3.35 `seq`: print a sequence of numbers. Needs: `strtoll`.
  - [x] 3.3.36 `strings`: printable strings in a binary (also counts for 3.5). Needs: `strndup`, `strtoll`.
  - [x] 3.3.37 Terminal API for programs (prerequisite of `vi`). **Done 2026-12-05: `tcgetattr`/`tcsetattr` (termios subset: `ICANON`, `ECHO`, `ISIG`, `ICRNL`, `VMIN`/`VTIME`), `ioctl(TIOCGWINSZ)` from the size reports the terminal sends (DECISIONS).** Original text: raw/canonical and echo switch (`tcgetattr`/`tcsetattr`, or an `ioctl` on the TTY's `tty_set_mode`), window size (`ioctl(TIOCGWINSZ)`; the TTY has no size today, fall back to asking the terminal with `ESC[6n`), and a read with timeout (`poll`/`select` or `VMIN`/`VTIME`) to tell a bare Esc from an arrow-key sequence. The TTY already has raw mode and a read timeout inside the kernel; this exports them to programs. Interface decision: interview first.
  - [x] 3.3.38 `vi`: **Done 2026-12-05: neatvi in `/sys/vi` (DECISIONS); no `:!`/filters yet.** simple modal editor (normal/insert/command modes, `:w` `:q` `:wq`, movement, `x` `dd` `yy` `p`, `/` search, ANSI escapes for drawing). sbase has no `vi`: reuse a small existing one rather than write it. Candidates to check when starting: toybox `vi` (0BSD, permissive); BusyBox `vi` (GPLv2: licence conflict with the rest, so probably not). New third-party code needs Andre's OK. Needs: 3.3.37; `fopen`/`fread`/`fwrite`, `stat`, `rename` (save through a temp file), `realloc`; `strndup`/`getline` if the port uses them (tracked-memory fix from 3.3.1). Also covers most of 3.4 (nano-sized editor): decide then whether 3.4 becomes this one.
- [x] 3.4 Text editor (nano-sized, terminal). Seed of the IDE (9.5). **Done by 3.3.38 (`vi`, Andre's choice 2026-12-05); the IDE (9.4) picks its own editor later.**

### 3.7 Init and boot
- [x] 3.7 `init` replaces kshell as process 1 (kshell runs as process 1 today only so it can wait for its children). **Done 2026-12-05: `/sys/init` is pid 1 and runs `sh`; kshell is entered on demand (BOOT button, sh's `kshell`) on its own virtual TTY.**
- [x] 3.8 Boot runs the shell on the terminal instead of kshell; kshell stays reachable for emergencies (when the shell exits, or a key; settle when reached). **Done with 3.7: init starts a new `sh` when it exits; the BOOT button or sh's `kshell` enters kshell.**
- [x] 3.9 sh aliases and a start file. **Done 2026-12-05: `alias`/`unalias`, `$HOME/.shrc` (`HOME=/sd/home` from init; DECISIONS).**

### 4. Stable OS API v1 → needs 2, 3
- [x] 4.1 Review `symbols.txt` together (a separate discussion; also the program build flags, `<ace.h>`, the libc calls with nothing behind them and `clock()`, see OPEN_QUESTIONS), then write it down as a documented, versioned ABI (`.claude/modules/kernel/syscalls.md`). **Done 2026-12-06: decisions in DECISIONS 2026-12-05/06; `syscalls.md` documents v1 (a draft until frozen, OPEN_QUESTIONS "ABI v1 freeze").**
- [x] 4.2 Program SDK: headers plus a build snippet to compile a program outside the firmware tree. Picks the SDK folder and moves `src/programs/include/` (`<ace.h>`, `<ace/AREA.h>`, our `termios.h`, `sys/ioctl.h`) there (DECISIONS 2026-12-05). **Done 2026-12-06: `sdk/` (headers, `symbols.txt`, `ace.mk` and `ace-program.cmake`, `example/`; `sdk/README.md`).**

### 5. Lua C modules → needs 4
- [x] 5.1 A C module must link against symbols in the Lua process (`lua_pushnumber`...), not only the kernel: the shared-libraries question in `loader.md`, plus the Xtensa literal-pool problem. Major decision. Cheap alternative: the module receives a function table from Lua instead of linking by name. **Done 2026-12-06: kernel `dlopen`/`dlsym`/`dlclose`/`dlerror` (`<dlfcn.h>`), modules resolved against the program's functions then the kernel's, one copy per process; Lua `require` of `.so` modules; SDK `ace_lua_module()`; `/sys/lualib`.**

### 6. Processes, part 2 → needs 2
- [x] 6.1 Crash isolation: a program that faults (bad pointer, illegal instruction) is killed, not the whole chip.
- [x] 6.3 IPC: POSIX message queues as fds, named in `/mq`, the `mq` command and Lua `posix.mq_*` (DECISIONS 2026-12-06 "IPC message queues"; `ipc.md`; `test/board/ipc.t`).
- [x] 6.2 Threads: a pthreads subset and C11 `<threads.h>` (DECISIONS 2026-12-06 "Threads"; `processes.md` "Threads"; `test/board/threads.t`).

### 7. Config storage → needed by 8 and 9.6
- [x] 7.1 One place for settings (timezone, boot-to-GUI; Wi-Fi credentials stay in ESP-IDF's NVS): `/sys/etc/system.conf` under `/sd/etc/system.conf`, `ace_config_*`, `config` command, Lua `ace.config_*` (DECISIONS 2026-12-06, `modules/kernel/config.md`).

### 13. kshell rewrite → needs 3.6, 3.7, 3.8
- [x] 13.1 Rewrite kshell as a stop-the-world kernel monitor for emergencies, debugging and temporary feature tests: a top-priority kernel task (not a process) that freezes every other task by starvation and resumes them exactly on exit; its own polled UART console (no TTY; TTY_KSHELL removed); memory, tasks, heap, ps/kill, card rescue, file commands, gpu, date, a small `edit` editor and a `test` section; runs no programs. 9.6's button enters it. Done 2026-12-06: `.claude/modules/kernel/kshell.md`.
