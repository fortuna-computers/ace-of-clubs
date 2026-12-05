# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`doc/STATUS.md` says which milestone is current. Each task has a checkbox (`[x]` done or dropped); task numbers never change and tasks are never removed (one exception: the 2026-12-05 reorganization, see DECISIONS). When every task in a section is done, the whole section moves to `doc/DONE.md`.

Suggested path: `1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9`. 10 and 11 fit anywhere (11 waits for the audio kit); 13 follows 3.
kshell is frozen (DECISIONS 2026-12-05): bug fixes and only the small hooks other tasks need; anything that would grow it goes to the shell (3).
Track B (hardware) runs in parallel; B1 must settle before 9.0 takes the VSync pin.
Decisions that need a full interview when reached: **5** (how Lua C modules link) and **9.0c** (GUI IPC).

## Track A: software

### 1. Housekeeping
1. [x] Check `gpu` on the board: loopback jumper GPIO 11→13 with BUSY (18) to GND (`gpu send` returns what it sent), then the real card (`gpu send f3 2a ff ff` → `2A` back; `gpu demo`).
2. [x] Report upstream: the elf_loader `.text` rounding bug and the GNU ld 2.45 `.eh_frame` crash (`doc/modules/kernel/loader.md`). Dropped: kept as permanent workarounds (DECISIONS 2026-12-05).
3. [x] Review `doc/OPEN_QUESTIONS.md` (TTY input choices, kshell choices).
4. [x] kshell: more inspection commands (heap, tasks); Ctrl-C to stop its own long output (`ram`, `cat`).
5. [ ] Possible: Espressif QEMU to run the firmware without the board (needs OK for a new tool). First half of 14.4.
6. [ ] exFAT: turn on `FF_FS_EXFAT` (64-bit sector numbers) so cards of 64 GB and up, formatted by a PC, can be read.

