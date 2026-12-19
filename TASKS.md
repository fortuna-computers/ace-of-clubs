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
| 9.15 Andre redraws the UI: every built-in image in one PNG sheet, imported at build time (DECISIONS "UI art sheet (9.15)"). Plan: ui-art. 9.15a sheet and `art.py`; 9.15b `sdk/util/art` and the widgets; 9.15c WM, gopherwin, player; 9.15d import Andre's sheet (waits for him). Needs 17.17e (its weather icons join the sheet). | ✅ | a: M, b: M, c: M, d: S | a-c Sonnet, d Haiku |
| 9.29 Screen saver: the WM runs `/sys/scrsavers/<name>` after idle minutes; starfield the only one (DECISIONS "Screen saver (9.29)"). Plan: screensaver. 9.29a the `starfield` program; 9.29b WM idle timer and launch; 9.29c Settings page (each needs the one before). | ✅ | a: S, b: S, c: S | Sonnet |
| 9.28 Settings: a Memory page with four stacked bars as the card's RAM map (SRAM, PSRAM by use, PSRAM by process, Flash; fragmentation shown), on a new `ace_mem_parts` (DECISIONS "Memory page and ace_mem_parts (9.28)"). 9.28a the call, plan: mem-parts; 9.28b the page, plan: settings-memory (needs 9.28a). | ✅ | a: M, b: M | a: Opus, b: Sonnet |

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
| 16.58 Flash-only shared libraries: ui first, then zlib, image decoders, md4c and the wm protocol as `/sys/lib/*.so`, each process loading its own copy at spawn (no RAM sharing; that stays 14.9). Saves ~1.7 MB (ui) to ~3.5–4 MB of `/sys`. Decisions: loader.md "Shared libraries (16.58)". Split below. |  |  |  |
| &nbsp;&nbsp;&nbsp;16.58a Loader: `DT_NEEDED`, one copy per process shared with its modules, name scopes, errors, `ps` and backtraces; `libdltest` and `dltest` (first step is a smoke test: stop if elf_loader balks). | developed 2026-12-19 (plan deleted) | M |  |
| &nbsp;&nbsp;&nbsp;16.58b SDK: `ace_library`, `USES`/`ACE_USES` in CMake and make, versioned names, functions-only symbol check, `doc/developer/shared-libraries.md`. After 16.58a. | developed 2026-12-19 (plan deleted) | M |  |
| &nbsp;&nbsp;&nbsp;16.58c `libwm` and `libui`: every `/sys` window program, game and the Lua `ui.so`/`game.so` switch; flash before/after; full battery. After 16.58b. | developed 2026-12-19 (plan deleted) | M |  |
| &nbsp;&nbsp;&nbsp;16.58d `libz`, `libimage`, `libuiview`, `libuicode`, `libuiterm` and their programs; flash before/after. After 16.58c. | developed 2026-12-19 (plan deleted) | M |  |
| &nbsp;&nbsp;&nbsp;16.58e `libaudio` (audiofile: wav, mp3, mod, xm) and `libgame` (needs audio, wm): `play`, `player`, the five games, `gamedemo`, `gametest`, `game.so` (and `chip8` if it exists) switch; smoke tests stay static. Saves ~0.85 MB of `/sys`. After 16.58c. | plan: shared-libs-game | S | Sonnet |
| 16.59 Test programs out of the user ROM image: `/sys/tests` becomes one compressed `/sys/tests.tgz` that the board runner unpacks to `/sd/tests`; the samples users run move to `/sys/demos`. Saves ~0.5 MB now (~1 MB after 16.58c). After 16.58a. Decisions: DECISIONS "Test programs as an archive (16.59)". | plan: tests-archive | M |  |
| 16.61 Compressed documents on the ROM disk: the driver inflates files the build marks (`doc/**/*.md`, ~1.19 MB -> ~0.48 MB) on `open`; image format 2. | plan: rom-compress | S |  |
| 16.62 `/sd/bin` in the default `PATH`, after the system folders: `/sys/sh:/sys/wm:/sd/bin` in `init` (`programs/init/init.c:26`) and in `posix_spawnp`'s fallback (`kernel/proc/proc_spawn.c:33`); a missing `/sd/bin` is skipped like any missing folder. Docs: `doc/user/apps/shell/init.md`, `sh.md` (default `PATH`), `doc/user/configuration.md` (drop `/sd/bin` from the `.shrc` example). Test: a board `.t` that puts a program in `/sd/bin` and runs it by name. | yes (in this row) | S |  |



