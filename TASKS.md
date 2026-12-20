# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`.claude/STATUS.md` says which milestone is current. The file has two parts. **Part 1** lists only open tasks, one table per section: Task (its number written in the text, not a Markdown ordered list, whose numbers viewers hide or renumber), Planned (✅ when a plan exists in `.claude/plans/`) and Effort (S/M/L, set when a plan is written; split tasks as `a: M, b: L`). **Part 2** (`.claude/TASKS_DONE.md`) lists the done tasks, as a checklist under the same section headings. Task numbers never change (one exception: the 2026-12-05 reorganization, see DECISIONS). When a task is implemented, delete its row from Part 1 and add it to Part 2 under the same section heading, automatically; a section with no open rows disappears from Part 1.

Keep rows short (one or two lines: what, plan file, dependency). History, settled points and open questions go in the plan, the module file or `.claude/TASK_NOTES.md` (long original row texts, by task number; not read at session start).

Suggested path: `1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9`. 10 and 11 fit anywhere (11 waits for the audio kit); 13 follows 3.
kshell is frozen (DECISIONS 2026-12-05): bug fixes and only the small hooks other tasks need; anything that would grow it goes to the shell (3).
Decisions that need a full interview when reached: **9.0.3** (GUI IPC; interviewed and planned 2026-12-07).

# Part 1: Open tasks

Tasks not yet implemented. Planned: ✅ when a plan file exists. When a task is implemented, move its row to Part 2 (same section heading). Model: the recommended model to develop the task with: Opus for L effort or hard cores (protocols, crypto, kernel and WM state), Sonnet for most M and S work with a UI or a widget, Haiku for small S glue, docs and data; `—` for groups and finished parts.

## Track A: software

### 9. GUI → needs 9.0

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 9.15 Andre redraws the UI: every built-in image in one PNG sheet, imported at build time (DECISIONS "UI art sheet (9.15)"). Plan: ui-art. 9.15a-c done. 9.15d import Andre's sheet (waits for him). Needs 17.17e (its weather icons join the sheet). | ✅ | d: S | d Haiku |

### 12. Project webpage

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 12.1 Project webpage: a placeholder now, the real page after 9.3. |  |  |  |

