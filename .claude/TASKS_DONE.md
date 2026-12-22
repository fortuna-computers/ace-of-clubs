# Done

Finished roadmap tasks, under their section headings. Numbers stay as they were. Moved here from the former `DONE.md`.

## Track A: software

### 1. Housekeeping
- [x] 1.1 Check `gpu` on the board: loopback jumper GPIO 11→13 with BUSY (18) to GND (`gpu send` returns what it sent), then the real card (`gpu send f3 2a ff ff` → `2A` back; `gpu demo`).
- [x] 1.2 Report upstream: the elf_loader `.text` rounding bug and the GNU ld 2.45 `.eh_frame` crash (`.claude/modules/kernel/loader.md`). Dropped: kept as permanent workarounds (DECISIONS 2026-12-05).
- [x] 1.3 Review `.claude/OPEN_QUESTIONS.md` (TTY input choices, kshell choices).
- [x] 1.4 kshell: more inspection commands (heap, tasks); Ctrl-C to stop its own long output (`ram`, `cat`).
- [x] 1.8 Incremental, parallel host tests: `make test`'s rules moved to `test/host.mk` (one block per test, shared `libui.a`/`libvterm.a`/`libz.a`/`liblua.a`, header deps, `-j`, a stamp per test so only what changed reruns; `make test-all`, `J=<n>`). Cold run 50 s (was 100-185 s), no change 0.3 s, one ui source touched 2 s.
- [x] 1.7 Program folders: the shell programs in `/sys/sh`, the window programs in `/sys/wm`, both on the PATH (`/sys/sh:/sys/wm`); sources in `programs/sh/<prog>/` and `programs/wm/<prog>/`.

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
- [x] 3.4 Text editor (nano-sized, terminal). Seed of the IDE (9.5). **Done by 3.3.38 (`vi`, Andre's choice 2026-12-05); the IDE (9.5) picks its own editor later.**
- 3.15 `gzip`, `gunzip` and `tar`.
  - [x] 3.15a zlib 1.4 in `sdk/zlib/`, our own `gzip` and `gunzip`.
  - [x] 3.15b sbase's `tar`; `-z` spawns `/sys/sh/gzip` and waits for it (`test/board/tar.t`).

### 3.7 Init and boot
- [x] 3.7 `init` replaces kshell as process 1 (kshell runs as process 1 today only so it can wait for its children). **Done 2026-12-05: `/sys/init` is pid 1 and runs `sh`; kshell is entered on demand (BOOT button, sh's `kshell`) on its own virtual TTY.**
- [x] 3.8 Boot runs the shell on the terminal instead of kshell; kshell stays reachable for emergencies (when the shell exits, or a key; settle when reached). **Done with 3.7: init starts a new `sh` when it exits; the BOOT button or sh's `kshell` enters kshell.**
- [x] 3.9 sh aliases and a start file. **Done 2026-12-05: `alias`/`unalias`, `$HOME/.shrc` (`HOME=/sd/home` from init; DECISIONS).**
- [x] 3.13 Sessions (sh, wm) start in `$HOME`. **Done 2026-12-14: init does `chdir($HOME)` before each start of sh and wm, falling back to `/` with one log line; board test `test_new_shell_starts_in_home`.**
- [x] 3.14 Service manager: init starts and supervises services and keeps which start at boot (`modules/apps/services.md`). **Done 2026-12-14: a) library `sdk/service/` + init; b) the `service` command, `svctest`, board test `service.t`.**

### 4. Stable OS API v1 → needs 2, 3
- [x] 4.1 Review `symbols.txt` together (a separate discussion; also the program build flags, `<ace.h>`, the libc calls with nothing behind them and `clock()`, see OPEN_QUESTIONS), then write it down as a documented, versioned ABI (`.claude/modules/kernel/syscalls.md`). **Done 2026-12-06: decisions in DECISIONS 2026-12-05/06; `syscalls.md` documents v1 (a draft until frozen, OPEN_QUESTIONS "ABI v1 freeze").**
- [x] 4.2 Program SDK: headers plus a build snippet to compile a program outside the firmware tree. Picks the SDK folder and moves `src/programs/include/` (`<ace.h>`, `<ace/AREA.h>`, our `termios.h`, `sys/ioctl.h`) there (DECISIONS 2026-12-05). **Done 2026-12-06: `sdk/` (headers, `symbols.txt`, `ace.mk` and `ace-program.cmake`, `example/`; `sdk/README.md`).**

