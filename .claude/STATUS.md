# Status

Short on purpose: it is read at the start of every session. Done tasks are in
`.claude/TASKS_DONE.md`; the details of each piece of work are in its commit message and its
module file (`.claude/modules/`); how things behave is in `doc/`. Add only what the next session
needs.

## Where we are
- **System.** Firmware boots to `init` → `sh` on the UART and the window manager on the card's screen (`[init] session = wm`, the default; the board battery forces `sh`). kshell on demand (BOOT button or `kshell`): a monitor that freezes the computer while it runs. Programs are ELF files from `/sys` or `/sd`, one process each (own memory, 32 fds, environment, current directory), with shared libraries from `/sys/lib` (`modules/kernel/loader.md`). Source layout: DECISIONS "Repository layout".
- **Userland.** `sh` (line editor, pipes, fd redirections, aliases, `.shrc`), the sbase tools, `vi`, Lua 5.5 with C modules and Teal (`tl`), git, ssh/sshd, ftp, httpd, telnet/telnetd, CP/M and CHIP-8 emulators, games, audio players (WAV, MP3, MOD, XM). Programs and their options: `doc/user/apps/`.
- **GUI.** Window manager (menu bar, Start menu, virtual desktops, Alt+Tab), widget library `sdk/ui` with the document view `ui_view` (Markdown and HTML, pictures, forms; big pages laid out on a worker thread), Lua `ui.so`, the game library. Apps: IDE, file manager, terminal, settings, mdview, Help, hexedit, image viewer, pixel editor, calculator. Module files: `modules/apps/gui.md`, `ui.md`, `document.md`.
- **Internet** (milestone 17, all done): Gopher, FTP, Gemini, web browser, mail, RSS, news, Usenet (`usenet`, NNTP over `sdk/mail/nntp.[ch]`), weather, Wikipedia (`wiki`: tabs, section mode, pictures), on the shared `sdk/http` (`http_fetch`, `http_pool`); TLS in the kernel (12 sessions), 24 sockets.
- **Program SDK** in `sdk/` (make and CMake; exported functions in `sdk/symbols.txt`; ABI still a draft: OPEN_QUESTIONS "ABI v1 freeze").
- **Tests.** Host `make test` (in `kernel/`), `make examples-test`, and the board battery `make board-test` (`test/board/`, about 36 minutes; what it covers: `COVERAGE.md`). Last full run: `FAILURE.md` (2026-12-21 at 8a3352da: 2080 passed; one real failure, `telnetd.t:60` out of memory, and 8 flakes). The runner times every command (`out/timing.tsv`; DECISIONS "Battery timing records have a phase (16.66a)").
- **Unattended queue**: `.claude/UNATTENDED_QUEUE.md` (items from `.claude/NEXT.txt`, report `.claude/QUEUE_REPORT.md`). Skipped items leave stashes named `queue: <item> skipped` (`git stash list`).

## Next
- **Fix first**: `telnetd.t:60` fails ("Not enough space" when the shell starts `grep`, 2 of 2 runs, 2026-12-21); `FAILURE.md`. It is the 16.52 memory problem showing in the battery. `git.t` once rebooted the board on a `gputest` StoreProhibited fault (passed on rerun).
- **Run `/test` again**: the battery ran at 8a3352da; since then the usenet program (`usenet.t`), 18.8.2a's `test_cpm.py` games, 18.19.1, 18.20.1, 18.16.7a-c (six programs convert pictures on the view's worker) and 16.67's renames (the `HELP_PAGE` paths in `ftpwin.c` and `gopherwin.c`, covered by `ftpwin.t` and `gopherwin.t`) have no board run.
- 18.16.6 and 18.16.7 done 2026-12-21: `ui_view_set_image_data` converts pictures on the view's worker in mail, mdview, Help, wiki, web, rss, news, gopherwin and gemini (event `UI_IMAGE_DONE`). Open: the worker's 32 KB stack not tried with huge images (OPEN_QUESTIONS "Wiki pictures and view loading").
- 16.52 partly done 2026-12-21: `test/board/soak.py` (seven loopback scenarios) found no drift, so the leak is not in them. Left: the `gui` scenario (a wm helper to open and close windows needs Andre's approval), the `idle` scenario, step 5 (kernel log of ENOMEM and the shell message: Andre's decision); plan `ram-hunt` stays, leftovers in the stash "queue: leftover of 16.52".
- 16.64, 16.66a, 16.70 and 16.67a-e done 2026-12-21 (`doc/` swept against the code; `make doc-check` checks its links; screenshots not retaken; the sweep listed no code bugs). 16.66 itself stays open: plan the rest from the `--probe` numbers.
- 17.15e done 2026-12-21: `wiki` shows pictures (`modules/apps/wiki.md`). Open: the view's 192 KB picture budget, counting open sockets (OPEN_QUESTIONS "Wiki pictures and view loading").
- Async HTML (18.16.5a-c, done 2026-12-20): `ui_view_load_html` lays pages out on a worker thread (`UI_LOADED`); mail, wiki and web use it (`modules/apps/document.md`).
- Done 2026-12-21: 17.20a-d (Usenet; not tried against a real server: COVERAGE hand check), 18.8.2a (CP/M games on the ROM drives; VDE is 18.8.2c), 9.15d (art sheet), 18.11.3a-b, 18.16.8, 18.19.1, 18.20.1, 16.72 (`make -j`). `doc/developer/lib-mail.md` says any port but 993/465 is plain: 563 is TLS now (OPEN_QUESTIONS "Usenet and NNTP"). Planned, ready for `/dev`: the small 18.x bugs marked ✅ in `TASKS.md`. Waiting: 16.8d (card firmware). Not planned: 16.4, 16.52 (internal RAM runs out; `memwatch` done, plan `ram-hunt` left), 16.66.
- 17.20e done 2026-12-22: Usenet > Subscribe... is a tree of the server's groups (`~/.newsgroups`, Filter, Refresh; `modules/apps/usenet.md`). Not tried against a real server or with clicks (COVERAGE hand check, OPEN_QUESTIONS "Group tree").
- Hand checks for Andre and what the battery leaves out: `COVERAGE.md`, "Checks by hand".
- Docs left: screenshots of the Start menu and Wi-Fi drop-down (need a click/F10 on the card); re-verify on the board the "Hung programs" and "Pointer grab" texts (`doc/developer/gui/gui-overview.md`); check `doc/internals/hardware.md`'s pinout against the schematic; the ABI lacks `strtok` and `getopt`; no Lua binding for `ace_tls_*`, `ace_utf8_*`.