### 16. Bugs and improvements

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 16.4 WM quits on a garbled startup info answer early after boot ("event stream out of step", then "the graphics card has no GUI mode"): it retries only unanswered queries; retry garbled or implausible answers too, and check whether 12.3b's `gfx.c` reader change (24b4dc8) makes the glitch likelier. |  |  |  |
| 16.52 Internal RAM runs out after about 30 minutes of use (Andre, 2026-12-18): the system monitor showed RAM 92% used, 21 KB free, with PSRAM 38% used (4.9 MB free); then every program failed to start (`sh: fetch: Not enough space`, even `fetch` alone) until a reboot. Find what eats internal RAM (a leak per window or program start, the WM, lwIP/TLS buffers, task stacks of `STACK_INTERNAL_MAX` and below), and make a failed start say which memory ran out. Needs a measurement session: free internal heap after boot, after N window opens and closes, after N fetches. Plan `.claude/plans/ram-hunt.md` (a `memwatch` logger to run in daily use, and a `soak` script that loops scenarios on the bench; design points approved 2026-12-18). | plan: ram-hunt (steps 1 and 5's kernel log done: `memwatch`; left: `soak.py`, steps 2-4, the shell message) | M |  |
| 16.8 UART input garbling (Andre, hardware): typed bytes arrive with flipped bits, worse with Wi-Fi on; likely two transmitters on GPIO44 (CH343 bridge and the graphics card's TX). Test: unplug the card's TX from GPIO44, rerun the battery. Deferred 2026-12-15; the runner works around it (OPEN_QUESTIONS "UART garbling and the shared GPIO44"). Fix decided 2026-12-18: card TX to GPIO 1 (UART1 RX) (DECISIONS "Graphics card serial on its own pin (16.8)"). Split below. |  |  |  |
| &nbsp;&nbsp;&nbsp;16.8b Card input on UART1 (GPIO 1) in the TTY and kshell; Andre rewires during the session; the full battery with Wi-Fi on accepts it and tests the cause. | plan: card-uart | S |  |
| &nbsp;&nbsp;&nbsp;16.8c Remove the garbling workarounds once two full battery runs after 16.8b are clean: `ftpwin.t`'s `h.lua` and the short-line rule, `test_kshell.py`'s Wi-Fi-off run, the garbling note in `doc/user/oddities.md`, OPEN_QUESTIONS "UART garbling and the shared GPIO44" (the runner's echo-check stays). Dropped if 16.8b leaves the garbling. |  | S |  |
| 16.64 Settings Memory page (9.28b): when the page refreshes by itself, it overwrites the bar labels (Andre, 2026-12-19). Decisions: settings.md "Stacked bar erases its text (16.64)". | plan: settings-memory-labels | S |  |



### 17. Internet

Every GUI program here goes in the Start menu's `[Internet]` submenu (gui.md, "Start menu `[Internet]`").

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 17.15 Wikipedia program `wiki` (GUI, `[Internet]`) on the MediaWiki API (JSON via cJSON), with a shared fetcher `sdk/http/http_fetch`; decisions in modules/apps/wiki.md "Wikipedia program (17.15)". | ✅ | a: S, b: M, c: M, d: M, e: M, f: M, g1: S, g2: M |  |
| &nbsp;&nbsp;&nbsp;17.15e `wiki`: images. | plan: wiki-more | M |  |
| 17.20 News agent for newsgroups (NNTP, Usenet): a program that reads articles from a news server, in the `[Internet]` menu (Andre, 2026-12-19). |  |  |  |

### 18. Later bugs

Bugs Andre reports one by one, grouped by application: an application is a row `18.N Name`, and each bug under it is `18.N.M description` (for example 18.1.1 under 18.1 Calculator). Model `—` for groups.

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 18.1 Calculator | | | — |
| &nbsp;&nbsp;&nbsp;18.1.1 Programmer mode: the buttons do not reach the bottom of the window, leaving empty space; make each button taller to fill it. | plan: calc-buttons | S | |
| 18.2 File manager | | | — |
| &nbsp;&nbsp;&nbsp;18.2.1 Icons per file type, one color each, classified by the program that opens the file (mp3 and wav share one icon), so they differ from folders. Placeholders to be replaced later. | plan: files-types-sort | S | |
| &nbsp;&nbsp;&nbsp;18.2.2 The Modified column does not show all characters. | plan: files-types-sort | S | |
| &nbsp;&nbsp;&nbsp;18.2.3 Clicking a column header reorders the list (for example by Name or Size): a 18.2.3a `ui_list` header click event and sort arrow (sdk/ui), b Files sorts. | plan: files-types-sort | S+S | |
| 18.3 Start menu | | | — |
| &nbsp;&nbsp;&nbsp;18.3.1 About Ace of Clubs: remove the reference to the Card art; add the OS version: 18.3.1a `uname()` in the ABI and sbase `uname`, b the About box. | plan: uname | S+S | |
| 18.4 Music player | | | — |
| &nbsp;&nbsp;&nbsp;18.4.1 XM files take a long time to load and play choppily: measure, cheap fixes, keep or (follow-up task) remove XM. Needs an 8-channel XM file from Andre. | plan: xm-speed | M | |
| 18.5 Window manager (WM) | | | — |
| &nbsp;&nbsp;&nbsp;18.5.1 A second click on a window's close button forces the program to close at once. | plan: wm-close | S | |
| &nbsp;&nbsp;&nbsp;18.5.2 A generic font chooser like the Open file dialog, with font files: 18.5.2a smoke test (upload FVF fonts, draw; stop and report), b font names in `sdk/ui` (`ui_font.h`), c the name-based font dialog and its callers. Extends the font dialog (9.2.20). | plan: font-files | S+M+M | |
| &nbsp;&nbsp;&nbsp;18.5.3 A program can die but keep running after its window is hidden; it can then only be killed from Settings > Processes. | plan: wm-close | M | |
| 18.6 Shell | | | — |
| &nbsp;&nbsp;&nbsp;18.6.1 Commands `ps` and `kill`. | plan: ps-kill | S | |
| 18.7 Text themes (all programs with a UI view) | | | — |
| &nbsp;&nbsp;&nbsp;18.7.1 Text themes: a Theme dialog in every program with a text view (and term, CP/M, Frotz): colors, bold/italic as color, font, margin, spacing; shared theme store. 18.7.1a store (`ui_theme.h`), b widget setters, c shared dialog, d view programs, e term and frotz. Needs 18.5.2b/c. | plan: text-themes | M+M+M+M+M | |
| 18.8 CP/M emulator | | | — |
| &nbsp;&nbsp;&nbsp;18.8.1 Drives by kind (A:-D: ROM, E:-P: SD card) with command and overlay search. | plan: cpm-drives-software | M | |
| &nbsp;&nbsp;&nbsp;18.8.2 Add Ladder, Catchum, Sargon Chess, VDE/ZDE, NSWEEP, F83 Forth, ZCPR3: 18.8.2a sources, licenses and ZCPR3 smoke (stop and report), b add the approved ones. | plan: cpm-drives-software | S+S | |
| &nbsp;&nbsp;&nbsp;18.8.3 Backspace does not work correctly in MBASIC; other keys may also be affected. | plan: cpm-drives-software | S | |
| 18.9 Frotz | | | — |
| &nbsp;&nbsp;&nbsp;18.9.1 No cursor is shown. | plan: frotz-cursor-flicker | S | |
| &nbsp;&nbsp;&nbsp;18.9.2 Typing in Frotz and selecting text cause flickering. | plan: frotz-cursor-flicker | M | |
| 18.10 CHIP-8 emulator | | | — |
| &nbsp;&nbsp;&nbsp;18.10.1 The keys are not clear; add a help screen that lists them. | plan: chip8-help-flicker | S | |
| &nbsp;&nbsp;&nbsp;18.10.2 The display flickers a lot; make it more stable (some flicker is part of CHIP-8's design). | plan: chip8-help-flicker | S | |
| &nbsp;&nbsp;&nbsp;18.10.3 While a game is open, the games menu behind it keeps flickering. | plan: chip8-help-flicker | S | |
| 18.11 Wikipedia | | | — |
| &nbsp;&nbsp;&nbsp;18.11.1 Opening a single article hangs the application for a while, then closes it. | plan: net-app-bugs | M | |
| 18.12 Web browser | | | — |
| &nbsp;&nbsp;&nbsp;18.12.1 en.m.wikipedia pages show no images. | plan: net-app-bugs | S | |
| 18.13 RSS reader | | | — |
| &nbsp;&nbsp;&nbsp;18.13.1 A "Today" feed at the top, listing the articles from all subscribed feeds published today. | plan: rss-today | M | |
| &nbsp;&nbsp;&nbsp;18.13.2 The Date column hides the time. | plan: rss-today | S | |
| 18.14 Weather | | | — |
| &nbsp;&nbsp;&nbsp;18.14.1 Adding a place hangs the application. | plan: net-app-bugs | M | |
| 18.15 News | | | — |
| &nbsp;&nbsp;&nbsp;18.15.1 After adding the key, the app shows "Can't start the request: Success". | plan: net-app-bugs | S | |
| 18.16 Mail | | | — |
| &nbsp;&nbsp;&nbsp;18.16.2 "Test connection" fails although the app can connect. | plan: mail-fixes | S | |
| &nbsp;&nbsp;&nbsp;18.16.3 While an e-mail is loading, the body shows "Loading...". | plan: mail-fixes | S | |
| &nbsp;&nbsp;&nbsp;18.16.4 New message has no fields for To, CC or Subject. | plan: mail-fixes | S | |
| &nbsp;&nbsp;&nbsp;18.16.5 The app sometimes hangs completely, then closes. | plan: mail-fixes | M | |
| 18.17 Game library | | | — |
| &nbsp;&nbsp;&nbsp;18.17.1 Hide the mouse pointer by default in full screen; shown only when the game asks (`game_pointer(true)`). Windows unchanged. | plan: game-pointer | S | |


# Far future

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 14.1 GUI polish: proportional fonts. |  |  |  |
| 14.2 C compiler (+ the rest of binutils). |  |  |  |
| 14.4 Emulator on the PC. |  |  |  |
| 14.5 Parallel or QSPI link to the graphics card. |  |  |  |
| 14.6 Port DOOM. |  |  |  |
| 14.7 Firmware update from SD or network. |  |  |  |
| 14.8 Games and demos showing graphics + audio. |  |  |  |
| 14.9 Shared libraries for programs. |  |  |  |
| 14.10 Possible: Espressif QEMU to run the firmware without the board. (was 1.5) |  |  |  |
| 14.11 Small binutils: `readelf`, `nm`, `size`, `strings`. (was 3.5) |  |  |  |
| 14.13 Resolver config file (DNS servers, static hosts). (was 8.15) |  |  |  |
| 14.14 `traceroute`, on raw sockets. (was 8.16) |  |  |  |
| 14.15 Syscall tracer `strace prog`: print each syscall a program makes, with its arguments and result. |  |  |  |
| 14.16 Shared folder over Wi-Fi: mount a folder of the PC on the Ace (e.g. a 9P client), to build there and run here. |  |  |  |
| 14.17 Package management: `pkg install` fetches programs into `/sd` from an HTTP index. |  |  |  |
| 14.18 ESP-NOW support: peer-to-peer link (chat, file transfer) between the Ace and later cards, no router. |  |  |  |
| 14.19 BASIC and Forth interpreters, with support in the IDE (9.5). |  |  |  |
| 14.20 Music tracker: compose chiptunes on the audio channels → needs 11. |  |  |  |
| 14.22 Rotary encoder for volume (click = mute), on a future board version → needs free GPIOs. (was 11.5) |  |  |  |
| 14.23 Headphone-detect switch. (was 11.7) |  |  |  |
| 14.29 Bluetooth mouse and keyboard: pair and use them with the Ace (the card's window manager gets their input). |  |  |  |
| 14.30 A chess game. |  |  |  |
| 14.31 Turtle graphics. |  |  |  |
| 14.32 Font editor. |  |  |  |
| 14.33 Sampler / drum machine. |  |  |  |
| 14.34 Memory map viewer + interrupt / scheduler visualizer. |  |  |  |
| 14.35 MQTT dashboard. |  |  |  |
| 14.36 Personal wiki. |  |  |  |

# Part 2: Done

The done tasks are in `.claude/TASKS_DONE.md`, under the same section headings.