### 17. Internet

Every GUI program here goes in the Start menu's `[Internet]` submenu (gui.md, "Start menu `[Internet]`").

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 17.4 E-mail: `sdk/mail/` back from 8.18 (removed in 48b938a) and a new GUI client `mail` (DECISIONS: mail.md "E-mail (17.4)"); needs 17.3d1. | ✅ | a: M, b: S, c1: M, c2: M, c3: M, c4: M, c5: S |  |
| &nbsp;&nbsp;&nbsp;17.4a MIME and IMAP library restored, `b64` to `sdk/util/`, `imap_append`. | developed 2026-12-19 (`sdk/mail/`; plan deleted) | M |  |
| &nbsp;&nbsp;&nbsp;17.4b SMTP and composer restored; memory parts, drafts, given Message-ID. | developed 2026-12-19 (plan deleted) | S |  |
| &nbsp;&nbsp;&nbsp;17.4c1 Window, Options dialog, folders, header cache, message list, timed check. | plan: mail-app | M |  |
| &nbsp;&nbsp;&nbsp;17.4c2 Reading: HTML or text, `cid:` and remote images, attachments. | plan: mail-app | M |  |
| &nbsp;&nbsp;&nbsp;17.4c3 Actions: read/unread, flag, delete, archive, move to a folder. | plan: mail-app | M |  |
| &nbsp;&nbsp;&nbsp;17.4c4 Compose window: send, reply, reply all, forward, signature. | plan: mail-compose | M |  |
| &nbsp;&nbsp;&nbsp;17.4c5 Drafts on the server. | plan: mail-compose | S |  |
| 17.5 Web browser `web` (the old one was removed in 48b938a); faster loads, instant Back (DECISIONS: web.md "Web browser (17.5)", http.md "Keep-alive, gzip and cookies (17.5)"); needs 17.3f. | ✅ | a: M, b: M, c1: M, c2: M, d: M, e1: M, e2: M, f: S |  |
| &nbsp;&nbsp;&nbsp;17.5c1 `web`: window, loading, progress, timing line; needs 17.5a-b, 17.3d1. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5c2 `web`: forms, cookies, downloads; needs 17.3f. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5d `web`: images and the image cache. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5e1 `web`: instant Back/Forward (page cache), reader view. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5e2 `web`: bookmarks, Find, View Source, Gopher links both ways. | plan: web-browser | M |  |
| &nbsp;&nbsp;&nbsp;17.5f `web`: default bookmarks (ROM file `/sys/etc/web/bookmarks`), simple-HTML sites, incl. one Brazilian and one Linux news site; needs 17.5e2, 17.18a. | plan: web-bookmarks | S |  |
| 17.14 RSS reader `rss` (GUI, `[Internet]`) on a feed library `sdk/rss` (yxml); decisions in modules/apps/rss.md "RSS reader (17.14)". | ✅ | a: M, b: M, c: S, d: S, e: M |  |
| &nbsp;&nbsp;&nbsp;17.14a `sdk/rss` on vendored yxml: RSS, RDF, Atom; host tests. | plan: rss-lib | M |  |
| &nbsp;&nbsp;&nbsp;17.14b `rss`: window, feed list, worker, items, view; needs 17.14a. | plan: rss-app | M |  |
| &nbsp;&nbsp;&nbsp;17.14c `rss`: read state, default feeds, Refresh All, unread counts. | plan: rss-app | S |  |
| &nbsp;&nbsp;&nbsp;17.14d OPML import and export (`sdk/rss` and `rss`). | plan: rss-more | S |  |
| &nbsp;&nbsp;&nbsp;17.14e `rss`: inline images (own fetch queue, cache). | plan: rss-more | M |  |
| 17.15 Wikipedia program `wiki` (GUI, `[Internet]`) on the MediaWiki API (JSON via cJSON), with a shared fetcher `sdk/http/http_fetch`; decisions in modules/apps/wiki.md "Wikipedia program (17.15)". | ✅ | a: S, b: M, c: M, d: M, e: M, f: M, g1: S, g2: M |  |
| &nbsp;&nbsp;&nbsp;17.15a Vendor cJSON in `sdk/cjson/` (recipe `ACE_CJSON`); host test. | plan: wiki-base | S |  |
| &nbsp;&nbsp;&nbsp;17.15b `sdk/http/http_fetch`: GETs into memory on threads, results through a pipe; needs 17.5a-b. | plan: wiki-base | M |  |
| &nbsp;&nbsp;&nbsp;17.15c `wiki`: window, search with suggestions, article, contents, links, Back/Forward; needs 17.15a-b. | plan: wiki-app | M |  |
| &nbsp;&nbsp;&nbsp;17.15d `wiki`: cleanup, other language, Random, results page, Options, article cache. | plan: wiki-app | M |  |
| &nbsp;&nbsp;&nbsp;17.15e `wiki`: images. | plan: wiki-more | M |  |
| &nbsp;&nbsp;&nbsp;17.15f `wiki`: section-by-section mode. | plan: wiki-more | M |  |
| &nbsp;&nbsp;&nbsp;17.15g1 `sdk/ui`: `UI_LINK` carries modifiers and button (`ui_view_link`); callers updated. | plan: wiki-more | S |  |
| &nbsp;&nbsp;&nbsp;17.15g2 `wiki`: tabs; needs 17.15d, 17.15g1. | plan: wiki-more | M |  |
| 17.16 Guardian news program `news` (GUI, `[Internet]`) on the Guardian Open Platform API (JSON via cJSON); decisions in modules/apps/news.md "Guardian news (17.16)". Needs 17.15's cJSON subtask. | ✅ | a: M, b: M, c: S |  |
| &nbsp;&nbsp;&nbsp;17.16a `news_api` (URLs, JSON to structs) and `news_job` (worker), host tests; needs 17.15's cJSON subtask. | plan: news | M |  |
| &nbsp;&nbsp;&nbsp;17.16b `news` window: sections, headlines, search, article, API key setting and dialog, Start menu. | plan: news | M |  |
| &nbsp;&nbsp;&nbsp;17.16c `news`: images, Guardian links open in place. | plan: news | S |  |
| 17.17 Weather program `weather` (GUI, `[Internet]`) on Open-Meteo (forecast and geocoding, JSON via cJSON, no key): places list with a home, feels-like first, 48-hour chart, 7-day list, icons; decisions in modules/apps/weather.md "Weather program (17.17)". Needs 17.15a-b. | ✅ | a: M, b: M, c: M, d: M, e: M |  |
| &nbsp;&nbsp;&nbsp;17.17a `weather_api` (URLs, JSON to structs, WMO table) and `weather_places` (`~/.weather-places`), host tests; needs 17.15a-b. | plan: weather | M |  |
| &nbsp;&nbsp;&nbsp;17.17b `weather` window: place drop-down, now band (text), 7-day list, refresh, `weather.units`, Start menu. | plan: weather | M |  |
| &nbsp;&nbsp;&nbsp;17.17c `weather`: settings window (places by geocoding, home, units). | plan: weather | M |  |
| &nbsp;&nbsp;&nbsp;17.17d `weather`: 48-hour chart (feels-like, rain/snow, wind). | plan: weather | M |  |
| &nbsp;&nbsp;&nbsp;17.17e `weather`: placeholder icons and big digits drawn in code (9.15 moves them into the sheet). | plan: weather | M |  |
| 17.18 Bookmark descriptions and default Gopher/FTP bookmarks from ROM (`/sys/etc/gopher/bookmarks`, `/sys/etc/ftp/bookmarks`), sites tested 2026-12-19; decisions in modules/apps/ui.md "Bookmark descriptions and ROM defaults (17.18)". | ✅ | a: M, b: S, c: S |  |
| &nbsp;&nbsp;&nbsp;17.18a `sdk/util/bookmarks`: description field, `bm_load_or_default`; Organize dialog shows URL and description, Rename... becomes Edit.... | plan: default-bookmarks | M |  |
| &nbsp;&nbsp;&nbsp;17.18b `gopherwin`: 12 default bookmarks from ROM; needs 17.18a. | plan: default-bookmarks | S |  |
| &nbsp;&nbsp;&nbsp;17.18c `ftpwin`: 11 default bookmarks from ROM (music, texts, books, retro); needs 17.18a. | plan: default-bookmarks | S |  |
| 17.19 Gemini browser `gemini` (GUI, `[Internet]`) on `sdk/gemini`, TOFU certificates, ten default bookmarks from ROM; decisions in modules/apps/gemini.md "Gemini browser (17.19)". | ✅ | a: S, b: M, c1: M, c2: M, d: S |  |
| &nbsp;&nbsp;&nbsp;17.19a Kernel: SHA-256 certificate fingerprint in `ace_tls_info` (and Lua `ssl.info`). | plan: gemini-base | S |  |
| &nbsp;&nbsp;&nbsp;17.19b `sdk/gemini`: URLs, header, gemtext, known hosts, fetch; `/sys/tests/gemfetch`, `test_gemini.py`; needs 17.19a. | plan: gemini-base | M |  |
| &nbsp;&nbsp;&nbsp;17.19c1 `gemini` window: pages, navigation, status codes, Start menu; needs 17.19b. | plan: gemini-app | M |  |
| &nbsp;&nbsp;&nbsp;17.19c2 `gemini`: changed-certificate dialog, Page Info, Find, Save, images. | plan: gemini-app | M |  |
| &nbsp;&nbsp;&nbsp;17.19d `gemini`: bookmarks, 10 ROM defaults, `gemini://` links from gopherwin and web; needs 17.18a. | plan: gemini-app | S |  |
| 14.12 SSH server `sshd` (was 8.7): our own on the client's code (shared `programs/lib/ssh/`), Ed25519 key and password login, shell/exec, SFTP for `scp`/`sftp`; decisions in modules/kernel/networking.md "SSH server (14.12) planned". | ✅ | a: S, b1: M, b2: M, c: M, d: M, e: S |  |
| &nbsp;&nbsp;&nbsp;14.12a Shared SSH library `programs/lib/ssh/` (crypto, wire, packet layer out of `ssh_proto.c`); `ssh` unchanged. | plan: sshd-engine | S |  |
| &nbsp;&nbsp;&nbsp;14.12b1 Server engine: transport, server-side key exchange, host-key signing, OpenSSH key file format; host tests against the client engine. | plan: sshd-engine | M |  |
| &nbsp;&nbsp;&nbsp;14.12b2 Server engine: publickey and password login, session channel (pty, shell, exec, subsystem, exit status). | plan: sshd-engine | M |  |
| &nbsp;&nbsp;&nbsp;14.12c `sshd` program: poll loop, pty and pipe sessions, host key and `authorized_keys`, service entry, board tests from the Pi; `doc/user/apps/shell/sshd.md`. | plan: sshd | M |  |
| &nbsp;&nbsp;&nbsp;14.12d SFTP v3 engine, host-tested. | plan: sftp | M |  |
| &nbsp;&nbsp;&nbsp;14.12e SFTP in `sshd`; `scp`/`sftp` board tests. | plan: sftp | S |  |

