# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`doc/STATUS.md` says which milestone is current. Each task has a checkbox (`[x]` done or dropped) and its number written in the text (`- [ ] 2.3 ...`, not a Markdown ordered list, whose numbers viewers hide or renumber); task numbers never change and tasks are never removed (one exception: the 2026-12-05 reorganization, see DECISIONS). When every task in a section is done, the whole section moves to `doc/DONE.md`.

Suggested path: `1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9`. 10 and 11 fit anywhere (11 waits for the audio kit); 13 follows 3.
kshell is frozen (DECISIONS 2026-12-05): bug fixes and only the small hooks other tasks need; anything that would grow it goes to the shell (3).
Track B (hardware) runs in parallel; B1 must settle before 9.0 takes the VSync pin.
Decisions that need a full interview when reached: **3.2.1** (how spawn passes fds), **5** (how Lua C modules link) and **9.0.3** (GUI IPC).

## Track A: software

### 1. Housekeeping
- [x] 1.1 Check `gpu` on the board: loopback jumper GPIO 11→13 with BUSY (18) to GND (`gpu send` returns what it sent), then the real card (`gpu send f3 2a ff ff` → `2A` back; `gpu demo`).
- [x] 1.2 Report upstream: the elf_loader `.text` rounding bug and the GNU ld 2.45 `.eh_frame` crash (`doc/modules/kernel/loader.md`). Dropped: kept as permanent workarounds (DECISIONS 2026-12-05).
- [x] 1.3 Review `doc/OPEN_QUESTIONS.md` (TTY input choices, kshell choices).
- [x] 1.4 kshell: more inspection commands (heap, tasks); Ctrl-C to stop its own long output (`ram`, `cat`).
- [ ] 1.5 Possible: Espressif QEMU to run the firmware without the board (needs OK for a new tool). First half of 14.4.
- [ ] 1.6 exFAT: turn on `FF_FS_EXFAT` (64-bit sector numbers) so cards of 64 GB and up, formatted by a PC, can be read.

### 3. Shell → needs 2
- [x] 3.1 Environment variables (`getenv`); PATH needs them.
- [x] 3.2 Userland shell, our own (no reused shell; DECISIONS 2026-12-05): quoted arguments (`lua -e "print(1)"`), PATH search (programs in `/rom` from any directory), `|`, `<`/`>`, `&`, exit codes. Parser modeled on xv6's `sh.c` (tokenizer → command tree → runner), commands started with spawn, no `fork`. Needs `stat` or `access` for the PATH search. Variable PS1 determines the shell, we can set things like \w = current dir.
  - [x] 3.2.1 How spawn gives the child its fds (the shell rewires 0/1/2 with `dup2` around the spawn, or `proc_spawn_file` takes an fd map like `posix_spawn_file_actions`); settles `dup`/`dup2`. Major interface decision. Kernel side settled in 2.4: `proc_spawn_file` takes the caller's three fds for 0/1/2 (DECISIONS 2026-12-05, "Spawn passes three fds"); left: the program-facing spawn/wait and `dup`/`dup2`.
- [x] 3.3 coreutils from sbase (suckless, MIT; DECISIONS 2026-12-05): separate small programs, ported one at a time; each task exports the calls it needs (from the 2.5 audit, `doc/modules/apps/coreutils.md`). Tools sbase lacks are borrowed from OpenBSD. sbase has every tool below (checked in 2.5); check options when starting each.
  - [x] 3.3.1 Port setup: sbase's shared libraries (`libutil`, `libutf`) and a build rule that makes each tool its own ELF in `/rom` (ABI list done in 2.5). Also the port's compat header (newlib gaps: `getline` declaration, `SSIZE_MAX`, `_POSIX_ARG_MAX`, `UTIME_NOW`/`UTIME_OMIT`, `<sys/sysmacros.h>`) and a fix for newlib calls that allocate inside (`strndup`, `getline`, `regcomp`, `fmemopen`, `tsearch`, `setenv`) bypassing tracked memory (coreutils.md).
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
  - [x] 3.3.38 `vi`: **Done 2026-12-05: neatvi in `/rom/vi` (DECISIONS); no `:!`/filters yet.** simple modal editor (normal/insert/command modes, `:w` `:q` `:wq`, movement, `x` `dd` `yy` `p`, `/` search, ANSI escapes for drawing). sbase has no `vi`: reuse a small existing one rather than write it. Candidates to check when starting: toybox `vi` (0BSD, permissive); BusyBox `vi` (GPLv2: licence conflict with the rest, so probably not). New third-party code needs Andre's OK. Needs: 3.3.37; `fopen`/`fread`/`fwrite`, `stat`, `rename` (save through a temp file), `realloc`; `strndup`/`getline` if the port uses them (tracked-memory fix from 3.3.1). Also covers most of 3.4 (nano-sized editor): decide then whether 3.4 becomes this one.