### 2. Process environment
What the shell (3) needs from the kernel.
1. [ ] TTY: end of file (Ctrl-D) in canonical mode; today no program can see end of input (Lua's REPL is left with `os.exit()`).
2. [ ] Per-process current directory, so programs take relative paths (`lua t.lua`, Lua's `./?.lua`). kshell only passes its current directory to the programs it starts; no new kshell commands.
3. [ ] Per-process fd table, with `open`/`read`/`write`/`close` exported to programs.
4. [ ] Pipes (first piece of IPC; the shell's `|` needs them).
5. [ ] `stat`, `opendir`/`readdir`, `errno` exported to programs.

### 3. Shell → needs 2
1. [ ] Environment variables (`getenv`); PATH needs them.
2. [ ] Userland shell: quoted arguments (`lua -e "print(1)"`), PATH search (programs in `/rom` from any directory), `|`, `<`/`>`, `&`, exit codes.
3. [ ] coreutils subset: `ls cat cp mv rm mkdir echo head tail wc grep sort hexdump`...
4. [ ] Text editor (nano-sized, terminal). Seed of the IDE (9.4).
5. [ ] binutils, small: `readelf`/`nm`/`size`/`strings` (most of it is useful only with the C compiler, 14.2).
6. [ ] Move kshell's file commands to coreutils; kshell goes back to being a monitor.
7. [ ] `init` replaces kshell as process 1 (kshell runs as process 1 today only so it can wait for its children).
8. [ ] Boot runs the shell on the terminal instead of kshell; kshell stays reachable for emergencies (when the shell exits, or a key; settle when reached).

### 4. Stable OS API v1 → needs 2, 3
1. [ ] Review `symbols.txt` together (a separate discussion; also the program build flags, `<ace.h>`, the libc calls with nothing behind them and `clock()`, see OPEN_QUESTIONS), then write it down as a documented, versioned ABI (`doc/modules/kernel/syscalls.md`).
2. [ ] Program SDK: headers plus a build snippet to compile a program outside the firmware tree.

### 5. Lua C modules → needs 4
1. [ ] A C module must link against symbols in the Lua process (`lua_pushnumber`...), not only the kernel: the shared-libraries question in `loader.md`, plus the Xtensa literal-pool problem. Major decision. Cheap alternative: the module receives a function table from Lua instead of linking by name.
2. [ ] Later: Lua bindings for gpu, audio, i2c (→ needs 9.0, 10, 11).

### 6. Processes, part 2 → needs 2
1. [ ] Crash isolation: a program that faults (bad pointer, illegal instruction) is killed, not the whole chip.
2. [ ] Threads.

### 7. Config storage → needed by 8 and 9.5
- [ ] One place for settings (Wi-Fi credentials, timezone, boot-to-GUI): NVS (needs a partition; the firmware takes all 16 MB today) or files like `/sd/etc/...`. Infrastructure decision.

### 8. Networking → needs 2.3 (sockets as fds), 7
1. [ ] Wi-Fi driver, DHCP, DNS.
2. [ ] Wi-Fi config app (terminal first; GUI version in 9.3).
3. [ ] NTP to correct the DS1307's drift.
4. [ ] netutils: `ping`, `traceroute`, `ifconfig`, `nslookup`.
5. [ ] curl-like `fetch`.
6. [ ] Remote access: telnet server and/or file transfer over HTTP. Also solves the bench problem (UART0 wired either to the graphics card or to the Pi/USB bridge).

### 9. GUI → needs 9.0
0. [ ] Prerequisites:
   1. [ ] Graphics card protocol module on top of `gpu` (info query, events, drawing commands, raw framebuffer blit); VSync pin.
   2. [ ] Keyboard/mouse input reaching the ESP32 as events (key down/up), and where it physically enters.
   3. [ ] Client ↔ window-manager IPC (more than pipes: message queues or shared memory).
1. [ ] Window manager.
2. [ ] GUI terminal (xterm-like).
3. [ ] Useful apps: file manager, settings, clock, Wi-Fi config.
4. [ ] Programming IDE (from the 3.4 editor; Lua first, C later).
5. [ ] Boot into the GUI by default; a physical button enters kshell (idea: the DevKit's BOOT button, GPIO 0, costs no pin).

### 10. I2C API (anytime after 2)
- [ ] The DS1307 already shares the bus (GPIO 8/9): programs need a shared, locked bus.
- [ ] Maybe broader "external I/O": GPIO + I2C (+ SPI?) on an expansion header.

### 11. Audio (when the kit arrives)
1. [ ] Wire the Lonely Binary I2S kit (wiring in DECISIONS.md and `doc/modules/kernel/drivers.md`); check the amp's L/R pad.
2. [ ] I2S driver, speaker on/off.
3. [ ] Audio API for programs (a device fd if 2.3 exists).
4. [ ] `play file.wav`; then a small synth/tracker demo.

### 12. Project webpage
- [ ] A placeholder anytime; the real page after 9.2, when there are screenshots.

### 13. kshell rewrite → needs 3.6, 3.7, 3.8
1. [ ] Rewrite kshell as a low-level monitor for debugging and emergencies only: memory, tasks, heap, processes, mount/eject. It depends on as little as possible (ideally only the TTY), so it works when the shell or GUI is broken; 9.5's button enters it.

### 14. Far future
1. [ ] GUI polish: proportional fonts.
2. [ ] C compiler (+ the rest of binutils).
3. [ ] Simple browser → needs 8.5, 9.
4. [ ] Ace of Clubs emulator on the PC → needs 4 and a stable 9.0.1. Two halves: the ESP32 side (Espressif QEMU, could come early, see 1.5) and the graphics card side (an SDL program speaking our GPU protocol).
5. [ ] Parallel (or QSPI) link to the graphics card. Not in this board's version (no pins: only 1, 38, 39, 47 are free); for a future board.
6. [ ] Port DOOM (doomgeneric; WAD on the SD card) → needs 4.2, 9.0.1 (framebuffer blit), 9.0.2 (key events), 11 (optional), and a faster link (a 64 KB frame takes ~0.4 s at today's 1.2 MHz SPI).
7. [ ] Firmware update from the SD card or the network (needs two app partitions).
8. [ ] Games and demos showing graphics + audio.
9. [ ] Shared libraries for programs (`loader.md`, open questions).

## Track B: hardware (Andre)
1. [ ] Freeze the pin budget: VSync, kshell button, I2C/GPIO expansion header. Free today: GPIO 1, 38, 39, 47.
2. [ ] Schematic → needs B1.