### 18. Emulators

Each emulator goes in the Start menu's `[Emulators]` submenu (gui.md, "Start menu `[Emulators]`").

| Task | Planned | Effort | Model |
|---|:-:|---|---|
| 14.26 CP/M emulator `cpm` on RunCPM (vendored): A: read-only in `/sys/cpm/A` (CP/M tools + ten apps, compressed), B: on `/sd/cpm/B`. Decisions: cpm.md "CP/M emulator (14.26)". Split below. |  |  |  |
| &nbsp;&nbsp;&nbsp;14.26a Collect drive A:'s files (checked under RunCPM on the PC, set up for VT100) into `programs/sh/cpm/disk/`, measure plain and deflated size; stop for Andre's OK. | plan: cpm-measure | S |  |
| &nbsp;&nbsp;&nbsp;14.26b `cpm` program on RunCPM: console, drive table, B: on the SD, R/O A:, `cpm.t`, `doc/user/apps/shell/cpm.md` (first step is a smoke test). After 14.26a. | plan: cpm-emulator | M |  |
| &nbsp;&nbsp;&nbsp;14.26c A: in the ROM disk (`COMPRESS`), Start menu `[Emulators]`, tests and docs. After 14.26b and 16.61. | plan: cpm-rom-drive | S |  |
| 14.27 CHIP-8 emulator `chip8` (CHIP-8, SUPER-CHIP, XO-CHIP), on the game library, written by us; 10 games + the test suite in `/sys/chip8`. Decisions: chip8.md "CHIP-8 emulator (14.27)". Split below. | ✅ | a: S, b: M, c: M, d: S |  |
| &nbsp;&nbsp;&nbsp;14.27a Collect the ROMs (5 classics, 5 licensed homebrew, Timendus's test suite) into `programs/chip8/` with `SOURCES.md`; stop for Andre's OK. | plan: chip8-roms | S |  |
| &nbsp;&nbsp;&nbsp;14.27b Core interpreter (pure C, three variants, quirks), host-tested on the test-suite ROMs. After 14.27a. | plan: chip8-core | M |  |
| &nbsp;&nbsp;&nbsp;14.27c Front end on the game library: screen diff as rectangles, keypad, buzzer, options, `-t`, `chip8.t`, `doc/user/apps/gui/chip8.md`. After 14.27b. | plan: chip8-front | M |  |
| &nbsp;&nbsp;&nbsp;14.27d Picker, folder index `chip8.txt`, Start menu `[Emulators]`, Files opens `.ch8 .sc8 .xo8`. After 14.27c. | plan: chip8-picker | S |  |
| 14.28 Frotz (vendored core): window program `frotz` with our own Z-machine screen widget, text `dfrotz`, ~5 free stories in `/sys/zcode`, `[Emulators]` entry. Decisions: frotz.md "Frotz (14.28)". Split below. | ✅ | a: S, b: S, c: M, d: M, e: S, f: S |  |
| &nbsp;&nbsp;&nbsp;14.28a Collect the story files (Zork I if its MIT release has the story, IF Archive freeware) into `programs/zcode/` with `SOURCES.md`; stop for Andre's OK. | plan: frotz-stories | S |  |
| &nbsp;&nbsp;&nbsp;14.28b Vendor Frotz's core into `programs/lib/frotz/`, upstream's dumb front end as `dfrotz` (first step is a smoke test with sizes: stop), `dfrotz.t` with `czech.z5`, `doc/user/apps/shell/dfrotz.md`. After 14.28a. | plan: frotz-core | S |  |
| &nbsp;&nbsp;&nbsp;14.28c Z-machine screen widget `zscreen` (rewrapping history, upper grid, styles, scrollbar), host-tested, with a demo window. After 14.28b. | plan: frotz-screen | M |  |
| &nbsp;&nbsp;&nbsp;14.28d OS layer: `frotz STORY` plays in the window (input line, timed/single-key input, save/restore dialogs, menus, beeps), `doc/user/apps/gui/frotz.md`. After 14.28c. | plan: frotz-window | M |  |
| &nbsp;&nbsp;&nbsp;14.28e Picker, `zcode.txt` index, Start menu `[Emulators]`, Files opens `.z*`. After 14.28d. | plan: frotz-picker | S |  |
| &nbsp;&nbsp;&nbsp;14.28f Selection and copy/paste in the Frotz window. After 14.28d. | plan: frotz-copy | S |  |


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

The done tasks are in `TASKS_DONE.md` (repo root), under the same section headings.
