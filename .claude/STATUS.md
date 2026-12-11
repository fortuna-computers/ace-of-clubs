# Status

Short on purpose: it is read at the start of every session. Finished roadmap
sections are in `.claude/DONE.md`; the details of each piece of work are in
its commit message and its module file (`.claude/modules/`). `doc/FEATURES.md`
lists features but is not kept up to date for now. Add only what the next
session needs.

## Where we are
- Firmware boots to `init` → `sh` on the UART, and the window manager on the card's screen (`[init] session = wm`, the default; `sh` leaves the card's terminal showing sh; the board battery forces `sh` for its run); kshell on demand (BOOT button or `kshell`): a monitor that freezes the computer while it runs. Programs are ELF files from `/sys` or `/sd`, one process each, with their own memory, fds, environment and current directory.
- Userland: `sh` (line editor, pipes, aliases, `.shrc`), ~40 sbase tools, `vi` (neatvi), Lua 5.5.1 with C modules (`require` of `.so` through the kernel's `dlopen`).
- Program SDK in `sdk/` (programs and Lua C modules, make and CMake).
- Source: kernel (ESP-IDF project; `make` here) in `kernel/`, `/sys`'s programs in `programs/`, Claude's notes in `.claude/`, human docs in `doc/` (DECISIONS 2026-12-06, Repository layout).
- Networking (milestone 8, except SSH and the "maybe" tasks): Wi-Fi, sockets, NTP, TLS and the network programs. See `modules/kernel/networking.md`, `clock.md`.
- Window manager (9.0, 9.1.1-9.1.3): menu bar, Start menu, window states, Alt+Tab. See `doc/wm.md`, `modules/apps/gui.md` (with its Code map).
- Widget library (9.2.1-9.2.13: through dialogs and the clipboard; WM protocol 7): `sdk/ui/`, core, label to progress bar; `uitest`/`uidemo`. See `modules/apps/ui.md` and the `9.2.x` commits.
- libvterm (15.1/15.2, `sdk/vterm/`, `modules/apps/vterm.md`) and pseudo-terminals (15.3, `openpty`, `modules/kernel/terminal.md`) are done, and so is the GUI terminal (9.3a/b: the `term` program and the widget `sdk/ui/ui_term.h`, `sdk/ui/term/`, with scrollback, selection and mouse reports; `modules/apps/ui.md`, DECISIONS "GUI terminal as built"). The Wi-Fi config app is done (9.4a: `/sys/wificonf`, opened by "Configure..." in the Wi-Fi drop-down; `modules/apps/wificonf.md`). Plans: `wm-calendar.md` (9.4b, ready: the clock's drop-down becomes a month calendar drawn by the WM); `ui-lua.md` (9.2.14a, ready) and `ui-lua-custom.md` (9.2.14b, after 9.2.14a) and `ui-lua-watch.md` (9.2.16, after 9.2.14a); `calc-engine.md` (9.4c-a, ready; interface to approve) and `calc-ui.md` (9.4c-b, after it); `ui-double-click.md` (9.2.15a, ready) and `wm-title-double-click.md` (9.2.15b, waits for the card change in `.claude/prompts/card-title-double-click.md`, to paste into a card session); `settings-appearance.md` (9.4f-a, ready) and `settings-system.md` (9.4f-b, after 9.4f-a); 9.4f-c (Input page) waits for the card change in `.claude/prompts/card-input-settings.md`. SSH client (8.12): `ssh-crypto.md` (8.12a, ready: `getentropy` + Monocypher), `ssh-proto.md` (8.12b, after a), `ssh-client.md` (8.12c, after b); key login 8.12d not planned. Tree view (9.2.17): `tree-store.md` (9.2.17a, ready), `tree-view.md` (9.2.17b, after a and 9.2.15a), `tree-lines.md` (9.2.17c, after b). Markdown view (9.2.18): `md-doc.md` (9.2.18a, ready: md4c + model), `md-layout.md` (9.2.18b, after a), `md-view.md` (9.2.18c, after b). Earlier milestones (6, 7, 10.1, 13.1, 16.1) are in `DONE.md`.
- Board battery (last full runs, 2026-12-07, with the echo-checked runner): 618-621 passed, 1-4 failed, 2-7 skipped; the failures are unrelated flakes (see below).

## Next
- Roadmap: `.claude/TASKS.md`. Open: 1.5, 1.6 (milestone 1); 3.5, 3.6, 3.10-3.12 (shell); the rest of 9.2 (9.2.14a/b Lua binding and 9.2.15a/b double-click, planned; 9.2.16 Lua fd watches, planned; 9.2.17a-c tree view, planned; 9.2.18a-c Markdown view, planned); 9.4-9.10 (9.4b, 9.4c, 9.4f-a/b planned; 9.3c terminal settings in `term`); 5.2 waits for 9.0/11; 8.12a-c planned (SSH); 10.2, 11, 14. Milestone 4 done (ABI v1 in `modules/kernel/syscalls.md`, still a draft: OPEN_QUESTIONS "ABI v1 freeze").
- Andre's call on hardware: the UART garbling below. Cheapest test: unplug the graphics card's TX from GPIO44 and rerun the battery.
- Ask Andre to try by hand: `uidemo` (Dialogs window, message/input boxes, modal behavior, Edit menu cut/copy/paste in the field and text area; see OPEN_QUESTIONS "Dialog look"); the window manager with `wmdemo` on the real card, mouse and keyboard (menus: press-drag-release, click-click, F10, shortcuts; Start menu, About, kshell, Quit GUI, Restart/Turn off; clock, Wi-Fi icon going red with `wifi off`; minimize/maximize boxes, Windows menu, Alt+Tab; `config set wm.font 2` + `wm reload`); `wificonf` from the Wi-Fi drop-down (Configure... twice, a real connect with the right and a wrong password, Forget, the check box); the new network programs on the real keyboard and screen over Wi-Fi (`telnet` raw mode against telehack.com; the `gopher` browser on floodgap; `fetch` https; a real NTP sync, after `config set clock.utc_offset -03:00`; joining a real network, a wrong password, router off/on); `vi` (Esc and arrows over the UART, resize, long lines); `term` from the Start menu (typing, colors, `vi` inside it, resize, closing with a job running; mouse selection, wheel, Shift+PgUp, paste, `vi` with the mouse; File > New Terminal; `[term]` settings); the BOOT button (during `sh`, and while a program draws); kshell's `edit` on the real screen.

## Not checked on the board
- Needs a file copied to the card: a program run from `/sd`; a Lua module from `/sd/lib/lua/` (`make -C sdk/example`, copy `build/hellomod.so`).
- `ace_fs_format` from a program.
- Eject refused with files open, from kshell; non-ASCII file names (kshell; sh's completion); `date` set from kshell.
- sh editor: `VMIN`=0 reads, wide (wrapped) lines redraw wrongly.
- `mv` to another writable volume; big directories; `xargs -P`; a resize while `vi` runs.

## Seen, not fixed
- **Card stops sending window events** (~1 run in 4) after a window moved to exactly x = screen width (the WM now moves minimized windows further right); not looked into on the card's side: worth a card bug report. Title-bar double-click to maximize: task 9.2.15b, after the card change.
- **UART input garbling** (OPEN_QUESTIONS "UART garbling and the shared GPIO44"): bytes reach the board with bits flipped (0 of 100 typed lines garbled with Wi-Fi off, 20-63 of 100 with it on); long gap-free bursts slip after ~130-250 bytes. Likely cause: two transmitters on GPIO44 (the CH343 bridge and the graphics card's TX), pushed over by supply noise; hardware fix is Andre's call. The runner works around it (echo-check and retype); kshell over the UART with Wi-Fi on stays unusable (the kshell test runs with Wi-Fi off). `i2c scan` phantom devices at 0x32/0x34 look like the same noise.
- `wifi.t` race (1 in 4 runs): after `wifi off`, `wifi` showed "connected" with 0.0.0.0, then scan/connect failed ("Network interface is not configured"). A `net_wifi` state bug, not investigated.
- `wm.t` minimize flake (wmtest's minimize check, `wm.t` ~line 777): failed in 2 of the last ~6 board runs, passed alone on rerun; 9.1.3's code, not investigated.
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
