# 12.2b-12.2i Documentation pages

Shared plan for the eight page-writing tasks. Each task develops **only its own section**
below (one commit each); the **last one to be developed deletes this file**. Needs 12.2a
(the tree and `make examples-test`).

## Decisions
DECISIONS "Documentation standard (12.2)". The rules, templates and topic list are in
`.claude/DOCUMENTATION.md`: read it whole before writing.

## Method (every task)
1. Read `.claude/DOCUMENTATION.md`, then the sources listed in your section. The old
   documentation was deleted on purpose; read it with `git show 3ff2db9:doc/<file>`
   (`FEATURES.md`, `programming.md`, `kernel.md`, `kernel-api.md`, `lua-modules.md`,
   `wm.md`). It may be stale: **the code is the truth**. Check every signature, constant,
   option and limit against the headers and sources before writing it.
2. Read headers and the relevant parts of sources (usage strings, option parsing), not
   whole implementations. Use the module files' Code maps to find things.
3. Write the pages of your section, with unique file names (DOCUMENTATION.md "Tree").
   In the folder `README.md`s, turn your "(to be written)" items into links, and add the
   leaf pages you create, in a sensible reading order.
4. Screenshots (12.2c, 12.2f): with the board in the WM session, open the program and
   run `kernel/tools/screenshot.py -w doc/.../img/<name>.png` (holding `.claude/TEST.lock`
   while you use the board). It writes `<name>.png` and `<name>.fvb`; commit both and link
   the PNG with useful alt text. You can't see the monitor, so check the PNG by
   reading it back.
5. Examples: complete programs under "Example(s)" headings; anything partial is marked
   `c fragment` / `lua fragment`. Lua only where a binding exists.
6. Run `make examples-test` (from `kernel/`, after `source load-esp32.sh`) and fix your
   examples until it passes. No other tests: doc-only changes need no board run.
7. **Don't change code.** A bug, a missing feature or a doc/code mismatch you can't
   settle from the code goes under `Open questions:` in the commit message.
8. Commit with `Decisions:` and `Open questions:` sections; update your task's annotation
   in `TASKS.md`. If you are the last of 12.2b-12.2i, delete this plan.

Size: about 10-25 pages per task. If a section turns out much bigger, write the most
used part, list the rest under `Open questions:` and stop.

## 12.2b User documentation
Pages in `doc/user/`: `overview.md` (the project, the hardware in a few lines, the GUI
and the shell, how they fit), `getting-started.md` (first boot, BOOT button, keyboard,
sh or the window manager, where things are), `files.md` (`/sys`, `/sd`, `/sd2`, the SD
card, mounting and ejecting), `configuration.md` (the `/etc` files: `system.conf`
sections and keys, `.shrc`, `start.menu`), `network.md` (Wi-Fi setup by `wifi` and by
`wificonf`, NTP, the network programs in one line each, linking to their pages),
`kshell.md` (what it is, when to use it, its commands), `oddities.md` (what differs
from other computers: no users or permissions, the ROM disk, 16 fds per process, two
TTYs, ...).
Sources: old `FEATURES.md`, `programming.md`; `programs/etc/`, `programs/init/`,
`kernel/config/`, `kernel/kshell/` and `modules/kernel/kshell.md`,
`modules/kernel/networking.md`, `modules/apps/wificonf.md`, `.claude/OPEN_QUESTIONS.md`
(limits users meet).

## 12.2c Applications
- `doc/user/apps/shell/`: one page per program of ours that runs in the shell (`sh`,
  `wifi`, `ntp`, `ping`, `nc`, `telnet`, `telnetd` (if built), `fetch`, `gopher`, `i2c`, `mq`, `config`,
  `host`, `halt` and `reboot` on one page, `init`). Shell program template.
- `doc/user/apps/posix/`: `sbase.md` (one table: tool, what it does, how it differs;
  sources `programs/sbase/README-ace`, `programs/sbase-port/`), `vi.md` (neatvi as
  built, the arrow-key note), `lua.md` (running Lua, `require`, where modules are).
- `doc/user/apps/gui/`: `wm.md` (the desktop: menu bar, Start menu, window states,
  Alt+Tab, the theme), `term.md`, `wificonf.md`, and `screenshot.md` if 12.3b didn't
  write it. GUI template, with screenshots.
Sources: each program's source (usage, options), `modules/apps/shell.md`, `coreutils.md`, `vi.md`, old `wm.md` "Running it", "The theme"
and "How it behaves", `modules/apps/gui.md`, `modules/apps/*.md`.

## 12.2d Developer start and POSIX headers
- `doc/developer/getting-started-sdk.md`: the toolchain, building with make and CMake,
  stack size, copying to `/sd` and running, a first program. Source: `sdk/README.md`,
  old `programming.md` "What a program is" to "Time". Then **shrink `sdk/README.md`** to a
  short pointer to this page and to `doc/developer/` (single source of truth).
- `doc/developer/posix/`: one page per standard C / POSIX header a program can use
  (`stdio.md`, `stdlib.md`, `string.md`, `unistd.md`, `fcntl.md`, `sys-stat.md`,
  `dirent.md`, `time.md`, `poll.md`, `termios.md`, `pty.md`, `threads.md`, `mqueue.md`,
  `dlfcn.md`, `socket.md`, `netdb.md`, ...). Each lists what is supported (from
  `sdk/symbols.txt`, grouped by header) and what is not, and gives a section only to
  functions that behave differently. Header template.
