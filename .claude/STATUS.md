# Status

Short on purpose: it is read at the start of every session. Finished roadmap
sections are in Part 2 of `TASKS.md`; the details of each piece of work are in
its commit message and its module file (`.claude/modules/`). The old `doc/` files (FEATURES, wm, kernel-api, ...) were deleted for 12.2; read them with `git show 3ff2db9:doc/<file>`. Add only what the next
session needs.

## Where we are
- Firmware boots to `init` → `sh` on the UART, and the window manager on the card's screen (`[init] session = wm`, the default; `sh` leaves the card's terminal showing sh; the board battery forces `sh` for its run); kshell on demand (BOOT button or `kshell`): a monitor that freezes the computer while it runs. Programs are ELF files from `/sys` or `/sd`, one process each, with their own memory, fds, environment and current directory.
- Userland: `sh` (line editor, pipes, aliases, `.shrc`), ~40 sbase tools, `vi` (neatvi), Lua 5.5.1 with C modules (`require` of `.so` through the kernel's `dlopen`).
- Program SDK in `sdk/` (programs and Lua C modules, make and CMake).
- Source: kernel (ESP-IDF project; `make` here) in `kernel/`, `/sys`'s programs in `programs/`, Claude's notes in `.claude/`, human docs in `doc/` (DECISIONS 2026-12-06, Repository layout).
- Networking (milestone 8, except the "maybe" tasks): Wi-Fi, sockets, NTP, TLS, the network programs and the `ssh` client (8.12, password login only; `doc/user/apps/shell/ssh.md`). See `modules/kernel/networking.md`, `clock.md`.
- HTTP file server `httpd` (8.6b, done 2026-12-14): browse, upload, rename, delete, drag & drop from a browser, and `kernel/tools/ace-upload.sh` from the PC (`doc/user/apps/shell/httpd.md`). Its look in browsers is unchecked (COVERAGE "Checks by hand").
- Audio players (11.10, done): `sdk/wav/`, `play`, GUI `player` with spectrum (`modules/apps/player.md`). MP3 (11.11): 11.11a done (minimp3 in `sdk/mp3/`, `mp3smoke`: 3 ms/frame, 17.5 KB stack), next 11.11b the `<mp3.h>` reader; MOD (11.12) planned.
- Game library (9.17, all done 2026-12-15): windows and full screen (WM handover, protocol 10), double-buffered paced windows, Lua `game.so` and the runner `game PATH`, sound: `game_beep`, synth sfx, MML tunes, samples and music files (WAV/MP3/MOD) through one mixed PCM stream, Lua `game.audio` (`modules/apps/game.md`, `doc/game/`). MP3 stutter next to a busy game is a check by hand.
- Git (14.24, all done 2026-12-15): `git` = libgit2's lg2 plus `pull`, HTTPS clone/fetch/push with `.git-credentials` (`modules/apps/git.md`, `doc/user/apps/shell/git.md`); the IDE has a Git menu and buttons (`doc/user/apps/gui/ide.md`). Open: a 48 KB program stack corrupts git's memory (OPEN_QUESTIONS "Git").
- Code review (16.10 and its fixes 16.11-16.26, all done 2026-12-15): report `.claude/reviews/16.10-full-code-review.md`; decisions in DECISIONS "Review fixes 16.11-16.26", open items in OPEN_QUESTIONS "Review fixes". Shared SDK helpers: `sdk/util/` (`net_util.h`, `path_util.h`, `file_util.h`) and `sdk/ui/ui_doc.h`.
- Board battery at 184f05f (2026-12-15): 1221 passed, 6 failed. Four real failures fixed in d83e29c (stale `/sys` lists in `boot.t`/`luasocket.t`, synthtest and acetest races); two flakes unexplained (OPEN_QUESTIONS "Review fixes"). The full battery is not yet rerun on d83e29c: run `/test`. `make examples-test` needs `source load-esp32.sh` (in `kernel/`) for its C blocks. 16.7 (executable bit, `#!`) is planned: `plans/exec-bit.md`, `shebang.md`, `exec-bit-programs.md`.
- Lua bindings (5.2a/b, done 2026-12-15): `ace.so` audio and I2C, `posix.so` nonblock/dup/openpty/getentropy/fsync/close.
- Games (9.4e, done 2026-12-15): `/sys/games/` snake, drop, lander, swarm, solitaire, Start menu `[Games]` (`modules/apps/games.md`, `doc/user/apps/games/`). Rules host-tested; playing is unchecked (COVERAGE "Checks by hand", OPEN_QUESTIONS).
- Window manager (9.0, 9.1.1-9.1.3): menu bar, Start menu, window states, Alt+Tab. See `modules/apps/gui.md` (with its Code map).
- Lua binding `ui.so` (9.2.14a, standard widgets; `doc/developer/lua/lua-ui.md`; 9.2.14b custom widgets and images next, `ui-lua-custom.md`).
- Widget library (9.2.1-9.2.13, 9.2.17 tree view, 9.2.20 font dialog, 9.2.21 file dialog, 9.3c1 color drop-down; WM protocol 7): `sdk/ui/`, core, label to progress bar; `uitest`/`uidemo`. See `modules/apps/ui.md` and the `9.2.x` commits.
- Editing widgets and viewers (2026-12-14): code editor `ui_code` with highlighting, folding and vi mode (9.2.19, `code-editor.md`), tab strip `ui_tabs`, `ui_split`, folder file dialog (9.5a-d), hex view `ui_hex` (9.16a1), Markdown view `ui_md` (9.2.18) with `mdview` (9.11) and Help (9.12), file manager (9.9), pixel editor (9.10), calculator (9.4c), virtual desktops (9.14). The IDE (9.5e, `programs/ide/`: window, projects, Play, Settings) and i2cgui register editing (10.3) are done. Their looks are unchecked: COVERAGE "Checks by hand".
- libvterm (15.1/15.2, `sdk/vterm/`, `modules/apps/vterm.md`) and pseudo-terminals (15.3, `openpty`, `modules/kernel/terminal.md`) are done, and so is the GUI terminal (9.3a/b: the `term` program and the widget `sdk/ui/ui_term.h`, `sdk/ui/term/`, with scrollback, selection and mouse reports; `modules/apps/ui.md`, DECISIONS "GUI terminal as built"). The Wi-Fi config app is done (9.4a: `/sys/wificonf`, opened by "Configure..." in the Wi-Fi drop-down; `modules/apps/wificonf.md`). Planned tasks: their `TASKS.md` rows name the plan (`.claude/plans/`) and what each waits for; two wait for card changes (prompts: `git show 3ff2db9:doc/card-prompts/<file>`, to paste into a card session). Earlier milestones (6, 7, 10.1, 13.1, 16.1) are in Part 2 of `TASKS.md`.
- Screenshots (12.3a/b): `kernel/tools/screenshot.py [-w] out.png` shoots the card's screen over the debug USB port (needs the WM running); see `modules/apps/gui.md` (DECISIONS "Screenshots"). The docs tasks that wait for 12.3b can start.
- Board battery (last full runs, 2026-12-07, with the echo-checked runner): 618-621 passed, 1-4 failed, 2-7 skipped; the failures are unrelated flakes (see below).
- Documentation (12.2a-i, done 2026-12-13): `doc/` has user, developer and internals pages (SDK headers, examples checked by `make examples-test`, internals); the driver/module pages are generated from the kernel headers' comments. Screenshots done (wm, term, wificonf, ten uidemo windows; `uidemo <window>` opens one alone).

## Next
- Unattended queue (`.claude/UNATTENDED_QUEUE.md`): items come from `.claude/NEXT.txt` (editable while it runs, notes after a task number, missing dependencies added at start). Not yet trial-run.
- Settings app: 9.4f and 9.4g (Processes page, `ace_mem_info`) done (`modules/apps/settings.md`); 9.4c input page open. Its look on screen is unchecked (COVERAGE "Checks by hand").
- Docs to finish: screenshots of the Start menu and Wi-Fi drop-down (need a click/F10 on the card); re-verify on the board the "Hung programs" and "Pointer grab" texts; check `doc/internals/hardware.md`'s pinout against the schematic; the ABI lacks sscanf/strtok/atof/getopt (worth a task); no Lua binding for `ace_tls_*`, `ace_utf8_*`; no telnetd page (not built).
- Roadmap: `TASKS.md`, Part 1 (the open tasks). Open now: 16.4-16.39 (bugs; 16.27-16.39 from Andre's GUI testing); 3.10, 3.13-3.15b (shell); the rest of 9.2, 9.4-9.5, 9.13, 9.16-9.18 (GUI); 10.2; 11 (audio); bug 16.4. Milestone 4 done (ABI v1 in `modules/kernel/syscalls.md`, still a draft: OPEN_QUESTIONS "ABI v1 freeze").
- Andre's call on hardware: the UART garbling below (TASKS 16.8, deferred).
- Checks for Andre to do by hand, and what the battery leaves out: `.claude/COVERAGE.md`, "Checks by hand".

## Seen, not fixed
- **Card stops sending window events** (~1 run in 4) after a window moved to exactly x = screen width (the WM now moves minimized windows further right); not looked into on the card's side: worth a card bug report.
- **UART input garbling** (OPEN_QUESTIONS "UART garbling and the shared GPIO44"): bytes reach the board with bits flipped (0 of 100 typed lines garbled with Wi-Fi off, 20-63 of 100 with it on); long gap-free bursts slip after ~130-250 bytes. Likely cause: two transmitters on GPIO44 (the CH343 bridge and the graphics card's TX), pushed over by supply noise; hardware fix is Andre's call. The runner works around it (echo-check and retype); kshell over the UART with Wi-Fi on stays unusable (the kshell test runs with Wi-Fi off). `i2c scan` phantom devices at 0x32/0x34 look like the same noise.
- `wifi.t` race (1 in 4 runs): after `wifi off`, `wifi` showed "connected" with 0.0.0.0, then scan/connect failed ("Network interface is not configured"). A `net_wifi` state bug, not investigated.
- WM startup glitch (task 16.4): `wm.t` failed once right after boot, the info query got a garbled answer ("event stream out of step") and the WM quit; the 12.3b `gfx.c` reader change may make it likelier. Not yet looked into. `settings.t` and `wificonf.t` flake ~1 in 3 runs on it too (9.4f).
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
- ROM layout (1.7, 2026-12-14): programs are in `/sys/sh` and `/sys/wm` (PATH `/sys/sh:/sys/wm`), sources in `programs/sh/` and `programs/wm/`. Plan files written before 1.7 still name the old `/sys/<name>` and `programs/<name>` paths.
- Test programs live in `/sys/tests` (`programs/tests/`): `hello`, `count`, `upper`, `leak`, `fdtest` (50 checks), `pipetest` (41), `acetest` (43; `eject gpu`: 53), `winsize`, `crash` (one CPU fault per mode, `crash.t`), `threadtest` (180; modes for `threads.t`), `mqtest` (~75; modes `child`, `stdin`, `crash`, `fill`), `dltest` (23), `dltest.lua` (12), module `luamod.so`, `socktest` (217), `wifitest` (58), `tlstest`, `luasocket.lua` (58), `luasec.lua`. Rerun them after kernel changes.