## Seen, not fixed
- **UART input garbling** (TASKS 16.8, Andre's call on hardware; OPEN_QUESTIONS "UART garbling and the shared GPIO44"): bytes reach the board with bits flipped (0 of 100 typed lines with Wi-Fi off, 20-63 with it on); long gap-free bursts slip after ~130-250 bytes. Likely two transmitters on GPIO44 (the CH343 bridge and the card's TX). The runner works around it (echo-check and retype); kshell over the UART with Wi-Fi on is unusable.
- **Git memory corruption**: `git.t` once rebooted on a heap assert, `test_git_net.py` once on the task watchdog (OPEN_QUESTIONS "Git").
- **Low memory late in a battery**: `telnetd.t` failed with "Not enough space" three times (twice earlier, then `:60` on 2026-12-21; 16.52).
- **Card stops sending window events** (~1 run in 4) after a window moved to exactly x = screen width (the WM now moves minimized windows further right); worth a card bug report.
- **WM startup glitch** (16.4): the info query got a garbled answer ("event stream out of step") and the WM quit; `settings.t` and `wificonf.t` flake ~1 in 3 on it too.
- Flakes not investigated: `wm.t` minimize check (~line 777, 2 of ~6 runs); `test_terminal.py` Ctrl-C with busy threads (1 of 4); `wifi.t` after `wifi off` shows "connected" with 0.0.0.0 (1 in 4, a `net_wifi` state bug); `wifitest` scan EIO while connected.
- Three busy processes each used ~4.3 s of CPU for work that takes ~3.4 s alone (likely PSRAM/cache contention).
- Seen once: a boot that asked for the date (DS1307 read as not set).
- A process killed by force (busy, no terminal or pipe I/O) may leave a lock it held taken; if that is FatFs's, the card hangs until reset.

## Notes
- Board tests: `make board-test` in `kernel/`, after `make flash` (it does not flash); `BOARD_TEST_ARGS="sh vi"` for some files; `test/board/README.md`.
- Inspect a live board without resetting it: `kernel/tools/attach.sh [-k] [cmd...]` (sh: ps + memwatch; `-k`: kshell, ps + heap; wrapper over `kshell-drive.sh`, `test/board/README.md`).
- Quick board commands: `kernel/tools/kshell-drive.sh "cmd" "cmd2@3"` types into sh (or kshell, once `kshell` entered it) over the debug USB port and prints the `tty0 <`/`>` and kshell's `con <`/`>` mirror lines. Screenshots: `kernel/tools/screenshot.py [-w] out.png` (WM running).
- Test programs live in `/sys/tests` (`programs/tests/`): `fdtest`, `pipetest`, `acetest`, `threadtest`, `mqtest`, `socktest`, `wifitest`, `tlstest`, `dltest`, `crash` and more; rerun them after kernel changes.
- Plan files written before 1.7 (2026-12-14) name the old `/sys/<name>` and `programs/<name>` paths; now `/sys/sh`, `/sys/wm`, `programs/sh/`, `programs/wm/`.
