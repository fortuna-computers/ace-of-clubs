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
| &nbsp;&nbsp;&nbsp;16.8d The card releases its TX pin when idle (graphics-card repo, no hardware; DECISIONS "Card releases its TX when idle (16.8d)"). Andre runs the prompt there; here only the acceptance: a full battery with Wi-Fi on, no "typed lines came back garbled" warning. Do first. |  | S |  |
| &nbsp;&nbsp;&nbsp;16.8b Fallback, only if 16.8d leaves garbling: card input on UART1 (GPIO 1) in the TTY and kshell; Andre rewires during the session; the full battery with Wi-Fi on accepts it and tests the cause. | plan: card-uart | S |  |
| &nbsp;&nbsp;&nbsp;16.8c Remove the garbling workarounds once two full battery runs after the fix (16.8d or 16.8b) are clean: `ftpwin.t`'s `h.lua` and the short-line rule, `test_kshell.py`'s Wi-Fi-off run, the garbling note in `doc/user/oddities.md`, OPEN_QUESTIONS "UART garbling and the shared GPIO44" (the runner's echo-check stays). After whichever of 16.8d/16.8b ends the garbling. |  | S |  |
| &nbsp;&nbsp;&nbsp;16.8e Last fallback, only if 16.8d and 16.8b leave garbling: the runner's sh channel on the native USB port (fix the debug USB's lost bytes, keep the UART terminal tests on the UART). Not planned. |  |  |  |
| 16.64 Settings Memory page (9.28b): when the page refreshes by itself, it overwrites the bar labels (Andre, 2026-12-19). Decisions: settings.md "Stacked bar erases its text (16.64)". | plan: settings-memory-labels | S |  |
| 16.65 Faster, more precise board tests: reset only when dirty, cut card cascades, measure, wait for conditions instead of fixed sleeps (DECISIONS "Faster board tests (16.65)"). Split below. | ✅ | a: S, b: S, c: S, d: M, e1: M, e2: M, e3: M, e4: M | — |
| &nbsp;&nbsp;&nbsp;16.65a Runner: per-file time, boots, slowest files, timeout vs mismatch. Do first (baseline). | plan: board-runner | S | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65b Runner: health check and reset when dirty, `% reboot`, `--reset-each`. | plan: board-runner | S | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65c Runner: cascade cut when the card is lost. | plan: board-runner | S | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65d `bt.lua` wait helper; `wm.t` and `notepad.t` converted. | plan: board-waits | M | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65e1 Sleeps to waits: GUI files, first half. | plan: board-waits | M | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65e2 Sleeps to waits: GUI files, second half. | plan: board-waits | M | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65e3 Sleeps to waits: `fetch.t`, `ftp.t`, `telnet.t`, `telnetd.t`. | plan: board-waits | M | Sonnet |
| &nbsp;&nbsp;&nbsp;16.65e4 Sleeps to waits: the remaining files. | plan: board-waits | M | Sonnet |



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
| 18.2 File manager | | | — |
| 18.3 Start menu | | | — |
| 18.4 Music player | | | — |
| &nbsp;&nbsp;&nbsp;18.4.1 XM files take a long time to load and play choppily: measure, cheap fixes, keep or (follow-up task) remove XM. Needs an 8-channel XM file from Andre. | plan: xm-speed | M | |
| 18.5 Window manager (WM) | | | — |
| 18.8 CP/M emulator | | | — |
| &nbsp;&nbsp;&nbsp;18.8.2 Add Ladder, Catchum, Sargon Chess, VDE/ZDE, NSWEEP, F83 Forth, ZCPR3: 18.8.2a add the programs (sources in the plan), b ZCPR3 smoke (stop and report). | plan: cpm-drives-software | S+S | |
| 18.11 Wikipedia | | | — |
| &nbsp;&nbsp;&nbsp;18.11.1 Opening a single article hangs the application for a while, then closes it. Check by hand after 18.16.5c. | plan: net-app-bugs | M | |
| 18.14 Weather | | | — |
| &nbsp;&nbsp;&nbsp;18.14.1 Adding a place hangs the application. | plan: net-app-bugs | M | |
| 18.16 Mail | | | — |
| &nbsp;&nbsp;&nbsp;18.16.2 "Test connection" fails although the app can connect. | plan: mail-fixes | S | |
| &nbsp;&nbsp;&nbsp;18.16.5 The app sometimes hangs completely, then closes. Split: 5a, 5b, 5c. | plan: view-worker | — | |
| &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;18.16.5a `ui_view_load_html`/`_markdown` on a worker thread (sdk/ui). | plan: view-worker | M | |
| &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;18.16.5b The view's relayouts on the worker (sdk/ui). Needs 18.16.5a. | plan: view-worker | M | |
| &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;18.16.5c mail, wiki and web use `ui_view_load_html`. Needs 18.16.5a. | plan: view-worker | S | |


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