Sources: `sdk/symbols.txt`, `sdk/include/` (non-`ace` headers), old `programming.md`
"Where Ace of Clubs differs" and "Standard C functions available", `OPEN_QUESTIONS.md`.

## 12.2e Ace of Clubs headers and Lua
- `doc/developer/ace/`: one page per program header: `ace.md` (`ace.h`), `ace-config.md`,
  `ace-fs.md`, `ace-gpu.md`, `ace-i2c.md`, `ace-ntp.md`, `ace-path.md`, `ace-proc.md`,
  `ace-sd.md`, `ace-tls.md`, `ace-tty.md`, `ace-utf8.md`, `ace-wifi.md`. Every function
  gets a section (header template), with its Lua prototype where a binding exists.
- `doc/developer/lua/`: `lua-posix.md`, `lua-ace.md` (each function in one line, linking
  to its section in the header pages; functions with no C counterpart get their full
  section here), `lua-socket.md` and `lua-ssl.md` (luasocket and luasec as ported: what
  works and what differs).
Sources: `sdk/include/ace.h`, `sdk/include/ace/*.h`, old `lua-modules.md`,
`programs/lualib/`, `programs/luasocket-port/`, `programs/luassl/`, `modules/apps/interpreter.md`.

## 12.2f GUI development
`doc/developer/gui/`: `gui-overview.md` (WM, clients, the card; building a GUI program),
`wm-client.md` (`wm_client.h`: events, menus, popup menus, window states, modal windows,
clipboard), `ui.md` (`ui.h`: core, the run loop, callbacks, themes; split into a few pages
by widget group if one page passes ~400 lines), `widgets.md` (the visual index: each
widget with a screenshot from `uidemo` and a link to its section), `ui-term.md`
(`ui_term.h`). Examples: one small window, a dialog.
Sources: `sdk/wm/wm_client.h`, `sdk/ui/ui.h`, `sdk/ui/ui_term.h`, old `wm.md` "Building
a GUI program" and "The library", `modules/apps/ui.md` and `gui.md`,
`programs/tests/uidemo/`.

## 12.2g Examples
`doc/developer/examples/`: about 15 pages `ex-<topic>.md`, each one small complete
program in C and, where a binding exists, Lua, with a short explanation: list a
directory, read and write a file, spawn a program and wait, a pipe between two
programs, terminal raw mode (read a key), window size, I2C (read the RTC), a TCP client,
a TLS fetch, NTP time, threads, a message queue, a pseudo-terminal, dlopen a module, a
simple window, a window with a button and a text field. Link each from the README, and
from the matching header page's Notes where useful.

## 12.2h Internals 1
`doc/internals/`: `hardware.md` (DOCUMENTATION.md "Topics": ESP32-S3 N16R8, SD card,
DS1307, the graphics card link, UART/CH340 and USB ports, power, BOOT button; ASCII block
diagram; the schematic link; block by block explanation; pinout table),
`kernel-overview.md`, `boot.md`, `memory.md` (internal RAM and PSRAM, `mem` tracking,
`ace_malloc_fast`), `processes.md` (process model, the ELF loader, threads, signals,
crashes), `filesystems.md` (ROM disk, FAT on SD, the VFS layer, fds), `ipc.md` (pipes,
message queues, pseudo-terminals).
Sources: `schematic/README.md` and `schematic.pdf` (pins), `kernel/partitions.csv`,
`kernel/sdkconfig.defaults`, `kernel/main/main.c`, old `kernel.md`, `.claude/design.md`,
`modules/kernel/*.md` (Decisions sections hold the reasons).

## 12.2i Internals 2
- `doc/internals/drivers/`: one page per driver header (`drv-tty.md`, `drv-pty.md`,
  `drv-sd.md`, `drv-gpu.md`, `drv-ds1307.md`, `drv-i2c.md`), header template.
- `doc/internals/modules/`: one page per kernel header (`kernel-clock.md`,
  `kernel-config.md`, `kernel-file.md`, `kernel-fs.md`, `kernel-gfx.md`, `kernel-ipc.md`,
  `kernel-kshell.md`, `kernel-loader.md`, `kernel-mem.md`, `kernel-net.md` with
  `net_abi.h`, `kernel-proc.md`, `kernel-lib.md` for `path.h` and `utf8.h`).
- `graphics-card.md`: a brief overview (what the card does, the SPI link and its pins,
  terminal and graphics modes, who talks to it), then the link
  https://github.com/fortuna-computers/fortuna-graphics-card. Source: grep
  `~/prj/fortuna-graphics-card/doc/protocol.md`, don't read the repo.
- `networking.md` (lwIP, sockets as fds, TLS, NTP, policy), `build.md` (the Makefile
  wrapper, the single component, `rom.cmake` and `/sys`, the SDK recipe, `make test`).
- Last: check that every `README.md` item in `doc/` is a link (no "(to be written)" left
  from 12.2b-12.2i) and that every relative link resolves (a quick script, not
  committed).
Sources: `kernel/*.h`, `kernel/drivers/*.h`, old `kernel-api.md` and `kernel.md`,
`modules/kernel/*.md`, `kernel/Makefile`, `kernel/main/`.
