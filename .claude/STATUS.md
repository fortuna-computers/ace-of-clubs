# Status

Short on purpose: it is read at the start of every session. Finished roadmap
sections are in `.claude/DONE.md`; the details of each piece of work are in
its commit message and its module file (`.claude/modules/`). `doc/FEATURES.md`
lists features but is not kept up to date for now. Add only what the next
session needs.

## Where we are
- Firmware boots to `init` → `sh` on the UART terminal (graphics card's terminal on screen); kshell on demand (BOOT button or `kshell`): a monitor that freezes the computer while it runs. Programs are ELF files from `/sys` or `/sd`, one process each, with their own memory, fds, environment and current directory.
- Userland: `sh` (line editor, pipes, aliases, `.shrc`), ~40 sbase tools, `vi` (neatvi), Lua 5.5.1 with C modules (`require` of `.so` through the kernel's `dlopen`).
- Program SDK in `sdk/` (programs and Lua C modules, make and CMake).
- Source: kernel (ESP-IDF project; `make` here) in `kernel/`, `/sys`'s programs in `programs/`, Claude's notes in `.claude/`, human docs in `doc/` (DECISIONS 2026-12-06, Repository layout).
- Last done (2026-12-06/07), milestone 8 networking except SSH and the "maybe" tasks: Wi-Fi (8.1), sockets (8.8), `wifi`, `ping`, `nc`/`host`, LuaSocket, NTP (8.3), `telnet` (8.9), `fetch` (8.5), `gopher` (8.10), TLS and https (8.11), Lua `ssl` (8.17). Details: `modules/kernel/networking.md`, `clock.md` "NTP", DECISIONS "... as built" entries, `COVERAGE.md`. Before that: kshell rewrite (13.1), settings (7.1), I2C bus (10.1), poll/select (6.4), message queues (6.3), threads (6.2), crash isolation (6.1); finished sections are in `DONE.md`. Then the window manager (2026-12-07): 9.1.1 menu bar and theme, 9.1.2 Start menu, clock, Wi-Fi icon, `reboot`/`halt`, 9.1.3 minimize, maximize, Alt+Tab, Windows menu (`doc/wm.md`, `modules/apps/gui.md`, DECISIONS "... as built", OPEN_QUESTIONS "Window manager"). Task 16.1 done (faster development tasks: agents iterate with host tests and `kshell-drive.sh`, 2-3 board runs at most; PLAN.md plan size limit; a Code map in `modules/apps/gui.md`). Plans in `.claude/plans/`: 9.2.1 `ui-core.md` (widget library core; needs the card's clip command, prompt in `.claude/prompts/card-clip.md`), 9.2.2/9.2.3 `ui-label-button.md`, 9.2.4 `ui-check-radio.md`, 9.2.5 `ui-field.md` (in that order, after 9.2.1); 9.2.6/9.2.7 `ui-scroll-list.md`, 9.2.8 `ui-dropdown.md` (after 9.2.7), 9.2.9 `ui-popup-menu.md` (after 9.2.1; protocol change in the WM); 9.2.10 `ui-group-image-progress.md` (after 9.2.3); 9.2.11 `ui-area.md` (text area, after 9.2.6).
- Board battery (last full runs, 2026-12-07, with the echo-checked runner): 618-621 passed, 1-4 failed, 2-7 skipped; the failures are unrelated flakes (see below).

## Next
- Roadmap: `.claude/TASKS.md`. Open: 1.5, 1.6 (milestone 1); 3.5, 3.6, 3.10-3.12 (shell); 15.1/15.2 (libvterm, needed by 8.12 SSH and 9.3); 9.2.1-9.2.10 (planned) and the rest of 9.2; 9.3-9.8; 5.2 waits for 9.0/11; 10.2, 11, 14. Milestone 4 done (ABI v1 in `modules/kernel/syscalls.md`, still a draft: OPEN_QUESTIONS "ABI v1 freeze").
- Andre's call on hardware: the UART garbling below. Cheapest test: unplug the graphics card's TX from GPIO44 and rerun the battery.
- Ask Andre to try by hand: the window manager with `wmdemo` on the real card, mouse and keyboard (menus: press-drag-release, click-click, F10, shortcuts; Start menu, About, kshell, Quit GUI, Restart/Turn off; clock, Wi-Fi icon going red with `wifi off`; minimize/maximize boxes, Windows menu, Alt+Tab; `config set wm.font 2` + `wm reload`); the new network programs on the real keyboard and screen over Wi-Fi (`telnet` raw mode against telehack.com; the `gopher` browser on floodgap; `fetch` https; a real NTP sync, after `config set clock.utc_offset -03:00`; joining a real network, a wrong password, router off/on); `vi` (Esc and arrows over the UART, resize, long lines); the BOOT button (during `sh`, and while a program draws); kshell's `edit` on the real screen.

## Not checked on the board
- Needs a file copied to the card: a program run from `/sd`; a Lua module from `/sd/lib/lua/` (`make -C sdk/example`, copy `build/hellomod.so`).
- `ace_fs_format` from a program.
- Eject refused with files open, from kshell; non-ASCII file names (kshell; sh's completion); `date` set from kshell.
- sh editor: `VMIN`=0 reads, wide (wrapped) lines redraw wrongly.
- `mv` to another writable volume; big directories; `xargs -P`; a resize while `vi` runs.

## Seen, not fixed
- **Card stops sending window events** (~1 run in 4) after a window moved to exactly x = screen width (the WM now moves minimized windows further right); not looked into on the card's side: worth a card bug report. Title-bar double-click to maximize needs the card to report a click on a move zone (OPEN_QUESTIONS "Window manager").
- **UART input garbling** (OPEN_QUESTIONS "UART garbling and the shared GPIO44"): bytes reach the board with bits flipped (0 of 100 typed lines garbled with Wi-Fi off, 20-63 of 100 with it on); long gap-free bursts slip after ~130-250 bytes. Likely cause: two transmitters on GPIO44 (the CH343 bridge and the graphics card's TX), pushed over by supply noise; hardware fix is Andre's call. The runner works around it (echo-check and retype); kshell over the UART with Wi-Fi on stays unusable (the kshell test runs with Wi-Fi off). `i2c scan` phantom devices at 0x32/0x34 look like the same noise.
- `wifi.t` race (1 in 4 runs): after `wifi off`, `wifi` showed "connected" with 0.0.0.0, then scan/connect failed ("Network interface is not configured"). A `net_wifi` state bug, not investigated.
- `i2c.t:8` flake (2 of 4 full runs, 2026-12-07): `i2c scan | grep -x 68` printed no line, though the DS1307 was found at boot; the next line (EPERM, as designed) passed. Not investigated; suspect bus noise (see the UART garbling note).
- `test_terminal.py: test_ctrl_c_stops_a_program_with_busy_threads` flake (1 of 4 full runs, 2026-12-07): no prompt within 6 s after Ctrl-C during `threadtest busy 3` (the test asserts < 4 s; forced stop is at 2 s, DECISIONS 2026-12-06 threads). Not investigated.
- `wifitest` scan EIO while connected (OPEN_QUESTIONS).
- `du` and `rm -r` stop at 13 levels (16 fds per process). See OPEN_QUESTIONS.
- Three busy processes each used ~4.3 s of CPU for work that takes ~3.4 s alone (likely PSRAM/cache contention between cores).
- Seen once, not reproduced: a boot that asked for the date (DS1307 read as not set).
- A process killed by force (busy, no terminal or pipe I/O) may leave a lock it held taken ("a lock it held stays taken" on the debug console); if that is FatFs's, the card hangs until reset.

## Notes
- Board test battery: `make board-test` (in `kernel/`, ~4 minutes; `BOARD_TEST_ARGS="sh vi"` for some files). Rerun it after kernel or userland changes; `test/board/README.md`.
- Board tests: `kernel/tools/kshell-drive.sh "cmd" "cmd2@3"` types into sh (or kshell, once `kshell` entered it) through the debug USB port and prints the `tty0 <`/`>` and kshell's `con <`/`>` mirror lines.
- Test programs live in `/sys/tests` (`programs/tests/`): `hello`, `count`, `upper`, `leak`, `fdtest` (50 checks), `pipetest` (41), `acetest` (43; `eject gpu`: 53), `winsize`, `crash` (one CPU fault per mode, `crash.t`), `threadtest` (180; modes for `threads.t`), `mqtest` (~75; modes `child`, `stdin`, `crash`, `fill`), `dltest` (23), `dltest.lua` (12), module `luamod.so`, `socktest` (217), `wifitest` (58), `tlstest`, `luasocket.lua` (58), `luasec.lua`. Rerun them after kernel changes.