### 5. Lua C modules → needs 4
- [x] 5.1 A C module must link against symbols in the Lua process (`lua_pushnumber`...), not only the kernel: the shared-libraries question in `loader.md`, plus the Xtensa literal-pool problem. Major decision. Cheap alternative: the module receives a function table from Lua instead of linking by name. **Done 2026-12-06: kernel `dlopen`/`dlsym`/`dlclose`/`dlerror` (`<dlfcn.h>`), modules resolved against the program's functions then the kernel's, one copy per process; Lua `require` of `.so` modules; SDK `ace_lua_module()`; `/sys/lualib`.**
- [x] 5.2a `ace` audio and I2C: `ace.beep`, `audio_*`, `synth_*`, `pcm_open`, `i2c_transfer`, `i2c_scan` (done 2026-12-15).
- [x] 5.2b `posix` gaps: `nonblock`, `dup`/`dup2`, `openpty`, `getentropy`, `fsync`, `close` (done 2026-12-15; pipes ignore O_NONBLOCK in the kernel).
- [x] 5.3 The Lua 5.5 Reference Manual in the docs: `doc/developer/lua/manual/` (23 pages and an index, generated by `kernel/tools/lua-manual.py`), listed in `doc/README.md` so Help and the ROM carry it (done 2026-12-17). Decision: DECISIONS "Lua manual in the docs (5.3)".
- [x] 5.4 Teal support: the compiler `tl` on the Ace and the PC, library declarations, IDE and `game` support, go to definition, a stdlib snapshot (all subtasks below; done 2026-12-16). Decisions: interpreter.md "Teal (5.4)", "Teal stdlib snapshot (5.4l)", ide.md "IDE: Teal (5.4e-i)", "IDE: Play builds Teal (5.4k)".
- [x] 5.4a1 Vendor Teal `tl.lua` v0.24.8 and smoke-test it on the board (done 2026-12-16).
- [x] 5.4a2 `/sys/sh/tl` (upstream CLI + `argparse`, precompiled to bytecode with a host Lua 5.5 `luac`), `make teal-check` in `make test`, `tl.t`, `doc/user/apps/posix/tl.md` (done 2026-12-16).
- [x] 5.4b1 Teal declarations `posix.d.tl`, `ace.d.tl`, `game.d.tl` (`programs/lualib-decl/`, installed in `/sys/lualib`), fixtures `test/teal/use_*.tl` and `bad_*.tl` in `make teal-check`, `tl.t` check on the board (done 2026-12-16).
- [x] 5.4b2 Teal declarations `ui.d.tl`, `socket.d.tl` (+ `socket/http`, `socket/url`, `ltn12`, `mime`), `ssl.d.tl`, `ssl/https.d.tl`, `lua55.d.tl` (only `warn`: `table.create` and `collectgarbage("param")` cannot be declared, see OPEN_QUESTIONS "Teal declarations") (done 2026-12-16).
- [x] 5.4d Teal cheatsheet `doc/developer/lua/teal.md` (links to upstream's tutorial wait for 5.4c; IDE and `game` .tl notes say "coming" until 5.4e/j), `teal` blocks under Example headings type-checked by `make examples-test` (done 2026-12-16).
- [x] 5.4c Teal in the docs: links to the cheatsheet from the Lua pages, `doc/README.md`, the developer and game indexes and `lua.md`; the upstream tutorial is not copied, the cheatsheet points to upstream's site (done 2026-12-16).
- [x] 5.4f IDE: Teal highlighting and folding: `code_lang_teal.c` over the shared Lua scanner, `UI_CODE_TYPE`, `.tl` file kind, Types color (done 2026-12-16).
- [x] 5.4e IDE: Teal projects: Run of `main.tl` (after `main.lua`) with `tl run`, Run > Check (Ctrl+F7) and Build to Lua over the project's `.tl` files, `.tl:L:C:` error locations for F4, New Project's Language (Lua / Teal) (`doc/user/apps/gui/ide.md`; done 2026-12-16).
- [x] 5.4i IDE: Ctrl+click an error location in the output opens the file there: `UI_TERM_CLICK` in `ui_term`, `ide_errscan_line` (done 2026-12-16).

- [x] 5.4g1 Go to definition: the `tl_refs.lua` helper (`programs/teal-port/`, `/sys/lualib/tl_refs.lua`), host test `test/teal/refs.sh` in `make teal-check` (done 2026-12-16; plan `teal-goto-def.md` stays for 5.4g2, 5.4g3).
- [x] 5.4g2 Go to definition: `UI_CODE_CTRL_CLICK` in the code editor (`sdk/ui/code/code_view.c`, test in `test_ui_code.c`, `doc/developer/gui/ui-code.md`; done 2026-12-16).
- [x] 5.4g3 Go to definition in the IDE: `ide_def.c` (helper on a watched pipe, per-file cache), `ide_defs.[ch]`, `ide_defscan.[ch]` (text-scan fallback), Ctrl+click, F12, Edit menu item (`doc/user/apps/gui/ide.md`; done 2026-12-16).
- [x] 5.4j `game` runs Teal games: `main.tl` (after `main.lua`) or a `.tl` script, type-checked first by `tl_run.lua` (`programs/teal-port/`, `/sys/lualib/tl_run.lua`); samples `catchtl`, `gamequittl`, `gameerrtl` (`doc/game/lua.md`, `doc/user/apps/gui/game.md`; done 2026-12-16).
- [x] 5.4k IDE: Play of a Teal project builds only the changed `.tl` files to `.compiled/` (`tl_build.lua`, `programs/teal-port/`, `/sys/lualib/tl_build.lua`) and runs the Lua; Build to Lua uses it too; `.compiled/X.lua` error locations open `X.tl` (`doc/user/apps/gui/ide.md`; done 2026-12-16).
- [x] 5.4l1 Teal stdlib snapshot spike: `tl_snapshot.lua` (generator) and `tl_lua.sed` (loader patch) in `programs/teal-port/`; type_mt/node_mt re-applied on load (done 2026-12-16).
- [x] 5.4l2 Teal stdlib snapshot in the build: patched `tl.lua` and `/sys/lualib/tl_stdlib.luac` in the ROM (`rom.cmake`), `check.sh` compares with/without and a stale snapshot, `refs.sh` on it, `tl.t`; `tl check` on the board 5.7 → 3.1 s (done 2026-12-16).
### 6. Processes, part 2 → needs 2
- [x] 6.1 Crash isolation: a program that faults (bad pointer, illegal instruction) is killed, not the whole chip.
- [x] 6.3 IPC: POSIX message queues as fds, named in `/mq`, the `mq` command and Lua `posix.mq_*` (DECISIONS 2026-12-06 "IPC message queues"; `ipc.md`; `test/board/ipc.t`).
- [x] 6.2 Threads: a pthreads subset and C11 `<threads.h>` (DECISIONS 2026-12-06 "Threads"; `processes.md` "Threads"; `test/board/threads.t`).
- [x] 6.4 `poll()` and `select`.

### 7. Config storage → needed by 8 and 9.6
- [x] 7.1 One place for settings (timezone, boot-to-GUI; Wi-Fi credentials stay in ESP-IDF's NVS): `/sys/etc/system.conf` under `/sd/etc/system.conf`, `ace_config_*`, `config` command, Lua `ace.config_*` (DECISIONS 2026-12-06, `modules/kernel/config.md`).

### 8. Networking → needs 2.3 (fds), 6.4 (`poll`), 7 (config)

- [x] 8.1 Wi-Fi in the kernel: station mode, DHCP, DNS.
- [x] 8.8 BSD sockets for programs.
- [x] 8.2 `wifi` command: scan, connect, status, off.
- [x] 8.14 `ping`.
- [x] 8.13 Lua `socket` module (LuaSocket port).
- [x] 8.4 `nc` and `host`.
- [x] 8.3 NTP to correct the DS1307's drift.
- [x] 8.9 `telnet` client.
- [x] 8.6a Telnet server `telnetd`.
- [x] 8.6b HTTP file server `httpd` (`doc/user/apps/shell/httpd.md`): b1 shared `[remote]` settings and `programs/lib/remote/` (telnetd moved), b2 server core with GET/HEAD and folder listings, b3 PUT/DELETE/MKCOL/MOVE and `ace-upload.sh`, b4 the browser page (upload, folder, rename, delete, drag & drop).
- [x] 8.5 curl-like `fetch`, plain HTTP.
- [x] 8.10 Full-screen gopher client.
- [x] 8.11 TLS for programs (mbedTLS) and HTTPS in `fetch`.
- [x] 8.17 Lua `ssl` module over TLS.
- [x] 8.12 SSH client: a crypto, b protocol, c program (`ssh`). Key login and `ssh-keygen` are 8.12d, not planned.

### 9. GUI → needs 9.0

- [x] 9.0 Prerequisites:
  - [x] 9.0.1 Graphics card protocol module over `gpu`.
  - [x] 9.0.2 Keyboard and mouse events (covered by 9.0.1).
  - [x] 9.0.3 Client to window-manager IPC.
- [x] 9.13 Services page in Settings (`page_services.c`).
- [x] 9.1 Window manager.
  - [x] 9.1.1 Menu bar with the focused window's menus; theme in `[wm]` keys.
  - [x] 9.1.2 Start menu, clock and Wi-Fi icon on the bar.
  - [x] 9.1.3 Minimize, maximize, Alt+Tab, window list.
- [x] 9.2 Widget library.
  - [x] 9.2.1 Core: windows, widgets, event loop, theme.
  - [x] 9.2.2 Label.
  - [x] 9.2.3 Button.
  - [x] 9.2.4 Check box and radio button.
  - [x] 9.2.5 Text field.
  - [x] 9.2.6 Scrollbar.
  - [x] 9.2.7 List box.
  - [x] 9.2.8 Drop-down.
  - [x] 9.2.9 Popup (context) menu.
  - [x] 9.2.10 Group box, image, progress bar.
  - [x] 9.2.11 Text area.
  - [x] 9.2.12 Dialogs: modal windows, message box, input box.
  - [x] 9.2.13 Clipboard in the WM, with copy/cut/paste in text widgets.
  - [x] 9.2.14 Lua binding `ui.so`: a standard widgets, b custom widgets.
  - [x] 9.2.15 Double-click: a word select, b title bar maximize.
  - [x] 9.2.16 Lua `ui.watch` for fds and sockets.
  - [x] 9.2.17 Tree view: a store, b widget, c dotted lines and icons (`ui_tree_*`).
  - [x] 9.2.18 Markdown view: a model (md4c), b layout, c widget `ui_md` (`modules/apps/markdown.md`).
  - [x] 9.2.18d Markdown view: text selection and copy (d1 selection model, d2 widget, mdview and Help menus).
  - [x] 9.2.19a Code editor: a1 buffer (`sdk/ui/code/code_buf.c`), a2 widget (`ui_code_*`, `<ui_code.h>`).
  - [x] 9.2.19b Code editor: syntax highlighting (Lua, C, Markdown: `ui_code_set_language`, class colors), Ctrl+/ toggle comment, bracket matching skips strings and comments (`sdk/ui/code/code_syntax.c`, `code_lang_*.c`).
  - [x] 9.2.19d Code editor: folding by syntax (Lua functions and long comments, C function bodies and block comments, Markdown sections): [-]/[+] gutter boxes, Ctrl+Shift+[ ], `ui_code_fold*` (`sdk/ui/code/code_fold.c`, `code_regions.c`, `code_fold_view.c`). The vi `z` commands go with 9.2.19c3.
  - [x] 9.2.19c1 Code editor: vi engine core, pure (`sdk/ui/code/code_vi.c`, `code_vi_motion.c`): motions with counts, operators `d c y > <`, visual `v V`, insert and replace modes, undo, plain search `/ ? n N`, `:` line (`:<n>` here, the rest to the host). Not yet wired to the widget (9.2.19c3).
  - [x] 9.2.19c2 Code editor: vi engine extras, pure: `.` repeat (with count, insert text, visual by size), text objects (`iw aw iW aW`, brackets, quotes), `f t F T ; ,` and `%` (`sdk/ui/code/code_vi_textobj.c`). Still not wired to the widget (9.2.19c3).
  - [x] 9.2.19c3 Code editor: vi mode in the widget: `ui_code_set_vi`, key routing, block cursor, visual selection, `UI_CODE_VI_STATUS` and `UI_CODE_COMMAND`, clipboard, `zc zo za zM zR` (`sdk/ui/code/code_vi_glue.c`). uidemo's code window has a vi check box and status line.
  - [x] 9.2.19c4 Code editor: vi regex search `/ ? n N * #` and `:s`/`:%s` with `&`, `\1`-`\9`, flags `g i` (`sdk/ui/code/code_vi_search.c`; neatvi's regex vendored unchanged in `sdk/regex/`).
  - [x] 9.2.20 Font dialog (`ui_font_dialog`, `ui_font_dialog_run`).
  - [x] 9.2.21 Open/Save file dialog (`ui_file_dialog`, `ui_file_dialog_run`).
- [x] 9.3 GUI terminal (`term` program and widget).
  - [x] 9.3a Widget and `term` program.
  - [x] 9.3b Scrollback, selection, mouse reports.
  - [x] 9.3c Terminal settings: c1 color drop-down and swatch, c2 cursor API and keys, c3 settings dialog.
- 9.4 Useful apps (open parts in Part 1).
  - [x] 9.4a Wi-Fi config app.
  - [x] 9.4b Calendar drop-down under the bar's clock.
  - [x] 9.4h Settings RAM drive page (`page_ramdisk.c`: `fs.tmp_size`, Create now, Delete now).
  - [x] 9.4g Settings Processes page: g1 `ace_mem_info`, g2 the page.
  - [x] 9.4f Settings app: a Background and Appearance pages (6e18759), b Date & time and System pages (1946113); c Input page dropped (2026-12-17: the layout is set on the graphics card).
  - [x] 9.4c Calculator, Standard and Programmer: a engines (`programs/calc/calc_std`, `calc_prog`), b the window (`/sys/calc`, `modules/apps/calc.md`).
  - [x] 9.4e5b Solitaire (`/sys/games/solitaire`, `sol_layout.[ch]` host-tested, drag, double-click, undo, auto-complete, timer; developed 2026-12-15; 9.4e Games all done).
  - [x] 9.4e5a Klondike rules engine (`programs/games/solitaire/klondike.[ch]`, host-tested; developed 2026-12-15).
  - [x] 9.4e4 Swarm, alien shooter (`/sys/games/swarm`, `swarm_rules`, held diver whine, formation beat; developed 2026-12-15).
  - [x] 9.4e3 Lander (`/sys/games/lander`, `lander_rules`, held thrust sound, jingles; developed 2026-12-15).
  - [x] 9.4e2 Drop, falling blocks (`/sys/games/drop`, `drop_rules`, sound and tune; developed 2026-12-15).
  - [x] 9.4e1 Games folder `programs/games/` (`/sys/games`), shared `common/` (pixmap, scores, sound), Start menu `[Games]`, Snake, `games.t`, `doc/user/apps/games/` (developed 2026-12-15).
  - [x] 9.4d Notepad (`modules/apps/notepad.md`): d1 undo and text area additions, d2 find dialog, d3 program core, d4 find/replace/go to/font/settings.
- [x] 9.5 Programming IDE for Lua.
  - [x] 9.5e1 IDE core, pure C (`programs/ide`: `.project`, recent list, file kinds, Lua error scanner).
  - [x] 9.5e5 IDE Settings dialog (`ide_conf.[ch]` the `[ide]` keys, `ide_settings.c`: Editor, Colors, Layout, Run, Files pages; Edit > Settings...).
  - [x] 9.5e4 IDE Play, Stop and the output pane (`ide_run.c`: pty, `ui_term`, F4 to the error).
  - [x] 9.5e3 IDE projects (`ide [folder]`, `.project`, New/Open/Recent/Close/Properties, start pane), Markdown viewer tabs and read-only hex tabs for binary files.
  - [x] 9.5e2 IDE window (`/sys/wm/ide <folder>`): tree with right-click file actions, code-editor tabs, find/replace, go to line, toolbar, status bar.
  - [x] 9.5d Code editor options at run time: `ui_code_set_options`/`ui_code_options`, flags `UI_CODE_NO_AUTO_INDENT`, `_NO_BRACKETS`, `_NO_FOLDING` (`sdk/ui/code/`).
  - [x] 9.5c File dialog folder mode `UI_FILE_FOLDER` (`ui_filedlg.c`): folders only, Select returns the typed, selected or shown folder.
  - [x] 9.5b Split widget `ui_split` (`sdk/ui/ui_split.c`): two panes and a draggable bar, `UI_SPLIT_LAYOUT`/`UI_CHANGED`.
  - [x] 9.5a Tab strip widget `ui_tabs` (`sdk/ui/ui_tabs.c`): tabs with text and data, modified dot, close box, scroll arrows, `UI_CHANGED`/`UI_TAB_CLOSE`.
- [x] 9.6 Boot into the GUI by default.
- [x] 9.9 File manager, two panes (`modules/apps/files.md`): a drag and drop in `sdk/ui` (a1 list, a2 tree), b file-operations core, c the program, d Cut/Copy/Paste, progress, drag.
- [x] 9.10 Pixel art editor `pixed` (`modules/apps/pixed.md`): a core, b program, c `.fvb.gz`.
- [x] 9.11 Markdown viewer `mdview` (`modules/apps/mdview.md`).
- [x] 9.12 Help, the docs browser (`modules/apps/help.md`): a `/sys/doc`, b tree parser, c program.
- [x] 9.14 Virtual desktops in the WM: a switching and keys, b bar numbers, Windows menu groups, Move.
- [x] 9.16 Hex editor `hexedit` (`modules/apps/hexedit.md`): a1 widget `ui_hex`, a2 its editing, b the program.
- [x] 9.19 About Ace of Clubs: fixed text (name, owner, GitHub URL, card art credit) and the Ace of Clubs card picture (`programs/wm/wm/art/`, `wm_dialog_size.c`).
- [x] 9.20 Maximized windows take over the whole screen: no frame, the menu bar acts as the title bar with minimize, restore and close buttons right of the clock (double click on the empty bar restores).
- [x] 9.21 File Manager (`programs/wm/files/`): "home" root at the top of the tree (`$HOME`), and the start folder.
- [x] 9.22 WM applications no longer open with a terminal window from File Manager (`WM_GUI_PROGRAM()`, `files_gui.c`).
- [x] 9.23 Settings > Processes > Memory: the free-memory text fits its label ("120 KB free, largest 96 KB").
- [x] 9.26 Image viewer `imgview` (`programs/wm/imgview/`, `modules/apps/imgview.md`, `doc/user/apps/gui/imgview.md`, `test/board/imgview.t`; Files opens images in it; developed 2026-12-18).
- [x] 9.27 Maximized windows: the menu bar takes the focused title bar's colours (`wm_theme_bar_colors`, `programs/wm/wm/`, `doc/user/apps/gui/wm.md`; developed 2026-12-19).
- [x] 9.24 Little internal RAM free (~64 KB with the WM): expected, no bug; measured 2026-12-17 (`modules/kernel/memory.md` "Internal RAM budget").
- [x] 9.28 Settings Memory page: `ace_mem_parts` in `<ace/mem.h>` (a) and four stacked bars, SRAM, PSRAM by use and by process, Flash (b); done 2026-12-19 (settings.md "Memory page and ace_mem_parts (9.28)").
- [x] 9.29 Screen saver: the `starfield` program (a), the WM's idle timer and launch (b), the Settings page (c); done 2026-12-19 (DECISIONS "Screen saver (9.29)").
- [x] 9.15 UI art sheet: every built-in image in `art/ui/sheet.png`, redrawn by Andre; done 2026-12-21.
  - [x] 9.15a The sheet and the tool: `art/ui/sheet.png` (82 images seeded from today's art, one-off script), `sheet.txt`, `sheet.pal`, `guide.png`; `kernel/tools/art.py` (`make art`), `test_art.py`; generated `*_art_data.{c,h}` in `sdk/ui`, `programs/wm/{wm,gopherwin,player,weather}`; `sdk/util/art.h`; `doc/developer/formats.md` "UI art sheet"; done 2026-12-19.
  - [x] 9.15b `sdk/util/art.{c,h}` (`art_fvb`, `art_runs`, host test), `ui_art.c` (slot per image and ink, re-upload after `UI_LOST`); `ui_fileicons`, message box, check mark and radio dot draw from the sheet (drawing code deleted); `ACE_UTIL_ART` in `ace-program.cmake`/`ace.mk`, `doc/developer/util.md`; done 2026-12-19.
  - [x] 9.15c The WM bar icons, title boxes (`wm_box_glyph`, `wm_theme_bar_h` keeps room for them), Start card and About card (`wm_art.h` `wm_art_draw`), gopher icons, player icons and weather icons/digits draw from the sheet (old char art, `about_card.h` and `weather_icons_art` deleted); `art.c` linked into the WM; done 2026-12-19.
  - [x] 9.15d Andre's redrawn `art/ui/sheet.png` imported (`make art`); the weather window's big feels-like number is bold Terminus 10x20 text (a `feels_proc` widget in `weather.c`) instead of digit images, `wx_digit*` gone from the sheet and `weather_icons`; done 2026-12-21.
- 9.17 Game library (open parts in Part 1).
  - [x] 9.17a Windowed core: `sdk/game/`, `gamedemo`, `gametest` (5cbd515).
  - [x] 9.17b Tutorial `doc/game/tutorial.md` (developed 2026-12-13).
  - [x] 9.17c Protocol 5 smoke test: `gamesmoke`, client library to protocol 6 (developed 2026-12-14).
  - [x] 9.17f1 WM double-buffered windows and frame events: `WM_WINDOW_DOUBLE`/`WM_WINDOW_FRAMES`, `WM_EV_FRAME`, `wm_double_fits`, wmtest `test_double`; WM protocol 10 (developed 2026-12-14).
  - [x] 9.17g1 Lua binding `game.so` (`programs/lualib/game.so/`, `doc/game/lua.md`, `test/board/gamelua.t`; developed 2026-12-15).
  - [x] 9.17g2 Runner `game PATH` (`programs/wm/game/`, `doc/user/apps/gui/game.md`, sample `/sys/tests/catch`, `test/board/game.t`; developed 2026-12-15).
  - [x] 9.17h1 Game sound: `game_beep`, synth effects `game_sfx_*`, `game_audio_pause`, the audio thread (`sdk/game/game_audio*.c`, `game_sfx.c`, `doc/game/audio.md`, tutorial Step 6, `test_game_audio`, gametest `test_sound`; developed 2026-12-15).
  - [x] 9.17h2 Game MML tunes: `game_music_mml/_stop/_level/_playing`, the parser `sdk/game/game_mml.c`, the player `game_music.c`, pause freezes the clock (`doc/game/audio.md` "Music: MML", tutorial tune, `test_mml`, `test_game_audio`, gametest; developed 2026-12-15).
  - [x] 9.17h4 Game music files: `game_music_file(path, loop)`, WAV/MP3/MOD decoded block by block on the audio thread (`doc/game/audio.md` "Music files", `test_game_audio`, gametest; developed 2026-12-15).
  - [x] 9.17h5 Lua `game.audio`: `beep`, `newSource`, `newSfx`, `newTune`, Source methods (`doc/game/lua.md` "game.audio", `test/audio.lua`; developed 2026-12-15).
  - [x] 9.17h3 Game samples: `game_sound_load/_load_mem/_play/_free`, the mixer `game_mix.c`, `game_sound.c`, one 44.1 kHz stereo PCM stream, WAV/MP3/MOD via `<audiofile.h>` (`doc/game/audio.md` "Samples", `test_gmix`, `test_game_audio`, gametest; developed 2026-12-15).
  - [x] 9.17e1 Full-screen backend `game_backend_card.c`, `GAME_FULLSCREEN`, `game_is_fullscreen`, gametest nowm (developed 2026-12-14).
  - [x] 9.17e2 Run-time switch `game_fullscreen`, `game_set_toggle`, Ctrl+Enter (developed 2026-12-14).
  - [x] 9.17f2 Game windows double-buffered and paced, `game_scroll` in a window (developed 2026-12-14).
  - [x] 9.17d WM full-screen handover: `WM_FULLSCREEN`, `wm_fullscreen`, `programs/wm/wm/wm_lend.c`, wmtest checks; WM protocol 9 (developed 2026-12-14).
- [x] 9.18 System monitor panel on the desktop, drawn by the WM (`modules/apps/gui.md`): a kernel `<ace/sys.h>`, b WM panel and Settings colors, c public IP lookup.

### 10. I2C API (anytime after 2)

- [x] 10.1 Shared, locked I2C bus for programs.
- [x] 10.2 GUI application for I2C `/sys/wm/i2cgui` (`modules/apps/i2cgui.md`).
- [x] 10.3 I2C GUI register editing: a `ui_hex_set_base` (offset column from a base), b editable hex view and Write changes in `i2cgui`.

### 11. Audio

- [x] 11.1 I2S audio kit and BEEP line wired (2026-12-13). Checked in software, not by hand: 11.2a's tone proves the I2S wiring, 11.3a the BEEP line (OPEN_QUESTIONS "Audio wiring unknowns").
- [x] 11.2a Smoke test: a 440 Hz square wave over I2S (temporary kshell `tone`); heard by Andre 2026-12-14, results in OPEN_QUESTIONS "Audio wiring unknowns".
- [x] 11.2b I2S driver `drivers/i2s_out.h` (44.1 kHz, 16-bit data in 24-bit slots, mono mixdown, DMA with silence when idle), speaker on/off, kshell `audio` (2026-12-14; `doc/internals/drivers/drv-i2s_out.md`).
- [x] 11.2c Mixer task `kernel/audio/` (`audio.h`): registered sources, master volume saved in `/sd/var/volume`, limiter, silence when idle, kshell `audio mixtest` and `audio volume` (2026-12-14; `doc/internals/modules/kernel-audio.md`).
- [x] 11.3a Beep: `audio_beep`, the BEEP line (GPIO 38, rising edge), `ace_beep` (`<ace/audio.h>`), `beep` program, `term` bell (2026-12-14; `doc/developer/ace/ace-audio.md`).
- [x] 11.3b Synthesizer: 16 channels, waveforms, ADSR, priority allocation, generation handles, `ace_synth_*` calls, exit cleanup, `synthtest` (2026-12-14; `doc/developer/ace/ace-audio.md`). Kernel side (b1): `synth_core.c` (16 channels, waveforms, ADSR, priority stealing, generation handles), `synth.c` mixer source, `synth_*` in `kernel/audio.h`, kshell `audio synthtest`.
- [x] 11.3c1 PCM streams, kernel side: `audio_pcm_*` (`kernel/audio.h`), conversion to 44.1 kHz stereo (8-48 kHz, 8/16-bit, mono/stereo), 2 rings of 8192 frames, mixer source, kshell `audio pcmtest` (2026-12-14; `doc/internals/modules/kernel-audio.md`).
- [x] 11.3c2 PCM stream fds: `file_pcm.c`, `ace_pcm_open` (write blocks, O_NONBLOCK, poll, close drains), `pcmtest` (2026-12-14; `doc/developer/ace/ace-audio.md`).
- [x] 11.3d Master volume: `ace_audio_volume`/`ace_audio_set_volume`, `volume [N|+N|-N]`, deferred save by the `audio_save` task (2026-12-14; `doc/user/apps/shell/volume.md`).
- [x] 11.8a Speaker switch for programs: `ace_audio_speaker`/`ace_audio_set_speaker`, saved in `/sd/var/speaker`, `volume speaker [on|off]` (2026-12-14; `doc/user/apps/shell/volume.md`). 11.8 itself (the bar button, 11.8b) stays open in Part 1.
- [x] 11.8 / 11.8b Volume button on the bar: speaker icon between Wi-Fi and the clock, drop-down with slider and Speaker line, drawn by the WM (`wm_volume.c`, `wm_volview.c`; 2026-12-14; `doc/user/apps/gui/wm.md`).
- [x] 11.9 Synthesizer program `/sys/wm/synth`: a slider widget `ui_slider` (11.9a), b the program with waveform, level and ADSR sliders, keyboard notes and an on-screen piano (2026-12-14; `doc/user/apps/gui/synth.md`, `modules/apps/synth.md`).
- [x] 11.10a WAV reader `sdk/wav/` (`<wav.h>`: `wav_open`, `wav_open_mem`, `wav_read` always 16-bit, `wav_seek`; `ACE_WAV`), host `test_wav`, `doc/developer/wav.md`.
- [x] 11.10b `play [-q] file...`: progress line, keys (space, arrows, n, q, Ctrl-C), `tone.wav`, `audio.t`, host `test_play` (`doc/user/apps/shell/play.md`).
- [x] 11.10c1 GUI `player` (`programs/wm/player/`): dark LCD window, seek bar, transport buttons, volume wedge, folder playlist; Start menu entry, Files opens `.wav` (`doc/user/apps/gui/player.md`). 
- [x] 11.10c2 Player spectrum: `player_fft.[ch]` (256-point Q15 integer FFT, `pl_bars`: 16 bars, 6 cells, peak caps), host `test_player_fft`; `pl_bars` takes ~0.4 ms on the board (2026-12-14).
- [x] 11.11a minimp3 smoke: `sdk/mp3/minimp3.h` (eeac2cf, unchanged), `/sys/tests/mp3smoke`, `tone.mp3`/`tone128.mp3`; on the board 2.4 ms/frame mono 64k (RT x10.8), 3.0 ms/frame stereo 128k (RT x8.8), 17.5 KB stack (2026-12-14).
- [x] 11.11b MP3 reader `sdk/mp3/mp3.[ch]` (`<mp3.h>`: Xing/Info exact length, estimate otherwise, TOC or proportional seek with a 3-frame pre-roll, ID3v2/v1/APE skipped), host `test_mp3` with ffmpeg-made fixtures, `doc/developer/mp3.md` (2026-12-14).
- [x] 11.11c `<audiofile.h>` (`sdk/audiofile/`: sniffs WAV/MP3 by the first bytes, `exact` flag); `play` and `player` read through it (MP3 info line, `~` estimated length, 32 KB stacks), Files opens `.mp3`, `audio.t` (2026-12-14). Completes 11.11.
- [x] 11.12a MOD reader `sdk/mod/mod.[ch]` (`<mod.h>`, micromod 83b5d9a vendored unchanged and `#include`d: exact length by walking ticks, seek by tick with silent replay so notes stay in phase, one MOD per process, truncated sample data zero-padded), host `test_mod` with generated fixtures (`make_mod.py`), `doc/developer/mod.md` (2026-12-14).
- [x] 11.12b `AF_MOD` in `<audiofile.h>` (`mod_sniff` in `<mod.h>`, `mod_channels` in `af_info_t`, one MOD per process), `play` info line, `player` format line, title, playlist and file filter, Files opens `.mod`; host tests, `audio.t` (2026-12-14). Game music (9.17h3/h4) not built yet: the MOD notes are in their plans. 11.12 done.

### 12. Project webpage

- [x] D1 Bring the old `doc/` files up to date: superseded by 12.2, which replaced them.
- [x] 12.2a Documentation skeleton (folder READMEs), board-testing how-to in `test/board/README.md`, `make examples-test` (`test/examples/check.py`), first example. Developed 2026-12-13.
- [x] 12.2b User documentation (`doc/user/`: overview, getting started, files, configuration, network, kshell, oddities). Developed 2026-12-13.
- [x] 12.2c Applications (`doc/user/apps/`: shell, POSIX and GUI pages; no screenshots yet). Developed 2026-12-13.
- [x] 12.2d Developer getting started and POSIX headers (`doc/developer/getting-started-sdk.md`, `doc/developer/posix/`); `sdk/README.md` shrunk to a pointer. Developed 2026-12-13.
- [x] 12.2e Ace of Clubs headers and Lua modules (`doc/developer/ace/`, `doc/developer/lua/`). Developed 2026-12-13.
- [x] 12.2f GUI development (`doc/developer/gui/`: overview, wm_client, ui, widgets, ui_term; no screenshots yet). Developed 2026-12-13.
- [x] 12.2g Examples (`doc/developer/examples/`, 17 pages). Developed 2026-12-13.
- [x] 12.2h Internals 1 (`doc/internals/`: hardware, kernel overview, boot, memory, processes, file systems, IPC). Developed 2026-12-13.
- [x] 12.2i Internals 2 (`doc/internals/drivers/`, `modules/`, graphics card, networking, build; link check). Developed 2026-12-13.
- [x] 12.2 User and programmer documentation in Markdown (`doc/`), nine parts 12.2a-i. Developed 2026-12-13.
- [x] 12.3a Card change for screenshots: start (0x03) and next (0x04) commands, FVB in host-paced chunks (event type 10). Done 2026-12-13 in the graphics card project (commit 3f23d6b, protocol 4).
- [x] 12.3b WM request (`WM_SHOT`), `screenshot` program, `kernel/tools/screenshot.py` (PNG + FVB over the debug USB port). Developed 2026-12-13 (code in 24b4dc8, closed by f3644df).

### 13. kshell rewrite → needs 3.6, 3.7, 3.8
- [x] 13.1 Rewrite kshell as a stop-the-world kernel monitor for emergencies, debugging and temporary feature tests: a top-priority kernel task (not a process) that freezes every other task by starvation and resumes them exactly on exit; its own polled UART console (no TTY; TTY_KSHELL removed); memory, tasks, heap, ps/kill, card rescue, file commands, gpu, date, a small `edit` editor and a `test` section; runs no programs. 9.6's button enters it. Done 2026-12-06: `.claude/modules/kernel/kshell.md`.

### 15. Terminal emulation → needed by 8.12, 9.3

- [x] 15.1 Port libvterm into `sdk/vterm/`.
- [x] 15.2 Test program that feeds escape sequences to libvterm.
- [x] 15.3 Pseudo-terminals (`openpty`), so a terminal emulator can run `sh`.

### 14. Far future

- [x] 14.9 Shared libraries for programs: done as 16.58a-e (`DT_NEEDED` in the loader, `/sys/lib`); closed 2026-12-21.
- [x] 14.24 Git client: libgit2 + its `lg2` front-end as `git` (`modules/apps/git.md`): a ABI additions (`fsync`, `realpath`, `qsort_r`), b vendor libgit2 and offline `git`, c network (TLS stream, credentials, clone/fetch/push), d `pull`, the other commands, `git.t`, docs (`doc/user/apps/shell/git.md`), e IDE Git menu and buttons (Commit + Push, Pull, Status; `doc/user/apps/gui/ide.md` "Git") (done 2026-12-15).

- [x] 14.25a RAM drive `/tmp`: kernel (`fs_ram.c`), `ace_fs_ram_create/delete`, `ramdisk` program, `size_parse` (`sdk/util/size_util.c`), 1 MB created by `init` from `fs.tmp_size`; 14.21 merged into 14.25 (done 2026-12-17).
- [x] 14.25c IDE: Play builds Teal on the RAM drive (`/tmp/ide<project>`) when there is one, else `.compiled/`; `tl_build.lua --out DIR` (done 2026-12-17).
- [x] 14.25d WM monitor panel: no internal-RAM chart (text line only), a `Tmp used / size` line when the RAM drive exists (done 2026-12-17).
- [x] 14.25b File Manager: `tmp` root with a RAM-chip icon, F5 rereads the drives (`fv_refresh_roots`, `fp_roots_diff`) (done 2026-12-17).
- [x] 14.12a Shared SSH library `programs/lib/ssh/` (wire, cipher, kex, sha256, fingerprint, and the new packet layer `ssh_packet.[ch]` taken out of `ssh_proto.c`), built into `ssh` through `ACE_SSH_LIB` in `rom.cmake`; the client is unchanged (ssh.t and test_ssh.py pass); done 2026-12-20.
- [x] 14.12b1 SSH server engine, transport: `programs/lib/ssh/sshd_proto.[ch]` (version, KEXINIT, curve25519 key exchange signed by the host key, strict KEX, `ssh-userauth` service), `hostkey_file.[ch]` (OpenSSH Ed25519 key file and public line), `hostkey_blob`/`hostkey_sign` in `kex.c`; `test_sshd_proto` runs the client engine against it; done 2026-12-20.
- [x] 14.12b2 SSH server engine, login and session: `programs/lib/ssh/sshd_conn.c` (password and ed25519 publickey login with signature check, one session channel: pty, shell, exec, subsystem, data with flow control, window change, exit status), events and calls in `sshd_proto.h`, `hostkey_verify_data` in `kex.c`; host-tested against the client engine and hand-built packets; done 2026-12-20.
- [x] 14.12c `sshd` program `programs/sh/sshd/` (`sshd [-p PORT]`: poll loop, shell and exec on a pty or on pipes, Ed25519 `authorized_keys` and `remote.password` login, host key made on first start, `[services]` entry, `remote_conf_load_opt`); `sshd_keys.c` host-tested, `sshd.t` and `test_sshd.py` (the Pi's OpenSSH against the board); `doc/user/apps/shell/sshd.md`; done 2026-12-20.
- [x] 14.12d SFTP v3 engine `programs/sh/sshd/sftp.[ch]` and path rules `sftp_path.[ch]` (I/O-free, file calls through a table, 8 handles, 64 KB output back-pressure, `/` and `/sys` read-only), host-tested by `test_sftp`; done 2026-12-20.
- [x] 14.12e SFTP in `sshd` (`sshd.c`: the `sftp` subsystem feeds the engine, answers go out through `sshd_send`; EOF ends with exit status 0); board tests with the Pi's `scp` (300 KB round trip, 169 KB/s, `-r`) and `sftp -b` in `test_sshd.py`; `doc/user/apps/shell/sshd.md` File transfer; done 2026-12-20.
- [x] 14.27a CHIP-8 ROMs collected in `programs/chip8/` (5 classics, 5 CC0 homebrew games, Timendus's test suite v4.3 in `tests/`) with `SOURCES.md` (titles, authors, licenses, tick rates); `chip8` and `chip8/tests` in `rom_subdirs` (`/sys/chip8`, 66425 bytes of games, 8029 of tests); done 2026-12-20.
- [x] 14.27b CHIP-8 core `programs/wm/chip8/chip8_cpu.[ch]` (CHIP-8, SUPER-CHIP, XO-CHIP; six quirk bits; pure C) with a stub `chip8.c`; host test `test_chip8` (opcodes, quirks, test-suite ROMs against ASCII snapshots in `test/snap/`); done 2026-12-20.
- [x] 14.27c `chip8` front end (`programs/wm/chip8/chip8.c`, `chip8_screen.[ch]`, `chip8_keys.[ch]`): game window, screen drawn as rectangles against the last two frames, keypad, buzzer, options `-m -s -q -t -v`, F5-F8; host test `test_chip8_screen`, board test `chip8.t`, `doc/user/apps/gui/chip8.md`; done 2026-12-20.
- [x] 14.27d `chip8` picker (`chip8_pick.[ch]`: list of `/sys/chip8` with a "Tests..." line, `chip8 DIR`), folder index `chip8.txt` (`chip8_index.[ch]`, per-ROM mode, IPF, quirks, title; files in `programs/chip8/` and `tests/`), Start menu `[Emulators]` CHIP-8 entry, Files opens `.ch8 .sc8 .xo8` (`open_util` `OPEN_CHIP8`); host test `test_chip8_index`, board test `chip8.t`, `doc/user/apps/gui/chip8.md`; done 2026-12-20.
- [x] 14.12 SSH server `sshd` (was 8.7): own engine on the shared `programs/lib/ssh/`, Ed25519 key and password login, shell/exec on a pty or pipes, SFTP for `scp`/`sftp` (a-e above); done 2026-12-20.

### 16. Bugs and improvements
- [x] 16.64 Settings Memory page: `stackbar` (`programs/wm/settings/settings_widgets.c`) erases its title line and all six legend cells with the face color before drawing, and `sw_stackbar_set` does nothing when the content is unchanged; done 2026-12-21.
- [x] 16.69 `kernel/tools/attach.sh [-k] [-l LOG] [COMMAND[@SECONDS]...]`: runs sh (or, with `-k`, kshell, left again with `exit`) commands on a live board over the debug USB port, through `kshell-drive.sh`, without resetting it (smoke test: three runs, no boot banner, uptime and pids kept growing); docs in `test/board/README.md` "Looking at a live board"; done 2026-12-21.
- [x] 16.67a Doc sweep of `doc/user`: link checker `kernel/tools/doc-links.py` (`make doc-check`, self-test in `make test`); pages renamed to unique names (`volumes.md`, `ftpwin.md`, `gopherwin.md`); GUI and game pages brought to the template; facts checked against the code; done 2026-12-21.
- [x] 16.67b Doc sweep of `doc/internals` and `doc/game`: game pages renamed `game-*.md`; kernel header pages matched to the headers (missing functions and types added); boot order, clock (UTC), port names, sizes and `.claude/` or task references fixed; done 2026-12-21.
- [x] 16.67c Doc sweep of `doc/developer/lua` and the top-level `doc/developer/*.md` pages: library pages renamed `lib-ftp`, `lib-gemini`, `lib-gopher`, `lib-mail`, `lib-rss`, `service-h` (unique names; `make doc-check` clean); `size_util.h` and `mod_sniff` documented; clock, `posix.access` and indirect text fixed; done 2026-12-21.
- [x] 16.67d Doc sweep of `doc/developer/gui`, `ace`, `posix`: functions checked against `sdk/include/ace`, `sdk/ui`, `sdk/symbols.txt`; `atof`/`fsync` contradictions fixed, `pthread` ENOTSUP calls named, `ui_view` called the document view; done 2026-12-21.
- [x] 16.67e Doc sweep of `doc/developer/examples`, the READMEs and `credits.md`: `ex-time.md` (UTC clock), `doc/README.md`'s tree in its folders' order, credits for every vendored library, font, picture and data set; done 2026-12-21.
- [x] 16.67 `doc/` consistency sweep (a-e): every page checked against the code, unique file names, `make doc-check`; done 2026-12-21.

- [x] 16.1 Faster development tasks: `boot.t` stops listing `/sys/tests`, a code map for the WM.
- [x] 16.2 Bug: a label does not erase its old text when the text changes.
- [x] 16.3 Flaky `test_ui_term`: the fake clock of the UI test backend is fully fake (the event-loop `poll` is wrapped to advance it).
- [x] 16.5 Audit of what the graphics card could take from the ESP32 (report `.claude/reviews/16.5-card-offload-audit.md`): the link clock first (16.5a), then dotted and bevel commands (16.5b).
- [x] 16.5a Link clock smoke test: `gpu.clock_khz` overrides the card's advertised clock, `gputest speed`, `link-clock-sweep.sh`; clean at 1200 kHz, 1 of 3 speed runs lost at 2000, all lost from 4000 (report `.claude/reviews/16.5-card-offload-audit.md`).
- [x] 16.5b `sdk/ui` draws focus rings, bevels and tree dotted lines with the card's protocol 8 commands 0x2F-0x31 (one command each; no fallback).
- [x] 16.6 The ROM disk moved out of the app image into its own flash partition (4 MB app, ~12 MB `rom`): a: image format, `mkrom.py` and the C reader; b: partition, build, mapped mount.
- [x] 16.10 Full code review of the whole code base (report `.claude/reviews/16.10-full-code-review.md`); its fixes are 16.11-16.26.
- [x] 16.11 Kernel process fixes (review §1) (done 2026-12-15).
- [x] 16.12 Kernel file fixes (review §2.1, 2.3-2.7) (done 2026-12-15).
- [x] 16.13 Forced unmount leaves file_vfs nodes on closed VFS fds (review §2.2) (done 2026-12-15).
- [x] 16.14 Kernel net, audio and driver fixes (review §3.1, 3.3-3.8) (done 2026-12-15).
- [x] 16.15 TLS concurrent writers (review §3.2) (done 2026-12-15).
- [x] 16.16 kshell and init fixes (review §4) (done 2026-12-15).
- [x] 16.17 sdk/ui core fixes (review §5.1-5.7, 5.9, 5.10) (done 2026-12-15).
- [x] 16.18 Code editor, Markdown view and terminal widget fixes (review §6.1-6.8) (done 2026-12-15).
- [x] 16.19 SDK audio and game library fixes (review §7) (done 2026-12-15).
- [x] 16.20 Window manager fixes (review §8) (done 2026-12-15).
- [x] 16.21 Small GUI apps and games fixes (review §10) (done 2026-12-15).
- [x] 16.22 IDE, Files, Settings and pixed fixes (review §9.1-9.10, 9.12) (done 2026-12-15; §9.11 became 16.26b).
- [x] 16.23 sh, httpd and telnetd fixes (review §11.1-11.7) (done 2026-12-15; §11.8 became 16.26a; telnetd has no head deadline, only its 60 s login one).
- [x] 16.24 ssh, gopher and fetch fixes (review §12.1-12.6, 12.8) (done 2026-12-15).
- [x] 16.25 git credentials, Lua modules and small tools fixes (review §13) (done 2026-12-15).
- [x] 16.26 Duplicated code across programs and the SDK (review §5.8, 6.9, 9.11, 10.9, 11.8, 12.7): a `sdk/util/` (`net_util.h`, `path_util.h`, `file_util.h`), b/c `ui_doc.h` for notepad and hexedit (pixed not moved: its rules differ), d/e shared ui, code, md and term helpers (done 2026-12-15).
- [x] 16.27 Boots to sh, not the GUI (done 2026-12-15: run.py restores init.session in a finally; board not attached, so the stale setting is still to clear with config unset init.session).
- [x] 16.33 Start menu layout (`programs/etc/start.menu` and the WM's fixed items) (done 2026-12-15: layout in start.menu with a new [] line for top-level runs between submenus; kshell left out of the menu; the Windows icon shows the count; not seen on the board (none attached)).
- [x] 16.32 Widget fixes (done 2026-12-15: file dialogs list a ../ row; a toggle losing the focus repaints what is behind it, so the old radio's ring goes; host tests only).
- [x] 16.34 Small app fixes, part 1 (done 2026-12-15: Files rows, IDE Run buttons, Markdown code color; Notepad and IDE Find ignore the dialog-done event, whose arg was read as a find request).
- [x] 16.35 Small app fixes, part 2 (done 2026-12-15: calculator keys 38x24 and 36x26, synth keeps the keyboard and shows the key letters, player Open icon is a folder, pixed tools group below its title, i2cgui window 622 wide, game window titles say Ctrl+Enter; host tests only).
- [x] 16.36 Terminal (done 2026-12-15: [term] inset_h/inset_v and two fields in Terminal Settings; host tests only).
- [x] 16.31 The WM's own dialogs are blank (done 2026-12-15: the card sends a dialog's client Expose with count 4 and the frame's last, so drawing only at count 0 skipped the client; draws on every Expose, OK left of Cancel; checked on the board by Andre).
- [x] 16.30 A drop-down in a modal dialog hangs it (a closed popup is destroyed on the WM at once, not at the reap a dialog run inside a callback never reaches).
- [x] 16.37 Files (a held Enter no longer repeats into the window the focus moved to; it opened a hex editor per repeat after a rename dialog).
- [x] 16.40 Markdown widget (`ui_md`) (inline code spans stay on one line when they fit).
- [x] 16.42 Bug: the GUI terminal's inset moved the scroll bar (done 2026-12-17: `ui_term_set_inset`; the widget paints the inset, the bar stays on the window's right edge).
- [x] 16.9 fd use-after-free in threaded processes (a syscall holds its own reference to the file; plan fd-refs.md).
- [x] 16.28 GUI flicker (a-e: WM back buffers, sdk/ui repaints less, scrolling moves pixels; plans flicker-*.md).
- [x] 16.38 Files list (a: ui_list icons, columns, header; b: Files shows icons per row, Size and Modified columns, transparent icons; plans list-columns.md, files-list-columns.md).
- [x] 16.7 Tell an executable file from a non-executable one (a kernel modes and chmod, b #! in spawn, c sh lookup, ls color, Files, httpd; plans exec-bit*.md, shebang.md).
- [x] 16.41 Bug: selecting text in the Markdown widget flickered: a selection change repaints only the lines that changed (done 2026-12-15).
- [x] 16.39a kshell `audio sweep` (I2S format sweep, diagnostic driver calls); Andre fills the listening table; stop and report. Done 2026-12-15 (05e30f7); table in OPEN_QUESTIONS "Audio wiring unknowns".
- [x] 16.39b The I2S format follows the speaker setting (speaker on = 16/16 Philips, off = 32/16 for the headphones), default volume rechecked by ear. Done 2026-12-15; Andre listens at volume 50 on both outputs (COVERAGE "Checks by hand").
- [x] 16.39c Vendor libxm (`sdk/xm/`, smoke first), `<xmfile.h>` reader, host tests. Done 2026-12-15; board smoke: 8 channels all playing = 29 % of real time, 32 = 109 %.
- [x] 16.39d `AF_XM` in `<audiofile.h>`; `play`, `player`, Files, `audio.t`. Done 2026-12-15; Andre plays a real XM by hand (COVERAGE "Checks by hand").
- [x] 16.43 Board test mode: the battery ignores the SD card's settings and leaves the card untouched outside `/sd/tmp/bt` (kernel RAM config layer, flag in RTC memory, runner turns it on). Done 2026-12-16 (RTC flag did not survive the EN reset: NVS key; kshell `testmode`; runner turns it on/off).
- [x] 16.45 Test mode safeguard (done 2026-12-17: the runner survives SIGTERM/SIGHUP, `make board-test-off`, a boot line when test mode is on, skill rule).
- [x] 16.44 Bug: the IDE leaked its 100 ms reap timer after a hang-up (Stop, or EOF before exit): blank lines in the output pane and the next run killed; `finish()` now cancels it and `reap_poll` stops itself with no run (done 2026-12-16).
- [x] 16.46a Card protocol 7 client vendored (`sdk/fortuna_client/`); the WM logs event 12 and asks for info (`test_fc_events`); done 2026-12-18 (Ctrl+F12 smoke is a hand check in COVERAGE).
- [x] 16.46b `WM_SCREEN` message, `WM_EV_SCREEN`, `wm_screen()` refreshed (WM protocol 11; `test_screen`, `doc/developer/gui/wm-client.md`, `wm-protocol.md`); done 2026-12-18.
- [x] 16.46c The WM picks 848x480 on a 16:9 monitor and switches at runtime, refitting windows (`programs/wm/wm/wm_aspect.c`, `test_wm_aspect`); done 2026-12-18 (untested on a 16:9 card: COVERAGE "Checks by hand").
- [x] 16.47 Hex view repaints only changed rows, no blank frame; a label with unchanged text repaints nothing (`ui_hex`, `ui_label.c`); done 2026-12-18 (look: COVERAGE "Checks by hand").
- [x] 16.49 Code blocks in the Markdown view (`ui_md`, `mdview`, Help) never wrap: a block wider than its box gets its own horizontal bar (thumb, track, Shift+wheel, Find reveals matches) (`sdk/ui/md/`, `doc/developer/gui/ui-md.md`; done 2026-12-18; hand check pending).
- [x] 16.50a Vendor JPEGDEC and libspng (`sdk/jpegdec/`, `sdk/spng/`), measure them on the board (`imgsmoke -m/-j/-p`, `modules/apps/image.md` "As measured (16.50a)"); a progressive JPEG above the stb threshold shows as a 1/8 preview; done 2026-12-18.
- [x] 16.50b `img_decode_fit` with JPEGDEC (1/1 to 1/8; a progressive JPEG over 0.4 MP is a 1/8 preview), `img_convert` on it (`sdk/image/image_jpeg.c`); done 2026-12-18.
- [x] 16.50c PNG read row by row with libspng, shrunk by N x N averaging while reading (`sdk/image/image_png.c`; interlaced PNG stays on stb at 1 MP); done 2026-12-18.
- [x] 16.50d Image Viewer on `img_decode_fit` (source size and `preview` in the status line), refusal messages name the limits, board fixtures `photo.jpg`, `photop.jpg`, `wide.png` and `images.t`; done 2026-12-18 (JPEG/PNG up to 50 MP; `doc/developer/image.md`).
- [x] 16.53 sh: a line wider than the screen stays editable: the editor reads the terminal width and tracks its row (`sh_edit.c`, `test_edit`, `doc/user/apps/shell/sh.md`); done 2026-12-18 (hand check in COVERAGE "sh long lines").
- [x] 16.54 sh: plain echo again after 16.53: the editor tracks row, column and the deferred wrap, sends no needless cursor move or line break; board `sh ntp sbase` 200 passed; done 2026-12-18.
- [x] 16.51 The system clock holds UTC: `time()` and the DS1307 hold UTC, the zone is `TZ` from `clock.utc_offset` (unset = UTC, NTP works without it); typed times are local; fixes TLS "certificate not yet valid". Board `ntp tls settings config sbase fs boot` passed; done 2026-12-18.
- [x] 16.55 The board runner switches test mode on the UART boot line's proof (`test/board/run.py`, `test/board/README.md`); done 2026-12-18.
- [x] 16.56 Downloads very slow: closed without a fix (Andre, 2026-12-18). 16.56a measured it at the board (plan file in git history, `git show ed4e417:.claude/plans/download-speed.md`, results in 31df541): 1 MB over Wi-Fi runs at 130-450 KB/s on every path (raw TCP 420, `fetch` 450 to /dev/null and 260 to SD, HTTPS 207, gopher 155, FTP and `ftpwin` ~205); the 33 KB/s was not reproduced. The likely network cap is the default 5.7 KB TCP window (~540 KB/s at 10.5 ms RTT); the larger-window test (step 6) was not done. Reopen if the slowdown comes back.
- [x] 16.57 Host tests under a memory and time cap: each test runs under `ulimit -v` 384 MB and `timeout` 120 s (`test/host.mk`, `TEST_VMEM_KB`, `TEST_TIMEOUT`; largest test under 128 MB; `doc/internals/build.md`); done 2026-12-19.
- [x] 16.48 The hex editor (`hexedit`) opens as wide as a full row (574 px at font 0): grows from a 50 ms timer once the WM has placed the window.
- [x] 16.58a Loader: `DT_NEEDED`, one copy per process shared with its modules, name scopes, errors, `ps` and backtraces; `libdltest` and `dltest` (first step is a smoke test: stop if elf_loader balks). Done 2026-12-19.
- [x] 16.58b SDK: `ace_library`, `USES`/`ACE_USES` in CMake and make, versioned names, functions-only symbol check, `doc/developer/shared-libraries.md`. Done 2026-12-19.
- [x] 16.58c `libwm` and `libui`: every `/sys` window program, game and the Lua `ui.so`/`game.so` switch; flash before/after; full battery. Done 2026-12-19.
- [x] 16.58d `libz`, `libimage`, `libuiview`, `libuicode`, `libuiterm` and their programs; flash before/after. Done 2026-12-19.
- [x] 16.58e `libaudio` and `libgame`: `play`, `player`, the five games, `gamedemo`, `gametest` and `game.so` switch; smoke tests stay static; `/sys` 6.6 -> 5.9 MB in `rom.bin`. Done 2026-12-19.
- [x] 16.59 Test programs out of the user ROM image: `/sys/tests.tgz` (built by `kernel/tools/mktests.py`, 0.7 MB) replaces `/sys/tests`, the board runner unpacks it to `/sd/tests` (`Board.sync_tests`), the samples users run are in `/sys/demos`; `/sys` 5.9 -> 5.5 MB in `rom.bin`. Done 2026-12-19.
- [x] 16.62 `/sd/bin` in the default `PATH` (after `/sys/sh:/sys/wm`): `init`, `sh`, `posix_spawnp` fallback; test in `exec.t`.
- [x] 16.58 Flash-only shared libraries (a-e above); done 2026-12-19.
- [x] 16.61 Compressed documents on the ROM disk: the driver inflates files the build marks on `open`, image format 2; `rom.bin` 7.64 -> 6.91 MB; done 2026-12-19.
- [x] 16.63 Starfield stutter: `starbench` and `GAME_STATS` (a); program sleeps never busy-wait, starfield at 60 fps (b); done 2026-12-19. `scrsaver.t` passes with it; two failed runs in between were the UART garbling (16.8).
- [x] 16.65a Board runner measures: `Timeout` failures, `[timeout|mismatch|crash]` tag, per-file time, boots and boot time, five slowest files, failure kinds (`test/board/run.py`, README); done 2026-12-20.
- [x] 16.65b Board runner resets only when dirty: baseline from `memwatch` and `config` after each boot, leaks reported as warnings, reset after a failed or dirty file, `% reboot` (boot.t, config.t), `--reset-each` (`test/board/run.py`, README, COVERAGE); done 2026-12-20.
- [x] 16.65c Board runner cuts the cascade when the graphics card is lost: `card_alive()`, reset and recheck after a failed card file, `card lost after X.t` skips and summary line (`test/board/run.py`, README, COVERAGE hand check); done 2026-12-20.
- [x] 16.65d `bt.lua` wait helper (`programs/tests/bt.lua`, packed in tests.tgz; commands wm-start/stop, spawn, stop, wait-window, wait-no-window, wait-file, wait-exit, wait-port), `bt.t`, `wm.t` and `notepad.t` converted (wm.t ~46 -> 40 s, notepad.t ~20 -> 13 s); README "Waiting", COVERAGE; done 2026-12-20.
- [x] 16.65e1 Sleeps to waits in `calc chip8 files frotz games geminiwin gopherwin help hexedit i2cgui ide imgview` (`test/board/*.t`); `bt.lua` gained `wait-window-prefix` and `wait-no-window-prefix` for titles with an unknown tail; the `nc -l` sleeps stay, commented; done 2026-12-20.
- [x] 16.65e2 Sleeps to waits in `ftpwin game mail mdview news pixed rss scrsaver settings synth_app term weather web wificonf wiki` (`test/board/*.t`); logs of started programs are now `NAME.err`; the one-connection servers (`ftpserv -once`, `webserv.lua`, `nc -l`) keep a commented sleep, as do empty-log checks; scrsaver waits for the idle-minutes log line instead of 75 s; ftpwin.t's `export` fixed; weather.t now stops its WM; done 2026-12-20.
- [x] 16.65e3 Sleeps to waits in `ftp.t` and `telnetd.t` (`test/board/`): `ftpserv.lua` got `-ready` (prints `# listening`), each case spawns it with `bt.lua spawn`, waits for that line and for the server to end; telnetd is started, waited for and stopped with `bt.lua`; `fetch.t` and `telnet.t` keep their `nc -l` sleeps, now commented (no ready signal; `nc -w` timeouts); done 2026-12-20.
- [x] 16.65e4 Sleeps to waits in the remaining files (`test/board/`): `ipc.t`, `poll.t`, `httpd.t`, `programs.t`, `sh.t`, `audio.t`, `net.t`, `gopher.t` wait with `bt.lua wait-file` (queues, log lines, output files); every other kept sleep (`nc -l` listeners, timers, backoffs, timeouts under test) has a comment saying why; done 2026-12-20.
- [x] 16.65 Faster, more precise board tests (a-e4 above; DECISIONS "Faster board tests (16.65)"); done 2026-12-20.
- [x] 16.66a Battery timing (`test/board/run.py`, `timing.py`): every command typed is timed (type, run, prompt) into `out/timing.tsv`; the summary prints a `time:` block (totals, 10 slowest, by program, fixed sleeps); `--probe` measures program start costs; README "Timing"; done 2026-12-21.
- [x] 16.70 Theme "sepia" removed from the built-in text themes: `programs/etc/textthemes/sepia.conf` no longer ships; `doc/user/text-themes.md` and `doc/developer/gui/ui-theme.md` list light, dark, green; done 2026-12-21.
- [x] 16.72 `make` builds SDK programs that set `ACE_USES` (`ace_lib_closure_step` in `sdk/ace.mk` recursed for ever and segfaulted); test `test/sdk-uses/` in `test-sdk`, compared with the CMake build; done 2026-12-21.

### 17. Internet

- [x] 17.2a1 FTP library, pure parts (`sdk/ftp/`: `ftp_url`, `ftp_reply`, `ftp_list`; host-tested; done 2026-12-17).
- [x] 17.2b `ftp` command-line client (`programs/sh/ftp/`, `doc/user/apps/shell/ftp.md`), test server `programs/tests/ftpserv.lua`, `test/board/ftp.t`; done 2026-12-17.
- [x] 17.2c1 `ftpwin`: two panes, Connect, browsing, worker (`programs/wm/ftpwin/`, icons to `sdk/ui/ui_fileicons`, `fmt_util`, `doc/user/apps/gui/ftp.md`, `test/board/ftpwin.t`); done 2026-12-17.
- [x] 17.2c2 `ftpwin`: Download/Upload buttons, the queue, progress, Stop, overwrite question, quit question (`ftp_queue`, `doc/user/apps/gui/ftp.md`); done 2026-12-17 (not driven by the battery: COVERAGE `ftpwin.t`).
- [x] 17.2c3 `ftpwin`: remote New Folder/Rename/Delete, drag and drop, folder transfers (`ftp_walk`, `doc/user/apps/gui/ftp.md`); done 2026-12-17 (hand checks in COVERAGE `ftpwin.t`).
- [x] 17.2h1 Shared opener: Files' open table in `sdk/util/open_util` (`open_with`, `open_is_gui`, `open_file`; host-tested; done 2026-12-17).
- [x] 17.2h2 `ftpwin`: double click opens local files, and remote ones through a temp download (`FQ_OPEN`, `fp_open_check`, `doc/user/apps/gui/ftp.md`; done 2026-12-17; hand checks in COVERAGE `ftpwin.t`).
- [x] 17.2e1 Shared bookmarks: the list `sdk/util/bookmarks` (`ACE_UTIL_BM`) and the Organize dialog `ui_bookmarks_run` (`sdk/ui/bm/`, `ACE_UI_BM`; host-tested, `doc/developer/util.md`, `gui/ui.md`; done 2026-12-17).
- [x] 17.2e2 `ftpwin` Bookmarks menu: Add (Ctrl+B), open (same server lists the folder, another reconnects), Organize through `ui_bookmarks_run`; `$HOME/.ftp-bookmarks` (`programs/wm/ftpwin/ftp_marks.[ch]`, `doc/user/apps/gui/ftp.md`; done 2026-12-18).
- [x] 17.2a2 FTP library: the session (`sdk/ftp/ftp.[ch]`, `ACE_FTP`, fake-server host test, `doc/developer/ftp.md`; done 2026-12-17).
- [x] 17.2f Connect dialog showed the test server's port, not 21: no code change; hand drives on the board now run in test mode (DECISIONS "Hand drives in test mode (17.2f)", `/dev` skill); the board's `ftp.*` settings cleared by Andre; done 2026-12-17.
- [x] 17.2g `ftpwin`: no Modified column, Name and Size only (done 2026-12-18).
- [x] 17.2i `ftpwin` bookmarks keep the password: `ftp_url_format` writes `user:pass@`, `bm_url_display` hides it on screen (`doc/user/apps/gui/ftp.md`; done 2026-12-18).
- [x] 17.1h1 `ui_md`: pictures no taller than a line sit in the text (`C_IPIC` cells, wrap like a word); one ask, slot and budget charge per distinct `src` on a page (`lead[]`); done 2026-12-18.
- [x] 17.1h2 `gopherwin`: 12x12 type icons (`icon:NAME` pictures from `gopher_icons.c`) replace the `[DIR]` labels in menus; done 2026-12-18.
- [x] 17.6a `stb_image` v2.34 vendored in `sdk/stb/` (`ACE_STB`) and `imgsmoke` run on the board: all six fixtures decode, `big.jpg` (800x600) in 408 ms, 9.4 KB of stack, program 36 KB; waits for Andre's OK before 17.6b (`modules/apps/image.md`); done 2026-12-17.
- [x] 17.6b The image library `sdk/image/` (`<image.h>`: decode, fit, FS/ordered/no dithering to the card's 16 colors, FVB; `doc/developer/image.md`, `modules/apps/image.md`); `imgsmoke -c`, `images.t`; done 2026-12-18.
- [x] 17.6d `ui_md_images_from_files` (`sdk/ui/md/ui_md_files.c`); mdview and Help show images; the ROM carries the docs' PNGs; done 2026-12-18.
- [x] 17.6c Images in the Markdown view: `UI_IMAGE`, `ui_md_set_image`, `ui_md_image_failed` (`doc/developer/gui/ui-md.md`, `modules/apps/markdown.md`); host tests only show them (mdview and Help come with 17.6d); done 2026-12-18.
- [x] 17.1c Find in the Markdown view (`ui_md_find`, `doc/developer/gui/ui-md.md`); done 2026-12-17.
- [x] 17.1a Gopher library in the SDK (`sdk/gopher/`, `ACE_GOPHER`, `gopher_text` stays in the terminal client, `doc/developer/gopher.md`, `test_gopher_lib`); done 2026-12-17.
- [x] 17.1e `gopherwin` item actions: search, downloads (`gopher_job_start_file`), `h` links copied, telnet in `term`, Find, Save Page As, Copy Page URL (`doc/user/apps/gui/gopher.md`); done 2026-12-18.
- [x] 17.1f `gopherwin` bookmarks: Bookmarks menu (Add Ctrl+D, Organize, first 30), file `$HOME/.gopher-bookmarks` (`doc/user/apps/gui/gopher.md`); done 2026-12-18.
- [x] 17.1g `gopherwin` shows image items in place (a page of its own, converted on the UI thread from the fetched bytes; `doc/user/apps/gui/gopher.md`); done 2026-12-18.
- [x] 17.1d `gopherwin`, the Gopher window: toolbar, address, Back/Forward, fetch worker (`gopher_job`), Start menu, `gopherwin.t` (`doc/user/apps/gui/gopher.md`); done 2026-12-18.
- [x] 17.1b Gopher pages as Markdown (`programs/wm/gopherwin/gopher_md.[ch]`, `test_gopher_md`); done 2026-12-18.
- [x] 17.3 HTML widget: HTML in the document view `ui_view` (done 2026-12-18; decisions in `.claude/modules/apps/document.md` "HTML widget (17.3)", pages `doc/developer/gui/ui-view.md`, `doc/user/apps/gui/mdview.md`).
  - [x] 17.3a Rename `ui_md` -> `ui_view` (`sdk/ui/view/`, `ACE_UI_VIEW`, no behavior change; `ui_md_set_text` is `ui_view_set_markdown`).
  - [x] 17.3b Model and layout: block alignment, anchors anywhere (`ui_view_scroll_to_anchor`), table colspan and header flag.
  - [x] 17.3c The HTML tokenizer `html_tok` (revived from 14.3d), host-tested at every split.
  - [x] 17.3d1 HTML into the model: `ui_view_set_html`, `ui_view_title`; mdview opens `.html`/`.htm`; sample pages in `/sys/tests/html`.
  - [x] 17.3d2 HTML tables: a grid, or plain blocks when the table is used for layout; a 1 MB page parses and lays out in 3.5 s on the board.
  - [x] 17.3e Form fields in the HTML model and layout (`ui_view_form`, `ui_view_field`, boxes, Tab order with links).
  - [x] 17.3f Form controls in the widget: `view_form.{c,h}`, `UI_FORM` with a `ui_view_submit` (GET/POST urlencoded); hand checks in COVERAGE "HTML forms (17.3f)".
- [x] 17.5a `sdk/http` keep-alive pool: `http_pool` (`http_pool.[ch]`, `http_req.pool`, one retry of a GET on a stale pooled connection; `doc/developer/http.md`; done 2026-12-19; plan `web-http` deleted with 17.5b).
- [x] 17.5b `sdk/http` gzip and the cookie jar: `http_req.gzip` (inflates gzip/deflate bodies with zlib, `r->inflated`, EPROTO on bad data) and `http_req.jar` (`http_cookie.[ch]` restored from `48b938a^`); `doc/developer/http.md`; done 2026-12-19.
- [x] 17.5c1 `web` window (`programs/wm/web/`: `web.c`, `web_load`, `web_util`; toolbar, history, status-line progress, `web: timing` line, gemini:// opens `gemini`; `doc/user/apps/gui/web.md`, `test/board/web.t`, `test_web`); done 2026-12-19.
- [x] 17.5c2 `web` forms (`UI_FORM` -> GET/POST), cookie jar in `/sd/etc/web/cookies.txt` and downloads (restored with 14.3's code in 17.5c1; this task added the cookie check to `test/board/web.t`); done 2026-12-19.
- [x] 17.5e1 `web` instant Back/Forward: `web_pages` (10 pages, 1 MB, LRU by history entry id), "From memory"; the reader view was already restored by 14.3j; done 2026-12-19.
- [x] 17.5e2 `web`: bookmarks (`web_marks`, `~/.web-bookmarks`), Find, View Source (Notepad), gopher:// links spawn `gopherwin`, gopherwin `h` items spawn `web`; done 2026-12-19.
- [x] 17.5f `web` default bookmarks: ROM file `programs/etc/web/bookmarks` (13 plain-HTML sites, incl. Agência Brasil and LWN.net), `etc/web` in `rom_subdirs`, `test/board/web.t` checks the file; done 2026-12-19.
- [x] 17.5 Web browser `web` (a-f above: keep-alive and gzip, window, forms, images, instant Back, bookmarks, default bookmarks); done 2026-12-19.
- [x] 17.5d `web` images: `web_img` (queue of 40, two jobs on the pool, `img_convert`, `web: images` line), `web_cache` (512 KB LRU), View > Load Images, `[web] images`; board check on a keep-alive loopback server (`programs/tests/webserv.lua`); done 2026-12-19.
- [x] 17.14a `sdk/rss/` feed library (RSS 0.9x/2.0, RDF, Atom; recipe `ACE_RSS`) on vendored yxml (`sdk/yxml/`, `yxml_ace.c`); `doc/developer/rss.md`, host test `test_rss`; done 2026-12-19.
- [x] 17.14b `rss` window (`programs/wm/rss/`): feed list from `$HOME/.rss-feeds`, worker thread fetch (`rss_job`), items list, item in `ui_view` (`rss_page`), Add/Organize Feeds, Open in Browser, Copy Link; `doc/user/apps/gui/rss.md`, host tests `test_rss_page`/`test_rss_job`, board test `rss.t`; done 2026-12-19.
- [x] 17.14c `rss` read state (`rss_read.[ch]`, `$HOME/.rss-read`, hashes, 500 a feed), unread dots and counts, Mark Unread/All Read, default feeds `programs/etc/rss/feeds` (LWN, Hacker News, BBC; G1 dropped: 397 KB) copied to `$HOME/.rss-feeds`, Refresh All (Shift+F5); host test `test_rss_read`, board test `rss.t`; done 2026-12-19.
- [x] 17.14d OPML in `rss`: `sdk/rss/rss_opml.c` (`rss_opml_parse`, `rss_opml_write`), Feeds > Import OPML.../Export OPML... in the window; host tests in `test_rss`; `doc/developer/rss.md`, `doc/user/apps/gui/rss.md`; done 2026-12-19.
- [x] 17.14e `rss` pictures in the item page: `rss_images.[ch]` (queue of 40, cache 512 KB LRU), `rss_job` raw mode (`rss_job_start_raw`), lead image in `rss_page`, Item > Load Images; host tests `test_rss_images`/`test_rss_job`/`test_rss_page`; done 2026-12-19.
- [x] 17.14 RSS reader `rss` on the feed library `sdk/rss` (a-e above); done 2026-12-19.
- [x] 17.4a MIME and IMAP library restored, `b64` to `sdk/util/`, `imap_append`. Done 2026-12-19.
- [x] 17.4b SMTP and composer restored; memory parts, drafts, given Message-ID. Done 2026-12-19.
- [x] 17.4c1 The `mail` window (`programs/wm/mail/`: window, Options dialog, folder tree, header cache, message list, IMAP thread, timed check), `doc/user/apps/gui/mail.md`, board test `mail.t`; done 2026-12-19.
- [x] 17.4c2 Mail reading: `body.[ch]` (text and HTML part pick, decode, header block with attachment links, `cid:` lookup, remote-image scan), jobs BODY/PART/SAVE in `mail_net`, HTML or Markdown in the view, `cid:` and web pictures (the "Load images" link), mark read on open, attachments saved from the header links or Message menu; `doc/user/apps/gui/mail.md`, host test `test_body`; done 2026-12-20.
- [x] 17.4c3 Mail actions: Mark unread/read (Ctrl+U), Flag (Ctrl+L), Archive (A), Move to... (Ctrl+M, `mail_move.[ch]`), Delete (Del, to Trash or for good), jobs FLAGS/MOVE/DELETE in `mail_net`, `folders_find_role` in `mail_folders` (host-tested); `doc/user/apps/gui/mail.md`; done 2026-12-20.
- [x] 17.4c4 Mail Compose window (`mail_compose.[ch]`: New message Ctrl+N, Reply Ctrl+R, Reply all, Forward, attachments, Send), reply rules in `mail_reply.[ch]` (host-tested), `body_text`, jobs SEND (build, SMTP, Sent copy, `\Answered`) and ATTACH in `mail_net`; `doc/user/apps/gui/mail.md`; done 2026-12-20.
- [x] 17.4c5 Mail drafts on the server: Save draft (button, Ctrl+S) with the DRAFT job in `mail_net` (APPEND `\Draft \Seen`, older copy deleted by UID or Message-ID), Save/Discard/Cancel on close, Enter on a Drafts message opens it in Compose (sending it deletes the draft), `mail_draft.[ch]` host-tested; `doc/user/apps/gui/mail.md`; done 2026-12-20.
- [x] 17.4 E-mail: `sdk/mail/` and the GUI client `mail` (a, b, c1-c5); done 2026-12-20.
- [x] 17.18 Bookmark descriptions and default Gopher/FTP bookmarks from ROM: a `sdk/util/bookmarks` description field and `bm_load_or_default`, Organize's Edit...; b `gopherwin` 12 defaults; c `ftpwin` 11 defaults; done 2026-12-19.
- [x] 17.19a `ace_tls_info_t.fingerprint` (SHA-256 of the peer certificate via `psa_hash_compute` in `net_tls.c`), `tlstest get` and Lua `ssl` `info().fingerprint`; done 2026-12-19.
- [x] 17.19b `sdk/gemini/` (`gemini_url`, `gemini_resp`, `gemini_text`, `gemini_known`, `gemini_net`; recipe `ACE_GEMINI`), `/sd/tests/gemfetch`, host test `test_gemini_lib`, `gemini.t`, `test_gemini.py`, `doc/developer/gemini.md`; done 2026-12-19.
- [x] 17.19c1 `gemini` window (`programs/wm/gemini/`: `gemini`, `gemini_job`, `gemini_md`, `gemini_hist`), Start menu entry, host tests `test_gemini_md`/`test_gemini_hist`, board `geminiwin.t`, `doc/user/apps/gui/gemini.md`; done 2026-12-19.
- [x] 17.19c2 `gemini`: changed-certificate dialog (Yes keeps the new fingerprint and fetches once more), Page > Page Info (`gemini_info`, kept per history entry), Find, Save Page As, `image/*` pages and the Save dialog for other types; host test `test_gemini_info`; done 2026-12-19.
- [x] 17.19d `gemini`: Bookmarks menu (`gemini_marks`, `$HOME/.gemini-bookmarks`), ten ROM defaults in `/sys/etc/gemini/bookmarks`, default name from the first heading (`gmd_title`), `gemini://` links and addresses open the window from `gopherwin`; done 2026-12-19.
- [x] 17.15a cJSON 1.7.19 vendored unchanged in `sdk/cjson/` (recipe `ACE_CJSON`, header on the SDK path), host test `test_cjson`, page `doc/developer/json.md`; done 2026-12-19.
- [x] 17.15b `sdk/http/http_fetch`: parallel GETs into memory on threads (queue, results through a pipe, `max_bytes` cut, `clear`), host test `test_http_fetch`, `<http_fetch.h>` in `doc/developer/http.md`; done 2026-12-19.
- [x] 17.15c `wiki` (`programs/wm/wiki/`): window with search suggestions, article in `ui_view`, contents list, links (`wiki_classify_link`), Back/Forward (`wiki_hist`), `wiki_api` readers on cJSON, one `wiki_tab`; host tests, `test/board/wiki.t`, `doc/user/apps/gui/wiki.md`; done 2026-12-19.
- [x] 17.15d `wiki`: `wiki_clean` (drops edit links, references, navboxes, maintenance boxes, source-list sections; math alt; `https:` URLs), results page on a missing title (`wiki_read_search`), Random, English/Portuguese switch through langlinks (toolbar button, View menu), Wiki > Options (`wiki_options`), article cache of 5 / 1 MB (`wiki_cache`); host tests `test_wiki_clean`, `test_wiki_cache`, more in `test_wiki_api`; `doc/user/apps/gui/wiki.md`; done 2026-12-19.
- [x] 17.19 Gemini browser `gemini` (GUI, `[Internet]`) on `sdk/gemini`, TOFU certificates, ten default bookmarks from ROM; done 2026-12-19.
- [x] 17.15g1 `UI_LINK` carries a `ui_view_link` (`target`, `mods`, `button`) in `sdk/ui` (`ui_view.c`: middle button follows a link too, Enter with Shift/Ctrl follows); callers (gemini, gopherwin, help, mdview, wiki, ide, uidemo) updated; host test `test_link_modifiers`; `doc/developer/gui/ui-view.md`; done 2026-12-19.
- [x] 17.15g2 `wiki` tabs: `wiki_tabs.[ch]` (cap 8, per-tab language/history/load state), tab strip hidden with one tab, Ctrl+T/W/Tab, Ctrl+click and middle click open a link in a background tab, Open Selection in New Tab, tab fetch tags, cache shrink on ENOMEM; host tests `test_wiki_tabs`, `test_wiki_cache`; `doc/user/apps/gui/wiki.md`; done 2026-12-19.
- [x] 17.15f `wiki` section by section (`[wiki] load = sections`): `wiki_sections.[ch]` (outline, parts, page with "Load section" placeholders, `#wiki-load-N` links), `wiki_api` outline/section URLs and `wiki_read_outline`, `wiki_cache` entries that own their parts, contents from the outline, parts loaded by click, link, or scrolling (250 ms check); host tests `test_wiki_sections`, `test_wiki_api`, `test_wiki_cache`; `doc/user/apps/gui/wiki.md`; done 2026-12-19.
- [x] 17.15e `wiki` pictures: kernel limits raised first (32 fds per process, 24 sockets, 12 TLS sessions; kshell `ps` prints the files open in ESP-IDF's fd table), `wiki_clean` picks the widest `srcset` source within 600 px, a second `http_fetcher` for pictures (parallel 2, 1 MB, 40 per article), `img_convert` never scaling up, `wiki_imgcache.[ch]` (512 KB by URL), View > Images; host tests `test_wiki_clean`, `test_wiki_imgcache`; `doc/user/apps/gui/wiki.md`; done 2026-12-21.
- [x] 17.15 Wikipedia program `wiki` (a-g2 above: cJSON, `http_fetch`, window, clean-up, cache, tabs, sections, pictures); done 2026-12-21.
- [x] 17.17a `programs/wm/weather/`: `weather_api` (Open-Meteo URLs, forecast and geocoding readers on cJSON, WMO table, compass, `wx_local`) and `weather_places` (`~/.weather-places`), host tests `test_weather_api`, `test_weather_places` with real-answer fixtures; done 2026-12-19.
- [x] 17.17b `programs/wm/weather/weather.c` and `weather_fmt`: the Weather window (place drop-down, now band, 7-day list, status, F5, 30-minute refresh, `weather.units`), Start menu entry, `doc/user/apps/gui/weather.md`, host test `test_weather_fmt`, board test `weather.t`; done 2026-12-19.
- [x] 17.17c `programs/wm/weather/weather_settings.[ch]`: the settings window (places list with Remove and Set as home, geocoding search on its own fetcher, units radios, saved at each change; opens by itself with no places), `weather_places_changed`/`weather_units_changed` in `weather.c`, board test in `weather.t`; done 2026-12-19.
- [x] 17.17d `programs/wm/weather/weather_chart.[ch]` and `weather_chart_geom.[ch]`: the 48-hour chart (feels-like line, rain and snow bars with probability line, wind and gusts, 6-hour axis with local midnights and weekdays), host test `test_weather_chart_geom`; done 2026-12-19.
- [x] 17.17e `programs/wm/weather/weather_icons_art.[ch]` (pure: ten icon kinds at 16 and 32 px with moon variants for clear and partly cloudy, seven-segment digits 16x24, FVB with at most 14 colors) and `weather_icons.[ch]` (slots and upload, again on `UI_LOST`); the now band shows the 32 px icon and the feels-like in big digits, the 7-day list rows the 16 px icon, the chart a 16 px icon over each 6-hour tick; host test `test_weather_icons`; done 2026-12-19.
- [x] 17.16a `programs/wm/news/`: `news_api` (sections table, URL builders, list/article readers on cJSON, `news_id_from_url`) and `news_job` (worker thread over `http_run`, status passthrough, 1 MB cap, cancel); host tests `test_news_api` (hand-written fixtures), `test_news_job`; done 2026-12-19.
- [x] 17.16b `programs/wm/news/`: `news_page` (article to HTML, host test) and the `news` window (`news.c`: search box, sections, headlines with More..., article in `ui_view`, API Key... box and key message, Stop/Refresh, links to `/sys/wm/web`, article cache of 20), `[news]` in `system.conf`, Start menu entry, `doc/user/apps/gui/news.md`, board test `news.t`; also fixed 17.16a's `timegm`/`strndup` (not in the ABI); done 2026-12-19.
- [x] 17.16c `news`: the article's `main` picture (`show-fields=...,main`, before the body in `news_page`), pictures fetched one at a time after the article with the RSS reader's `rss_images` queue/cache (shared file, not copied) and `img_convert`, links to Guardian articles open in place; host tests, doc page; done 2026-12-19.
- [x] 17.20a NNTP client `sdk/mail/nntp.[ch]` (open with MODE READER and AUTHINFO, GROUP, OVER/XOVER, LIST ACTIVE, ARTICLE, POST) in `ACE_MAIL`, port 563 implicit TLS in `mconn_implicit_tls`, host test `test_nntp.c` with a fake server, `doc/developer/lib-mail.md` section; done 2026-12-21.
- [x] 17.20b The usenet program's pure parts in `programs/wm/usenet/` (`newsrc`, `threads` with the RFC 5322 date parser, `article`, `post`), host tests `test_newsrc`, `test_threads`, `test_article`, `test_post`; done 2026-12-21.
- [x] 17.20c `programs/wm/usenet/` reading window: `usenet_conf`, `usenet_net` (NNTP thread), `usenet_options`, `usenet_sub` (Subscribe dialog), `usenet.c` (groups with unread counts, thread tree, article view, `.newsrc` marks), `rom.cmake`, Start menu entry, board test `usenet.t`, `doc/user/apps/gui/usenet.md`; done 2026-12-21.
- [x] 17.20d Posting: `compose_t.newsgroups` in `sdk/mail/compose.[ch]` (test_compose), `programs/wm/usenet/usenet_compose.[ch]` (article window, one at a time), the NJ_POST job in `usenet_net.c` (never repeated), New post and Follow-up in `usenet.c`, docs; done 2026-12-21.
- [x] 17.20e Usenet Subscribe dialog as a tree of the server's groups: `programs/wm/usenet/grouplist.[ch]` (saved in `~/.newsgroups`, host test `test_grouplist`), `usenet_sub.c` (`ui_tree`, Filter, Refresh), NJ_LIST downloads the whole list; done 2026-12-22.
- [x] 17.20f Usenet > Subscribe lists the major hierarchies first, then a separator, then the rest: `[usenet] major` key (`USENET_DEFAULT_MAJOR`), `glist_parse_major`/`glist_order_major` in `programs/wm/usenet/grouplist.[ch]` (host test), `usenet_sub.c`, docs; done 2026-12-22.
- [x] 17.20 Usenet newsreader `usenet` (NNTP, text only, read and post), in the `[Internet]` menu: `sdk/mail/nntp.[ch]` and `programs/wm/usenet/` (17.20a-d); done 2026-12-21.

### 18. Emulators

- [x] 14.26a CP/M drive A:'s files collected into `programs/sh/cpm/disk/`: 1.29 MB plain, 0.69 MB deflated (Andre's OK 2026-12-19).
- [x] 14.26b `cpm` (`programs/sh/cpm/`, RunCPM 6.9 vendored in `runcpm/`): drives A: (read-only) and B: (`/sd/cpm/B`), raw console, Ctrl-] leaves, `test/board/test_cpm.py`, `doc/user/apps/shell/cpm.md`; done 2026-12-19.
- [x] 14.26c drive A: in the ROM disk as `/sys/cpm/A` (79 files, `COMPRESS`; `rom.cmake`), `cpm` uses it with no override (`CPM_A` removed), Start menu `[Emulators]` > CP/M, `test_cpm.py` (ROM drive, Zork), docs; also `_CheckSUB` in vendored RunCPM looks for exactly `$$$.SUB` (HI-TECH C's `$EXEC.COM` made the CCP think a SUBMIT was running); done 2026-12-19.
- [x] 14.28 Frotz: window program `frotz` with its own Z-machine screen widget, text `dfrotz`, stories in `/sys/zcode`, Start menu entry (a-f above); done 2026-12-19.
- [x] 14.28a Story files in `programs/zcode/` (`/sys/zcode/`, in the ROM disk): Zork I (MIT, Microsoft 2025), 9:05, Shade, Photopia, Lost Pig (IFDB freeware) with `SOURCES.md` (titles, serials, licenses, sizes); 807 KB plain; `czech.z5` in `test/board/zcode/`; `rom_subdirs` gets `zcode`, boot.t's `/sys` count 15; done 2026-12-19.
- [x] 14.28b Frotz 2.55's core vendored in `programs/lib/frotz/` (`common/`, `blorb/`, our `defs.h`/`hash.h`, `README.ace`) and upstream's dumb front end as `/sys/sh/dfrotz` (`programs/sh/dfrotz/`); 82 KB, so a copy per program, no library; `atof` added to the SDK; `dfrotz.t` (czech.z5 in `programs/tests/`: 406 passed, 0 failed), `doc/user/apps/shell/dfrotz.md`; done 2026-12-19.
- [x] 14.28c Z-machine screen widget `zscreen` (`programs/wm/frotz/`): the host-tested text model `zscreen_text` (paragraphs that rewrap, 2000-line history, clear mark, input tail, upper grid) and the widget `zscreen` (styles, palette colors, scrollbar, wheel, PgUp/PgDn), with a demo `frotz` window (`test/board/frotz.t`); done 2026-12-19.
- [x] 14.28d OS layer: `frotz STORY` plays in the window (`programs/wm/frotz/`: `zui.c` the window, menus and dialogs, `zos_screen.c`/`zos_input.c`/`zos_misc.c` Frotz's `os_*`, `zmap.c` host-tested keys, colors, input line with history and save paths); the core's `main` is renamed and two weak hooks in `common/screen.c` (`ace_soft_wrap`, `ace_split_window`) let the widget rewrap the text and size the upper window; `doc/user/apps/gui/frotz.md`; done 2026-12-19.
- [x] 14.28e `frotz` with no story (or `frotz DIR`) shows a list of the stories (`zui_pick_list`, titles from the folder's `zcode.txt` parsed by `zcode_index.c`, read by `zpick.c`; host test `test_zcode_index`); `programs/zcode/zcode.txt`; Start menu `[Emulators]` Frotz; Files opens `.z1`-`.z8`, `.zblorb`, `.zlb` in frotz (`OPEN_FROTZ` in `open_util`); docs `frotz.md`, `files.md`, `util.md`; done 2026-12-19.
- [x] 14.28f Selection, copy and paste in the Frotz window: model in `zscreen_text` (`zt_hit`, `zt_word`, `zt_sel_*`, host-tested), mouse and highlight in `zscreen.c` (`zs_copy`), Edit menu (Copy Ctrl+C, Paste Ctrl+V) in `zui.c`; done 2026-12-19.
- [x] 18.9.1 Frotz shows a cursor: the model keeps a `reading` flag (`zt_set_tail` "" = empty line, NULL = none), so the empty prompt has a caret (it was the missing case); `zscreen` draws a blinking 2 px underline (500 ms) while focused, `os_read_key` with `cursor` shows it too; done 2026-12-20.
- [x] 18.9.2 Frotz stops flickering: `zt_line_sig` (model) hashes what a lower row shows (spans, selection, caret); `zscreen` `refresh_rows` repaints only the rows whose hash changed, a whole repaint only when the view moves or the layout changes; done 2026-12-20.
- [x] 18.9.3 Frotz's View > Theme... no longer reboots the computer: the dialog's preview overflowed frotz's 8 KB stack (9.8 KB peak), so `program_stack_size_frotz` is 16 KB in `kernel/main/rom.cmake`; notepad (4.8 KB) and term (5.8 KB) measured fine; done 2026-12-21.
- [x] 18.10.1 CHIP-8 key help: F1 pauses and draws the pad with the PC key of each cell (`ch8k_help_row` in `chip8_keys.c`, from the key table) and the program's keys; any key closes it and resumes; the status line shows `F1 keys`; done 2026-12-20.
- [x] 18.10.2 CHIP-8 display steadier: the window was already double-buffered; `ch8s_persist` (`chip8_screen.c`) shows a pixel lit now or in the previous frame (one frame of persistence), host-tested; the border is cleared in both buffers (first two frames), which also removes the ROM list flashing behind a game (18.10.3, still open for Andre's hand check); done 2026-12-20.
- [x] 18.10.3 CHIP-8: the ROM list no longer flashes behind a game: the game area and the help are drawn into both buffers of the double-buffered window (`clear_todo`/`help_todo` in `chip8.c`; 18.10.2 cleared only one); done 2026-12-20.
- [x] 18.8.3 Backspace in MBASIC: `cpm` maps the terminal's DEL (0x7F) to ^H (0x08) in `_kbhit`/`_getch` (`abstraction_ace.h` `_key`); board test `test_backspace_erases_in_mbasic`; done 2026-12-20.

### 18. Later bugs

- [x] 18.18.1 Double-clicking a file in the file manager reset the board: `posix_spawn` loads the program and its libraries on the caller's stack and overflowed `files`' 8 KB under the UI callback ("A stack overflow in task files"); `files`, `ide` and `settings` get 16 KB stacks (`kernel/main/rom.cmake`); `getting-started-sdk.md` "The stack"; done 2026-12-21.
- [x] 18.11.3a `ui_view_set_link_check` (`sdk/ui/view/ui_view.c`: links the program won't follow drawn in the text theme's new `link_off` color, `UI_COLOR_TEXT_DISABLED` without a theme), key `link_off` in `ui_texttheme.c` and the built-in themes, "Inactive link" row and preview sample in View > Theme...; host tests in `test_ui_view.c`, `test_ui_theme.c`; done 2026-12-21.
- [x] 18.11.3b `wiki` marks the links it won't follow (`WIKI_LINK_SKIP`: red links, non-file namespaces) inactive with `ui_view_set_link_check` (`link_active` in `programs/wm/wiki/wiki.c`); done 2026-12-21.
- [x] 18.11.3 Links the Wikipedia app won't follow are drawn in another color (a, b above); done 2026-12-21.
- [x] 18.16.5a `ui_view_load_html`/`ui_view_load_markdown` and the event `UI_LOADED`: the page is parsed and laid out on a worker thread (`sdk/ui/view/view_worker.[ch]`, `ui__view_lay_out`); host tests in `test_ui_view.c`, `uitest loadbench` (500 KB: 2.4 s with `set_html`; with the worker the main loop stalls at most 80 ms); `ui-view.md`; done 2026-12-20.
- [x] 18.16.5b The view's relayouts (picture arrived, resize, font, theme) on the worker thread for pages of 32 KB text or more (`view_worker.[ch]`, `relayout_async` in `ui_view.c`); host tests in `test_ui_view.c`; `ui-view.md`; done 2026-12-20.
- [x] 18.16.5c mail, wiki and web show HTML pages with `ui_view_load_html`; scroll, anchor, title, contents pane and the timing lines wait for `UI_LOADED` (`on_loaded` in `programs/wm/{mail,wiki,web}/*.c`); new stderr line `mail: view K KB html in N ms`; board mail.t, wiki.t, web.t pass; done 2026-12-21.
- [x] 18.16.6 `ui_view_set_image_data` (`sdk/ui/ui_view.h`, `view_worker.[ch]`, `ui_view.c`): the view converts a picture on its worker thread; mail and `ui_view_images_from_files` use it (`img_convert` took 0.5-0.6 s a 300x200 picture on the UI thread, measured with `imgsmoke -c`); host test `test_image_data`, board mail, mdview, help pass; done 2026-12-21.
- [x] 18.16.7a `UI_IMAGE_DONE` (`sdk/ui/ui.h`, `ui_view.h` `ui_view_image_done`, `ui_view.c` `image_loaded`, `view_worker.[ch]`): the view hands back the converted FVB, its size or the error for each `ui_view_set_image_data`; host test `test_image_data` extended; no board run (host-only change); done 2026-12-21.
- [x] 18.16.7b wiki (`wiki.c` `got_image`, `on_image_done`) and web (`web_img.c` `show`, `web_img_done`) convert pictures on the view's worker with `ui_view_set_image_data`; caches and web's counts come from `UI_IMAGE_DONE`; board wiki, web pass; done 2026-12-21.
- [x] 18.16.7c rss, news (`on_imsg`, `on_image_done`; `rss_images_done(converting)` + `rss_images_converted`), gopherwin and gemini (`on_image`, `on_image_done`) convert pictures on the view's worker; host `test_rss_images` extended; board rss, news, gopherwin, geminiwin pass (150); done 2026-12-21.
- [x] 18.16.7 Convert pictures off the UI thread in wiki, web, rss, news, gopherwin and gemini with `ui_view_set_image_data` (a, b, c above); done 2026-12-21.
- [x] 18.16.5 The mail app hung, then closed (the WM took it as hung while a big HTML message was laid out): pages are laid out on a worker thread (18.16.5a-c). This and 18.11.1 (Wikipedia hang) are checked by hand after 18.16.5c: a big newsletter in mail, wiki "Brazil"/"World War II", web en.m.wikipedia.org/wiki/Brazil, moving the window during the load; done 2026-12-21.
- [x] 18.4.1 XM open is about 5x faster: `xm_count_frames` (`sdk/xm/libxm_play.c`) steps the song without mixing for `measure()` in `xmfile.c`; single-precision `xm_exp2f`/`xm_sqrtf` in `xm_config.h`; `-O2` for libaudio and `xmsmoke` (`kernel/main/rom.cmake`); linear interpolation stays on; done 2026-12-20.
- [x] 18.1.1 Calculator Programmer mode: the key grid fills the height of the Base group (`add_buttons` in `programs/wm/calc/calc.c` splits the grid height over the rows); done 2026-12-20.
- [x] 18.16.3 The mail reading pane shows *Loading...* while a message loads (`show_message` in `programs/wm/mail/mail.c`; only when the job was queued); done 2026-12-20.
- [x] 18.16.4 New message showed no To, Cc or Subject fields: `layout()` in `programs/wm/mail/mail_compose.c` moved them with height 0 (a move makes the size explicit); they now get `FIELD_H`; done 2026-12-20.
- [x] 18.16.1 Mail showed Andre's name and address: not a bug (closed 2026-12-20). The firmware holds no personal data; the values are `mail.name` and `mail.user` in `/sd/etc/system.conf`, saved by the Options dialog (`config` shows where each setting comes from).
- [x] 18.3.1a `uname()` in the ABI (`proc_uname` in `kernel/proc/proc_netdb.c`, `sdk/include/sys/utsname.h`; git hash from `main/build_time.cmake` into `kshell_git_hash`) and sbase `uname` in `sbase_tools`; docs `doc/developer/posix/utsname.md`; done 2026-12-20.
- [x] 18.3.1b About Ace of Clubs shows `Version <release> (<hash> <date>)` from `uname()` (`about()` in `programs/wm/wm/wm_start.c`) and no longer credits the card art in the text (the picture stays); `wm.md` updated; done 2026-12-20. (18.3.1 done.)
- [x] 18.6.2 `sh` fd redirections: `N>`, `N>>`, `N<`, `N>&M`, `N<&M` for fds 0-2, up to 8 per command, applied left to right (`sh_redir_t` in `programs/sh/sh/sh.h`, lexer in `sh_parse.c`, fd table and temporaries for the kernel's composing dup2 in `sh.c`); host tests in `test_sh.c`, board checks in `sh.t`; `doc/user/apps/shell/sh.md`; done 2026-12-20.
- [x] 18.6.1 Commands `ps` (new, `programs/sh/ps/`, columns PID PPID STATE THR MEM NAME over `ace_proc_list`; host test `test_ps`) and `kill` (sbase's, added to `sbase_tools`); board checks in `sbase.t`; pages `ps.md`, `kill.md`; done 2026-12-20.
- [x] 18.2.3 Files sorts by column on a header click (the arrow shows column and direction; folders stay first): `fs_sort` in `programs/wm/files/files_sort.[ch]`, `fv_sort`, header handler in `files.c`; done 2026-12-20.
- [x] 18.2.3a `ui_list` header clicks: event `UI_LIST_HEADER` (column index), pressed header cell, `ui_list_set_sort` and the sort arrow in `sdk/ui/ui_list.c`; `uidemo`'s "Sortable list" window; done 2026-12-20.
- [x] 18.2.2 Files: the Size and Modified column widths come from the font (`ui_text_width` of the widest text plus the cell padding) in `programs/wm/files/files.c`, so the whole date shows in any font; done 2026-12-20.
- [x] 18.2.1 Files and ftpwin: icons per file type (text, binary, image, document, audio, story, ROM, program; placeholders in `art/ui/sheet.png`), `ui_fileicon_type` and `ui_file_kind_of` (by `open_with`) in `sdk/ui/ui_fileicons.[ch]`; done 2026-12-20.
- [x] 18.17.1 Full screen hides the mouse pointer by default (`pointer_hidden` starts true in `sdk/game/game_backend_card.c`; `game_close` restores the default); `game_pointer(true)` shows it, Solitaire asks; `doc/game/` updated; done 2026-12-20.
- [x] 18.5.1 A second click on a window's close box (or the bar's close button) at least 1 s after the first, with no new window opened since, kills the program (`win_force_close` in `wm_states.c`, host-tested; `win_close_asked` in `wm_windows.c`); `wm.md` updated; the battery cannot click the frame, so hand check only; done 2026-12-20.
- [x] 18.5.3 A client the WM drops as hung is now ended: SIGTERM at once, SIGKILL 2 s later if still there (`drop`/`end_hung` in `wm_clients.c`); `wmtest hang` checks the exit code 143; `wm-protocol.md` updated; done 2026-12-20.

- [x] 18.5.2a Font smoke test: three FVF fonts (misc-fixed 6x10, Terminus 6x12 and 10x20, 191 characters each) converted with the card project's `fvf-convert` into `programs/fonts/` (`/sys/fonts`, `fonts` in `rom_subdirs`, README with the recipe, Terminus OFL), and `programs/tests/fontsmoke`; on the board all three upload (slots 8-10, 1.5-4.8 KB each) and draw, accents included; done 2026-12-20.
- [x] 18.5.2b Font names in the widget library: `sdk/ui/ui_font.[ch]` (`ui_font_load`, `ui_font_cell`, `ui_font_display_name`, `ui_font_list`; FVF files uploaded to card slots 8-15, kept and uploaded again on `UI_LOST`), `ui_widget_set_font` and the text metrics take loaded slots, backend `uib_font_alloc/free`, Lua `font` accepts a path; host tests `test_ui_font`, `objects.lua`; `doc/developer/gui/ui-font.md`; done 2026-12-20.
- [x] 18.5.2c The font dialog works on names (`ui_font_dialog(owner, title, const char *initial, ...)`, `ui_font_dialog_font` returns the name, `ui_font_dialog_run(..., char *font, size)`): the list of `ui_font_list`, a preview in the selected font, Browse... (file dialog on `*.fvf`), an unknown initial name as the first row; notepad, frotz, term (`ts_config.font` is a name), IDE (`ide_conf.font`), uidemo and uitest moved to names, config keys keep numbers or take a path; host tests, docs; 18.5.2 done; done 2026-12-20.
- [x] 18.13.1 The RSS reader's Today feed: first row of the feeds list, today's articles of every loaded feed (local day) newest first with the feed name as prefix, loads the missing feeds one at a time on selection, Refresh refreshes all; `rss_today_items` in `programs/wm/rss/rss_page.c` (host test), `rss.c` (`select_today`, `show_today`, `cur_item`); board `rss.t` passes; done 2026-12-20.
- [x] 18.13.2 The RSS Date column shows the time: `rss_date_text` in `programs/wm/rss/rss_page.c` (hour today, `Dec 19 14:05` this year, full date older), column width from `ui_text_width`; host test in `test_rss_page`; done 2026-12-20.
- [x] 18.13.3 Remove the "Today" row from the RSS reader: the 18.13.1 code reverted in `programs/wm/rss/rss.c`, `rss_page.[ch]` and `test_rss_page.c` (feed i is row i again; `rss_today_items` gone); the date format stays; docs back to the feed list; board `rss.t` passes; done 2026-12-21.
- [x] 18.15.1 News: `start_job` (`programs/wm/news/news.c`) saves `errno` before `free`/`fprintf` clobber it, and `news_job_start` sets ENOMEM when `calloc` fails (the allocator may leave errno 0, the "Success" text); the underlying cause was not reproduced (no click driving), the message now names it; done 2026-12-20.
- [x] 18.12.1 Web: a picture the view asks for after the first layout (the page scrolled) was queued but never fetched, since only `web_img_settled` and a finished job started fetching; `web_img_request` now starts it (`programs/wm/web/web_img.c`). Reproduced on the board: only the three header logos (SVG, undecodable) were requested. The scroll path itself is a hand check (COVERAGE); done 2026-12-20.
- [x] 18.12.2 HTML entities without `;` (`&nbsp`, `&copy2026`, `&amp`): `parse_ref` in `sdk/ui/view/html_tok.c` falls back to the longest legacy name (Latin-1, `amp lt gt quot`, `AMP LT GT QUOT COPY REG`, table `legacy_named`); `ui__html_decode_entities` takes `in_attr` (no match before a letter, digit or `=`); host tests in `test_ui_html_tok.c`; `ui-view.md` updated; done 2026-12-21.
- [x] 18.8.1 CP/M drives by kind: A: tools and Hi-Tech C, B: MBASIC/Turbo/M80/L80, C: WS/DBASE/SC2, D: games (ROM, `disk/<X>/0`, packed by `rom.cmake`), E: `/sd/cpm/E` start drive (old B: renamed once), F:-P: SD folders that exist (`programs/sh/cpm/cpm.c`); command search A:-D: in `_ccp_search` and `_ace_open` retry on the program's drive (`runcpm/README.ace`); board `test_cpm.py` 12 passed; `doc/user/apps/shell/cpm.md`; done 2026-12-20.
- [x] 18.8.2b ZCPR3 smoke: boots and runs, but searches only the current drive and drops the 18.8.1 drive search and E: start; closed, the internal CCP stays (`modules/apps/cpm.md` "Keep the internal CCP (18.8.2b)"); 2026-12-20.
- [x] 18.8.2a NSWEEP 2.07 on A:, F83 Forth 2.1.0 (with its blocks) on B:, Ladder (Turbo Pascal 1.33TP), CatChum and Sargon Chess on D: (`programs/sh/cpm/disk/<X>/0/`, credits in `disk/SOURCES.md`, `A:README.TXT` and `doc/user/apps/shell/cpm.md` updated); VDE split to 18.8.2c; board `test_cpm.py` 18 passed; done 2026-12-21.
- [x] 18.8.4 A `README.TXT` on drive A: (`programs/sh/cpm/disk/A/0/`, CRLF, Ctrl-Z end, 18 lines so it fits one screen under `TYPE`): what each drive holds, E: as yours, how to change drive and leave, a pointer to Help > cpm; board test `test_readme_on_a_is_the_guide` in `test_cpm.py` (13 passed); `doc/user/apps/shell/cpm.md` and `disk/SOURCES.md` updated; done 2026-12-21.
- [x] 18.8.5 Sargon Chess draws right under `cpm`: bytes 0x80-0xFF shown as code page 437 (`mask8bit = 0xff`, `cp437_high` in `abstraction_ace.h`) and a LF with no CR before it written as `ESC D`, since the tty turns `\n` into CR LF; `test_cpm.py`, `doc/user/apps/shell/cpm.md`; done 2026-12-22.
- [x] 18.8.6 `cpm -m MHZ` (1-20, a real Z80's speed; `cpm.c`, wall-clock `millis()` in `abstraction_ace.h`) and Start menu `CP/M (slow)` (`-m 4`); done 2026-12-22.
- [x] 18.7.1a The text theme store: `sdk/ui/ui_theme.h` + `ui_texttheme.c` (`ui_text_theme`, parse/format, list/load/save/delete over `/sys/etc/textthemes` and `/sd/etc/textthemes`, `ui_theme_for`/`ui_theme_set_for` on `<prog>.text_theme`), built-in light, dark, sepia, green in `programs/etc/textthemes/`, host test `test_ui_theme`, docs `ui-theme.md` and `text-themes.md`; done 2026-12-20.
- [x] 18.7.1b The widgets take a text theme: `ui_view_set_theme` (colors per style in `view/view_theme.c`, margin and spacing through `ui__view_layout_ex`, headings marked `UI_VIEW_HEAD`), `ui_area_set_theme`, `ui_term_set_theme` (selection colors, font, margin as inset, spacing in the row, bold color), `ui__theme_font`; host tests `test_ui_view_theme` and theme cases in `test_ui_area`, `test_ui_term`, docs in `ui-view.md`, `ui-widgets.md`, `ui-term.md`; done 2026-12-20.
- [x] 18.7.1c The shared theme dialog: `ui_theme_dialog_run` (`ui_view.h`; `sdk/ui/view/view_themedlg.[ch]`: list with built-in marks, live preview, Edit..., Save as..., Delete, OK, Cancel) and its editor `view_themeedit.c` (a color drop-down per key, font through the font dialog, margin, spacing), `ui_theme_is_yours`; host test `test_ui_themedlg`, board `uitest` shows the dialog, docs in `ui-theme.md` and `text-themes.md`; done 2026-12-20.
- [x] 18.7.1d The view programs take a text theme: notepad (`ui_area`; Format > Font... and `notepad.font` gone, now uses `uiview`), mdview, Help, web, gopherwin, gemini, wiki, rss, news, mail (`ui_view`) read `<prog>.text_theme` at start (default light) and have View > Theme... (`ui_theme_dialog_run`); board test in `mdview.t` with `mdview.text_theme dark`, docs of each program page, `configuration.md`, `text-themes.md`; done 2026-12-20.
- [x] 18.7.1e term and frotz take a text theme: `term` keys it by the command it runs (`ts_theme_key`: `term`, `cpm`; default dark), View > Theme..., Settings keeps cursor and scrollback only (`term.fg/bg/font/inset_*` gone, margin replaces the insets); Frotz's `zs_set_theme` (colors, selection, font, margin, spacing, bold/italic colors on default-colored text; a story's own colors win), `frotz.font` gone; both link `uiview`; host tests `test_term_settings`, `test_term_settings_ui`, board check in `term.t`, docs `term.md`, `frotz.md`, `cpm.md`, `configuration.md`, `text-themes.md`; done 2026-12-20.
- [x] 18.7.2 sh's line editor collects each key's output in `sh_edit_t.obuf` and sends it in one write (`programs/sh/sh/sh_edit.c`, `flush` in `sh_edit_key`/`sh_edit_begin`), so Backspace no longer flickers in the terminal; host tests `test_one_write_per_key`, `test_long_line_comes_out_whole`; done 2026-12-21.
- [x] 18.14.1 Weather hung after any answer (a place search, a forecast): `http_fetch_next` drains the fetcher's doorbell pipe until a read fails, and the kernel's pipes ignored `O_NONBLOCK`, so the last read blocked the UI thread forever. Pipe ends now keep their own `O_NONBLOCK` (`kernel/file/file_pipe.c`: `-EAGAIN`, or the part of a long write that fits; `F_GETFL` gives `O_RDONLY`/`O_WRONLY`); `pipetest` checks it, `weather.t` checks the window still reads events after its answer and restores `HOME`; done 2026-12-20.
- [x] 18.11.1 Wikipedia hung on opening an article, then closed: the same cause as 18.14.1 (`http_fetch_next` blocked on the fetcher's empty pipe; the WM then dropped the hung client), fixed by 01704a24 (pipes honor `O_NONBLOCK`); confirmed by Andre on the board; done 2026-12-20.
- [x] 18.11.2 `wiki` big articles: a body cut at 4 MB or a cJSON out-of-memory (`wiki_read_parse` -3) reloads the article once by sections, with a status line; "not JSON" errors give the byte offset (`programs/wm/wiki/`); done 2026-12-21.
- [x] 18.16.2 Options > Test connection fails although the app connects: `do_test` (`programs/wm/mail/mail_net.c`) drops the main IMAP connection first (one connection at a time), and logs a failure to stderr (`mail: test: host: why`); `doc/user/apps/gui/mail.md` says so; not reproduced (no account), so a hand check with a real account remains; done 2026-12-20.
- [x] 18.3.2 Terminal is the first entry of the Start menu, above a separator (`programs/etc/start.menu`; removed from `[Programming]`); `wm.md` and `term.md` updated; `wm.t` passes on the board, the menu itself is a hand check; done 2026-12-21.
- [x] 18.16.8 Mail and Usenet no longer show a stray `\` after the last header line: the line break goes between header lines (`body.c`, `article.c`); done 2026-12-21.
- [x] 18.16.9 Mail stuck on "Loading..." (UID 0): not reproduced in 20 tries; a BODY job for UID 0 now fails with a stderr line and the pane shows the error (`mail_net.c`, `mail.c`); done 2026-12-22.
- [x] 18.16 Mail bugs; done 2026-12-22.
- [x] 18.19.1 A new window that would run off the screen is moved to fit (`wm_fit` in `wm_states.c`, used by `win_configured`); `ftpwin` and `frotz` limit their size to the screen; done 2026-12-21.
- [x] 18.19 Window manager bugs; done 2026-12-21.
- [x] 18.20.1 `i2c scan` no longer lists phantom devices: `ace_i2c_scan` probes each address up to 5 times and lists it on 3 answers (`proc_ace_i2c.c`); 40 of 40 scans show only 0x68; done 2026-12-21.
- [x] 18.20 I2C bugs; done 2026-12-21.
- [x] 18.20.2 programs read the DS1307 and write its RAM 0x08-0x3F (`proc/proc_i2c_policy.[ch]`, `proc_ace_i2c.c`, `i2c.t`); done 2026-12-22.
