# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`.claude/STATUS.md` says which milestone is current. The file has two parts. **Part 1** lists only open tasks, one table per section: Task (its number written in the text, not a Markdown ordered list, whose numbers viewers hide or renumber), Planned (✅ when a plan exists in `.claude/plans/`) and Effort (S/M/L, set when a plan is written; split tasks as `a: M, b: L`). **Part 2** (`TASKS_DONE.md`, at the repo root) lists the done tasks, as a checklist under the same section headings. Task numbers never change (one exception: the 2026-12-05 reorganization, see DECISIONS). When a task is implemented, delete its row from Part 1 and add it to Part 2 under the same section heading, automatically; a section with no open rows disappears from Part 1.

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
| 9.4 Useful apps. |  |  |  |
| 9.15 Andre: redraw the UI. |  |  |  |
| 9.27 Maximized windows: the menu bar takes the title bar's colour (Andre, 2026-12-18; small, no plan). |  |  |  |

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



### 17. Internet

Every GUI program here goes in the Start menu's `[Internet]` submenu (gui.md, "Start menu `[Internet]`").

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 17.3 HTML widget (intermediate step between FTP and E-mail; used by 17.5): HTML in the renamed document view `ui_view` (DECISIONS: document.md "HTML widget (17.3)"; discussion: TASK_NOTES "17.3"). | ✅ | a: S, b: M, c: S, d1: M, d2: M, e: M, f: M |  |
| &nbsp;&nbsp;&nbsp;17.3a Rename the Markdown view `ui_md` -> `ui_view` (no behavior change). | ✅ done (plan deleted) | S |  |
| &nbsp;&nbsp;&nbsp;17.3b Model and layout: block alignment, anchors anywhere, table colspan and header flag. | ✅ done | M |  |
| &nbsp;&nbsp;&nbsp;17.3c HTML tokenizer (revived from 14.3d). | ✅ done | S |  |
| &nbsp;&nbsp;&nbsp;17.3d1 HTML into the model, `ui_view_set_html`, mdview opens `.html`, sample pages with images. | ✅ done | M |  |
| &nbsp;&nbsp;&nbsp;17.3d2 HTML tables: grid or linearize; 1 MB parse time measured. | ✅ done (plan deleted) | M |  |
| &nbsp;&nbsp;&nbsp;17.3e Form fields in the model and layout. | ✅ done (plan: html-forms, for 17.3f) | M |  |
| &nbsp;&nbsp;&nbsp;17.3f Form controls in the widget, `UI_FORM`. | plan: html-forms | M |  |
| 17.4 E-mail: `sdk/mail/` back from 8.18 (removed in 48b938a) and a new GUI client `mail` (DECISIONS: mail.md "E-mail (17.4)"); needs 17.3d1. | ✅ | a: M, b: S, c1: M, c2: M, c3: M, c4: M, c5: S |  |
| &nbsp;&nbsp;&nbsp;17.4a MIME and IMAP library restored, `b64` to `sdk/util/`, `imap_append`. | plan: mail-lib | M |  |
| &nbsp;&nbsp;&nbsp;17.4b SMTP and composer restored; memory parts, drafts, given Message-ID. | plan: mail-lib | S |  |
| &nbsp;&nbsp;&nbsp;17.4c1 Window, Options dialog, folders, header cache, message list, timed check. | plan: mail-app | M |  |
| &nbsp;&nbsp;&nbsp;17.4c2 Reading: HTML or text, `cid:` and remote images, attachments. | plan: mail-app | M |  |
| &nbsp;&nbsp;&nbsp;17.4c3 Actions: read/unread, flag, delete, archive, move to a folder. | plan: mail-app | M |  |
| &nbsp;&nbsp;&nbsp;17.4c4 Compose window: send, reply, reply all, forward, signature. | plan: mail-compose | M |  |
| &nbsp;&nbsp;&nbsp;17.4c5 Drafts on the server. | plan: mail-compose | S |  |
| 17.5 Web browser `web` (the old one was removed in 48b938a); faster loads, instant Back (DECISIONS: web.md "Web browser (17.5)", http.md "Keep-alive, gzip and cookies (17.5)"); needs 17.3f. | ✅ | a: M, b: M, c1: M, c2: M, d: M, e1: M, e2: M, f: S |  |
| &nbsp;&nbsp;&nbsp;17.5a `sdk/http`: keep-alive pool (`http_pool`). | plan: web-http | M |  |
| &nbsp;&nbsp;&nbsp;17.5b `sdk/http`: gzip, the cookie jar back. | plan: web-http | M |  |
| &nbsp;&nbsp;&nbsp;17.5c1 `web`: window, loading, progress, timing line; needs 17.5a-b, 17.3d1. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5c2 `web`: forms, cookies, downloads; needs 17.3f. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5d `web`: images and the image cache. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5e1 `web`: instant Back/Forward (page cache), reader view. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5e2 `web`: bookmarks, Find, View Source, Gopher links both ways. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5f `web`: default bookmarks (ROM file `/sys/etc/web/bookmarks`), simple-HTML sites, incl. one Brazilian and one Linux news site; needs 17.5e2. | plan: web-bookmarks | S |  |
| 17.14 RSS program: read feeds (RSS and Atom) and list their items. Andre, 2026-12-18: a GUI program in `[Internet]`, and possibly a client library in `sdk/` (the library interface is Andre's call). |  |  |  |
| 17.15 Wikipedia program `wiki` (GUI, `[Internet]`): articles through the MediaWiki API instead of the web page (smaller, faster): search with suggestions (`opensearch`), the article as simple HTML in `ui_view`, a table of contents pane from its headings, English/Portuguese and the same article in the other language, images at the view's width (thumbnail URLs), random article, Back/Forward. Andre, 2026-12-19. Needs 17.5 (pool, gzip, images); sharing `web`'s job code (through `sdk/`) or copying it is for its plan. |  |  |  |
| 17.16 Guardian news program `news` (GUI, `[Internet]`): headlines by section and search through the Guardian Open Platform API (`content.guardianapis.com`, JSON), the article body as simple HTML in `ui_view`. Needs a free API key (a config setting; where it comes from is for its plan) and a JSON parser in `sdk/` (new dependency, Andre's call: jsmn or cJSON). Andre, 2026-12-19. |  |  |  |
| 17.17 Weather program `weather` (GUI, `[Internet]`): current conditions and a few days' forecast through Open-Meteo (`api.open-meteo.com`, JSON, no key); the place by name through Open-Meteo's geocoding API, kept in a config setting. Needs the same JSON parser as 17.16. Andre, 2026-12-19. |  |  |  |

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
| 14.12 SSH server. (was 8.7) |  |  |  |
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

# Part 2: Done

The done tasks are in `TASKS_DONE.md` (repo root), under the same section headings.