- [x] 3.4 Text editor (nano-sized, terminal). Seed of the IDE (9.4). **Done by 3.3.38 (`vi`, Andre's choice 2026-12-05); the IDE (9.4) picks its own editor later.**
- [ ] 3.5 binutils, small: `readelf`/`nm`/`size`/`strings` (most of it is useful only with the C compiler, 14.2).
### 3.6 kshell back to a monitor
- [ ] 3.6 Move kshell's file commands to coreutils; kshell goes back to being a monitor.

### 3.7 Init and boot
- [x] 3.7 `init` replaces kshell as process 1 (kshell runs as process 1 today only so it can wait for its children). **Done 2026-12-05: `/rom/init` is pid 1 and runs `sh`; kshell is entered on demand (BOOT button, sh's `kshell`) on its own virtual TTY.**
- [x] 3.8 Boot runs the shell on the terminal instead of kshell; kshell stays reachable for emergencies (when the shell exits, or a key; settle when reached). **Done with 3.7: init starts a new `sh` when it exits; the BOOT button or sh's `kshell` enters kshell.**
- [x] 3.9 sh aliases and a start file. **Done 2026-12-05: `alias`/`unalias`, `$HOME/.shrc` (`HOME=/sd/home` from init; DECISIONS).**

### 4. Stable OS API v1 → needs 2, 3
- [ ] 4.1 Review `symbols.txt` together (a separate discussion; also the program build flags, `<ace.h>`, the libc calls with nothing behind them and `clock()`, see OPEN_QUESTIONS), then write it down as a documented, versioned ABI (`doc/modules/kernel/syscalls.md`).
- [x] 4.2 Program SDK: headers plus a build snippet to compile a program outside the firmware tree. Picks the SDK folder and moves `src/programs/include/` (`<ace.h>`, `<ace/AREA.h>`, our `termios.h`, `sys/ioctl.h`) there (DECISIONS 2026-12-05). **Done 2026-12-06: `sdk/` (headers, `symbols.txt`, `ace.mk` and `ace-program.cmake`, `example/`; `sdk/README.md`).**

### 5. Lua C modules → needs 4
- [x] 5.1 A C module must link against symbols in the Lua process (`lua_pushnumber`...), not only the kernel: the shared-libraries question in `loader.md`, plus the Xtensa literal-pool problem. Major decision. Cheap alternative: the module receives a function table from Lua instead of linking by name. **Done 2026-12-06: kernel `dlopen`/`dlsym`/`dlclose`/`dlerror` (`<dlfcn.h>`), modules resolved against the program's functions then the kernel's, one copy per process; Lua `require` of `.so` modules; SDK `ace_lua_module()`; `/rom/lualib`.**
- [ ] 5.2 Later: Lua bindings for gpu, audio, i2c (→ needs 9.0, 10, 11).

### 6. Processes, part 2 → needs 2
- [ ] 6.1 Crash isolation: a program that faults (bad pointer, illegal instruction) is killed, not the whole chip.
- [ ] 6.2 Threads.

### 7. Config storage → needed by 8 and 9.5
- [ ] 7.1 One place for settings (Wi-Fi credentials, timezone, boot-to-GUI): NVS (needs a partition; the firmware takes all 16 MB today) or files like `/sd/etc/...`. Infrastructure decision.

### 8. Networking → needs 2.3 (sockets as fds), 7
- [ ] 8.1 Wi-Fi driver, DHCP, DNS.
- [ ] 8.2 Wi-Fi config app (terminal first; GUI version in 9.3).
- [ ] 8.3 NTP to correct the DS1307's drift.
- [ ] 8.4 netutils: `ping`, `traceroute`, `ifconfig`, `nslookup`.
- [ ] 8.5 curl-like `fetch`.
- [ ] 8.6 Remote access: telnet server and/or file transfer over HTTP. Also solves the bench problem (UART0 wired either to the graphics card or to the Pi/USB bridge).
- [ ] 8.7 SSH server (or similar secure remote shell) for remote login; decide the library (needs approval as a new dependency) and how it relates to 8.6 telnet.

### 9. GUI → needs 9.0
- [ ] 9.0 Prerequisites:
  - [ ] 9.0.1 Graphics card protocol module on top of `gpu` (info query, events, drawing commands, raw framebuffer blit); VSync pin.
  - [ ] 9.0.2 Keyboard/mouse input reaching the ESP32 as events (key down/up), and where it physically enters.
  - [ ] 9.0.3 Client ↔ window-manager IPC (more than pipes: message queues or shared memory).
- [ ] 9.1 Window manager.
- [ ] 9.2 GUI terminal (xterm-like).
- [ ] 9.3 Useful apps: file manager, settings, clock, Wi-Fi config.
- [ ] 9.4 Programming IDE (from the 3.4 editor; Lua first, C later).
- [ ] 9.5 Boot into the GUI by default; a physical button enters kshell (idea: the DevKit's BOOT button, GPIO 0, costs no pin).

### 10. I2C API (anytime after 2)
- [ ] 10.1 The DS1307 already shares the bus (GPIO 8/9): programs need a shared, locked bus.
- [ ] 10.2 Maybe broader "external I/O": GPIO + I2C (+ SPI?) on an expansion header.

### 11. Audio (when the kit arrives)
- [ ] 11.1 Wire the Lonely Binary I2S kit (wiring in DECISIONS.md and `doc/modules/kernel/drivers.md`); check the amp's L/R pad.
- [ ] 11.2 I2S driver, speaker on/off.
- [ ] 11.3 Audio API for programs (a device fd if 2.3 exists).
- [ ] 11.4 `play file.wav`; then a small synth/tracker demo.

### 12. Project webpage
- [ ] 12.1 A placeholder anytime; the real page after 9.2, when there are screenshots.

### 13. kshell rewrite → needs 3.6, 3.7, 3.8
- [ ] 13.1 Rewrite kshell as a low-level monitor for debugging and emergencies only: memory, tasks, heap, processes, mount/eject. It depends on as little as possible (ideally only the TTY), so it works when the shell or GUI is broken; 9.5's button enters it.

### 14. Far future
- [ ] 14.1 GUI polish: proportional fonts.
- [ ] 14.2 C compiler (+ the rest of binutils).
- [ ] 14.3 Simple browser → needs 8.5, 9.
- [ ] 14.4 Ace of Clubs emulator on the PC → needs 4 and a stable 9.0.1. Two halves: the ESP32 side (Espressif QEMU, could come early, see 1.5) and the graphics card side (an SDL program speaking our GPU protocol).
- [ ] 14.5 Parallel (or QSPI) link to the graphics card. Not in this board's version (no pins: only 1, 38, 39, 47 are free); for a future board.
- [ ] 14.6 Port DOOM (doomgeneric; WAD on the SD card) → needs 4.2, 9.0.1 (framebuffer blit), 9.0.2 (key events), 11 (optional), and a faster link (a 64 KB frame takes ~0.4 s at today's 1.2 MHz SPI).
- [ ] 14.7 Firmware update from the SD card or the network (needs two app partitions).
- [ ] 14.8 Games and demos showing graphics + audio.
- [ ] 14.9 Shared libraries for programs (`loader.md`, open questions).

## Track B: hardware (Andre)
- [ ] B1 Freeze the pin budget: VSync, kshell button, I2C/GPIO expansion header. Free today: GPIO 1, 38, 39, 47.
- [ ] B2 Schematic → needs B1.
