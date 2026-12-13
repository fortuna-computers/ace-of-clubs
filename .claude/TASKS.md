# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`.claude/STATUS.md` says which milestone is current. Each section is a table: Task (its number written in the text, not a Markdown ordered list, whose numbers viewers hide or renumber), Planned (✅ linking to the plan file in `.claude/plans/`), Implemented (✅ when done or dropped) and Effort (S/M/L, set when a plan is written, left empty once implemented; split tasks as `a: M, b: L`); task numbers never change and tasks are never removed (one exception: the 2026-12-05 reorganization, see DECISIONS). Done tasks move to `.claude/DONE.md` under the same section heading (whole sections once all are done); open tasks stay here.

Keep rows short (one or two lines: what, plan file, dependency). History, settled points and open questions go in the plan, the module file or `.claude/TASK_NOTES.md` (long original row texts, by task number; not read at session start).

Suggested path: `1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9`. 10 and 11 fit anywhere (11 waits for the audio kit); 13 follows 3.
kshell is frozen (DECISIONS 2026-12-05): bug fixes and only the small hooks other tasks need; anything that would grow it goes to the shell (3).
Track B (hardware) runs in parallel.
Decisions that need a full interview when reached: **9.0.3** (GUI IPC; interviewed and planned 2026-12-07).

## Track A: software

### 16. Bugs and improvements

Fixes and workflow improvements that don't belong to a milestone. Take them any time; they come before new milestone work when they unblock it.

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 16.1 Faster development tasks: `boot.t` stops listing `/sys/tests` whole; agents iterate without the board; plan size limit; a code map for the WM. Done (plan deleted). | ✅ | ✅ |  |
| 16.2 Bug: a label is not cleaned when its text changes, so the new text is drawn over the old one. A label must erase its area (background) before redrawing. Add a test that changes a label's text. |  | ✅ |  |

### 1. Housekeeping

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 1.5 Possible: Espressif QEMU to run the firmware without the board (needs OK for a new tool). First half of 14.4. |  |  |  |
| 1.6 exFAT: turn on `FF_FS_EXFAT` (64-bit sector numbers) so cards of 64 GB and up, formatted by a PC, can be read. |  |  |  |
| 1.7 Program folders: move the shell programs into `/sys/sh` and the graphic (window manager) programs into `/sys/wm`, and add both to the PATH. Which program is which, and where the PATH is set, to settle at planning; the move touches `programs/`, the ROM build (`kernel/main/rom.cmake`) and the SDK. Added 2026-12-08. |  |  |  |

### 3. Shell → needs 2

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 3.5 binutils, small: `readelf`/`nm`/`size`/`strings` (most of it is useful only with the C compiler, 14.2). |  |  |  |
| 3.10 MOTD and a `help` command for the shell: a message of the day shown when the shell starts (file location and content to settle at the task), and `help` listing the shell's builtins and the programs in `/sys`. |  |  |  |
| 3.11 Terminal scrollback: scroll back through earlier output (keys, e.g. Shift+PageUp/PageDown). Where the history lives (ESP32 or graphics card) and the key handling to settle at the task. |  |  |  |
| 3.12 Mouse support in the terminal: check that mouse reports reach programs through our TTY, and the scope. |  |  |  |

### 3.6 kshell back to a monitor

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 3.6 Move kshell's file commands to coreutils; kshell goes back to being a monitor. |  |  |  |

### 5. Lua C modules → needs 4

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 5.2 Later: Lua bindings for gpu, audio, i2c (→ needs 9.0, 10, 11). |  |  |  |

### 6. Processes, part 2 → needs 2

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 6.4 `poll()` on pipes, the TTY, message queues and sockets (→ needed by 8, 9.0.3). Done 2026-12-06: `poll`, `select`, Lua `posix.poll` (DECISIONS "poll and select"; `files.md`); sockets with 8.8 (a socket in the set: 10 ms steps). |  | ✅ |  |

### 15. Terminal emulation → needed by 8.12, 9.3

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 15.1 libvterm: port it (`sdk/vterm/`, release 0.3.3, `ACE_VTERM`). See `modules/apps/vterm.md`. | ✅ | ✅ |  |
| 15.2 A small host-side/board test or demo program that feeds escape sequences through it and dumps the screen, to prove the port before 8.12 and 9.3 depend on it. Host tests in `make test` and `/sys/tests/vtdump` + `vterm.t`. Implemented: `make test` (`test_vterm`), `vtdump`, `vterm.t`. | ✅ | ✅ |  |
| 15.3 Pseudo-terminals: a kernel pty so a terminal emulator can run `sh` as a child (`openpty`). See `modules/kernel/terminal.md`. | ✅ | ✅ |  |

### 8. Networking → needs 2.3 (fds), 6.4 (`poll`), 7 (config)
Listed in working order (reorganized 2026-12-06, DECISIONS); numbers stay as first given.

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| **Step 1, getting online** | | |  |
| 8.1 Wi-Fi in the kernel: station mode, DHCP, DNS, connect at boot, reconnect when the link drops; `<ace/wifi.h>` and Lua `ace.wifi_*` (done 2026-12-06, `networking.md`). |  | ✅ |  |
| 8.8 Sockets for programs: a socket file kind, the BSD socket API in the SDK, `getaddrinfo` (done 2026-12-06, `networking.md`). | ✅ | ✅ |  |
| 8.2 `wifi` command: scan, set network and password, status (with MAC, IP, netmask, gateway, DNS: it stands in for `ifconfig`), off (terminal; GUI version in 9.3). | ✅ | ✅ |  |
| 8.14 `ping` (ICMP raw socket): the first end-to-end test. Our own, not toybox (DECISIONS 2026-12-06). | ✅ | ✅ |  |
| 8.13 Lua `socket` module: LuaSocket ported (DECISIONS 2026-12-06) → needs 8.8. | ✅ | ✅ |  |
| **Step 2** | | |  |
| 8.4 netutils, our own: `nc` (netcat) and `host` (DNS lookup). `ifconfig` dropped (`wifi status` shows the addresses), `traceroute` moved to 8.16 (DECISIONS 2026-12-06 "netutils (8.4)"). | ✅ | ✅ |  |
| **Step 3** | | |  |
| 8.3 NTP (ESP-IDF's `esp_sntp`) to correct the DS1307's drift. | ✅ | ✅ |  |
| **Step 4** | | |  |
| 8.9 `telnet` client (our own; DECISIONS 2026-12-06 "telnet client (8.9)"). | ✅ | ✅ |  |
| **Step 5** | | |  |
| 8.5 curl-like `fetch`, plain HTTP. | ✅ | ✅ |  |
| 8.10 gopher client (our own, full-screen; DECISIONS 2026-12-06 "gopher client (8.10)"). | ✅ | ✅ |  |
| **Step 6, encryption** | | |  |
| 8.11 TLS for programs (mbedTLS, part of ESP-IDF, through the SDK); HTTPS in `fetch`. | ✅ | ✅ |  |
| 8.17 Lua `ssl` module: a LuaSec-compatible subset (`ssl.wrap`, `dohandshake`, `ssl.https`) over `<ace/tls.h>` → needs 8.11, 8.13 (split out of 8.11, 2026-12-06). | ✅ | ✅ |  |
| 8.12 SSH client on Monocypher, modern subset only (DECISIONS "SSH client (8.12)"). Split: 8.12a `getentropy` + crypto (`ssh-crypto.md`), 8.12b protocol + known_hosts (`ssh-proto.md`), 8.12c the `ssh` program + board tests (`ssh-client.md`); 8.12d key login and `ssh-keygen`, not planned. | ✅ |  | a: M, b: L, c: M |
| **Maybe, later** | | |  |
| 8.6 Remote access: telnet server and/or file transfer over HTTP. Also solves the bench problem (UART0 wired either to the graphics card or to the Pi/USB bridge). |  |  |  |
| 8.7 SSH server (or similar secure remote shell) for remote login; decide the library (needs approval as a new dependency) and how it relates to 8.6 telnet. |  |  |  |
| 8.15 Name resolution in detail: a resolver config file read by the kernel's resolver, filled from DHCP, overwritable by `wifi` (8.2). "Maybe" since 2026-12-06. |  |  |  |
| 8.16 `traceroute` (our own, on raw sockets: needs per-packet TTL and ICMP "time exceeded"). Moved out of 8.4, 2026-12-06. |  |  |  |

### 9. GUI → needs 9.0

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 9.0 Prerequisites: |  |  |  |
| &nbsp;&nbsp;&nbsp;9.0.1 Graphics card protocol module on top of `gpu` (info query, events, drawing commands, raw framebuffer blit); VSync pin (dropped 2026-12-06: not needed over SPI, `fc_swap` + `fc_echo` signals a flip; DECISIONS "Graphics card protocol module"). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.2 Keyboard/mouse input reaching the ESP32 as events (key down/up), and where it physically enters. Covered by 9.0.1, no code of its own (2026-12-07, DECISIONS "Input events (9.0.2)"): built when 9.0.1 is. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.3 Client ↔ window-manager IPC, on top of 6.3's mechanism. Everything through the WM (only it opens the card); queues `/wm` + two per client; `POLLHUP` on queues; a minimal `programs/wm` and `doc/wm.md` (DECISIONS "Window-manager IPC (9.0.3)"). Needs 9.0.1 built. | ✅ | ✅ |  |
| 9.1 Window manager: a full desktop on top of 9.0.3's WM (split 2026-12-07, DECISIONS "WM menu bar (9.1.1)"). |  |  |  |
| &nbsp;&nbsp;&nbsp;9.1.1 Menu bar at the top with the focused window's menus, frames restyled, theme in `[wm]` keys (done 2026-12-07; `doc/wm.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.2 The bar's own parts: the Ace of Clubs icon opening the Start menu (launches programs), a clock and a Wi-Fi icon (red line when not connected) at the right; `ace_reboot`/`ace_halt` (done 2026-12-07; plan `wm-start.md` developed and deleted: commit message, `doc/wm.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.3 Window management: minimize, maximize, Alt+Tab, the list of windows (done 2026-12-07 except the title bar's double-click, which needs the card to report a click on a move zone; plan `wm-windows.md` developed and deleted: commit message, `doc/wm.md`). | ✅ | ✅ |  |
| 9.2 Widget library (GUI toolkit for client apps, `sdk/ui/`): retained mode, absolute positions, colors from the WM theme; one core subtask, then one per widget (2026-12-07, DECISIONS "Widget library (9.2)"). Used by 9.3–9.5 apps. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.1 Core: windows, widget objects, `ui_run`, fd watches and timers, drawing helpers, focus, theme (done 2026-12-07; `sdk/ui/ui.h`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.2 Label. Needs 9.2.1. (done 2026-12-07; plan `ui-label-button.md` developed and deleted: commit messages, `sdk/ui/ui.h`; also the generic text, size-0 fit, `UI_CHANGED`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.3 Button (default button on Enter, cancel on Esc). Needs 9.2.1. (done 2026-12-07; plan `ui-label-button.md` developed and deleted: commit message, `sdk/ui/ui.h`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.4 Check box and radio button (radio groups). Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-check-radio.md` developed and deleted: commit message, `sdk/ui/ui.h`; also `UI_MSG_TAB_STOP`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.5 Text field: single line, cursor, selection, password mode. Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-field.md` developed and deleted: commit message, `sdk/ui/ui.h`; buffer logic in `sdk/ui/ui_edit.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.6 Scrollbar. Needs 9.2.1. (done 2026-12-07; plan `ui-scroll-list.md` developed and deleted with 9.2.7: commit message, `sdk/ui/ui.h`, `sdk/ui/ui_scroll.c`; also `ui_widget_invalidate_rect`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.7 List box: single and multi selection, keyboard navigation. Needs 9.2.6. (done 2026-12-07; plan `ui-scroll-list.md` developed and deleted: commit message, `sdk/ui/ui.h`; rows in `sdk/ui/ui_items.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.8 Drop-down (combo box), in a card popup. Needs 9.2.7. (done 2026-12-07; plan `ui-dropdown.md` developed and deleted: commit message, `sdk/ui/ui.h`; popups in `sdk/ui/ui_popup.c`, drop-down in `sdk/ui/ui_dropdown.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.9 Popup (context) menu (done 2026-12-07; `doc/wm.md` "Popup menus", `sdk/ui/ui_context.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.10 Group box, image, progress bar. Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-group-image-progress.md` developed and deleted: commit message, `sdk/ui/ui.h`; `sdk/ui/ui_group.c`, `ui_image.c`, `ui_progress.c`, `ui_draw_clip` in `ui_paint.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.11 Text area: plain multi-line field (forms, notes, logs); the full editor is 9.8. Needs 9.2.6. (done 2026-12-07; plan `ui-area.md` developed and deleted: commit message, `sdk/ui/ui.h`; `sdk/ui/ui_area.c`, `ui_rows.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.12 Dialogs: 9.2.12a modal windows, 9.2.12b message box and input box (done 2026-12-07/08; `doc/wm.md` "Modal windows", `sdk/ui/ui_dialog.c`, `ui_msgbox.c`, `ui_inputbox.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.13 Clipboard in the WM, `ui_clip_*`, copy/cut/paste in text widgets (done 2026-12-08; `doc/wm.md` "Clipboard", `sdk/ui/ui_clip.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.14 Lua binding: `ui.so` over the C API (DECISIONS "Lua ui binding (9.2.14)"). Split: 9.2.14a standard widgets and loop (`ui-lua.md`); 9.2.14b custom widgets, drawing, demo (`ui-lua-custom.md`, after a). | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.2.15 Double-click. 9.2.15a word select and `UI_ACTIVATE` on list rows (`ui-double-click.md`); 9.2.15b title bar toggles maximize, needs a card change first (`wm-title-double-click.md`). | ✅ |  | a: S, b: S |
| &nbsp;&nbsp;&nbsp;9.2.16 Lua fd watches: `ui.watch(fd or socket, events, fn)` over `ui_watch_fd`, so `ui.run` also serves `posix` fds and LuaSocket sockets (left out of 9.2.14 by Andre, 2026-12-08; meanwhile scripts can poll `ui.fd()` themselves). Needs 9.2.14a. Plan `ui-lua-watch.md` (2026-12-08). | ✅ |  | S |
| &nbsp;&nbsp;&nbsp;9.2.17 Tree view with lazy children, icons and dotted lines (DECISIONS "Tree view (9.2.17)"), for the file manager (9.9). Split: 9.2.17a node store (`tree-store.md`); 9.2.17b widget, needs a and 9.2.15a (`tree-view.md`); 9.2.17c lines and icons (`tree-lines.md`). | ✅ | | a: M, b: L, c: S |
| &nbsp;&nbsp;&nbsp;9.2.18 Markdown view widget, for the viewer (9.11) and help (9.12) (DECISIONS "Markdown view (9.2.18)"). Split: 9.2.18a document model (`md-doc.md`); 9.2.18b layout (`md-layout.md`); 9.2.18c widget (`md-view.md`). | ✅ |  | a: M, b: L, c: M |
| &nbsp;&nbsp;&nbsp;9.2.18d Markdown view: text selection and copy (drag to select across styles, wrapped lines and tables; Ctrl+C, Edit and context menus, `ui_clip_*`). Needs 9.2.18c. Left out of 9.2.18 by Andre, 2026-12-11. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19 Code editor widget: multi-line editor for source code, for the text editor app (9.8) and scripts. Needs 9.2.6 (scrollbar), 9.2.11 (text area), 9.2.13 (clipboard). Added 2026-12-11. Split in three: 9.2.19a editing, 9.2.19b and 9.2.19c need a and are independent of each other. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19a Code editor: editing with focus on code (configurable TAB width and tabs or spaces, no wrap, horizontal scroll, line numbers, auto-indent, monospace font, selection, clipboard, undo/redo). Needs 9.2.11. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19b Code editor: syntax highlighting, first for Lua and Markdown (per-language rules; whether to use an existing library is a new dependency, to confirm when planning). Needs 9.2.19a. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19c Code editor: vi mode (basic navigation, modes, search; `:` commands such as `:w` and `:q` bubble up to the host as a callback/event). Needs 9.2.19a. |  |  |  |
| 9.3 GUI terminal (xterm-like; needs 15.1 and 15.3): a terminal widget in `sdk/ui` (`ui_term.h`, `ACE_UI_TERM`) and the `term` program on a pty (DECISIONS "GUI terminal (9.3)"). Split in two (2026-12-08). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3a Widget and `term`: drawing with the card terminal's colors and attributes, keys, cursor, resize, title, bell, exit/hang-up, Start menu entry. Needs 15.1/15.2, 15.3. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3b Scrollback, selection with copy-on-select, mouse reports (done; `sdk/ui/term/`, `modules/apps/ui.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3c Terminal settings in `term` itself (Andre, 2026-12-08: not in the Settings app): font and colors (`[term]` keys), from a menu in the terminal window. Needs 9.3a. |  |  |  |
| 9.4 Useful apps, in subtasks (2026-12-08; the file manager is its own task, 9.9). |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4a Wi-Fi config app `/sys/wificonf` (done; `modules/apps/wificonf.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.4b Calendar, started from the clock icon (9.1.2): month view, today marked, month steps (no year steps: Andre, 2026-12-08); uses the clock (7, 8). Plan `wm-calendar.md` (2026-12-08: the clock's drop-down itself, drawn by the WM; do after 9.4a). | ✅ |  | M |
| &nbsp;&nbsp;&nbsp;9.4c Calculator: Standard and Programmer modes (Reworked 2026-12-08). Split: 9.4c-a engine (`calc-engine.md`); 9.4c-b UI (`calc-ui.md`, after a). | ✅ |  | a: M, b: M |
| &nbsp;&nbsp;&nbsp;9.4d Notepad: a text area with open and save (file name through 9.2.12b), copy/paste (9.2.13). Needs 9.2.11, 9.2.12b, 9.2.13. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4e Simple games, first Solitaire, then Flappy Bird (both optional, as Andre suggested: pick them when planned). Key events (9.0.2) and timers (9.2.1). Needs 9.2.1. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4f Settings app `/sys/settings` (DECISIONS "Settings app (9.4f)"). Split: 9.4f-a window, Background and Appearance (`settings-appearance.md`); 9.4f-b Date & time and System (`settings-system.md`); 9.4f-c Input page, waits for a card change (`prompts/card-input-settings.md`). | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.4g Decide the Settings app's memory overview (PLAN session): where it lives, what it shows, the kernel interface. Needs 9.4f-a. |  |  |  |
| 9.5 Programming IDE (from the 3.4 editor; Lua first, C later). |  |  |  |
| 9.6 Boot into the GUI by default; a physical button enters kshell (idea: the DevKit's BOOT button, GPIO 0, costs no pin). Done 2026-12-08 (Andre's call): init starts `/sys/wm -s` by default (`[init] session`, `programs/init/init.c`). | ✅ | ✅ |  |
| 9.7 Desktop management: a program (and/or WM config) to control the WM desktop: set the background (color, image), and similar desktop settings (e.g. persisted through `config`, 7). Needs 9.1; needs a design pass on where the settings live and how a client tells the WM (extends 9.0.3 IPC). |  |  |  |
| 9.8 Multi-line editor widget: a larger task in several steps, base for a text editor, a programming editor (syntax highlighting later, free and vi modes) and maybe the GUI terminal. To be defined. Needs 9.2.11. |  |  |  |
| 9.9 File manager (GUI, Andre 2026-12-08: too large for 9.4): a tree view of the volumes and folders (`/sys`, `/sd`), with open, copy, move, rename, delete, new folder, and confirmation through 9.2.12b. Needs 9.2.17, 9.2.12b, 9.2.13. To be split into subtasks when planned. |  |  |  |
| 9.10 Pixel art editor: draw small pictures, 16-color palette, save as FVB (card image format). Needs 9.2.12. |  |  |  |
| 9.11 Markdown viewer app (GUI): opens a Markdown file (`/sys`, `/sd`) in a window with the 9.2.18 widget; Back/forward and a table of contents from the headings. Needs 9.2.12 (open dialog), 9.2.18. Added 2026-12-08. |  |  |  |
| 9.12 Help navigator (GUI): browses the system's help as Markdown (index of the programs and the shell, links between pages, search by name); the pages are the user documentation of 12.2. Needs 9.11, 9.2.18. Added 2026-12-08. |  |  |  |
| 9.13 Multiple virtual displays (virtual desktops) in the WM. Needs 9.1.3. |  |  |  |

### 10. I2C API (anytime after 2)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 10.1 The DS1307 already shares the bus (GPIO 8/9): programs need a shared, locked bus. Done 2026-12-06: `drivers/i2c`, `<ace/i2c.h>`, the `i2c` command (`drivers.md` "I2C bus driver"). |  | ✅ |  |
| 10.2 Maybe broader "external I/O": GPIO + I2C (+ SPI?) on an expansion header. |  |  |  |

### 11. Audio (when the kit arrives)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 11.1 Wire the Lonely Binary I2S kit (wiring in DECISIONS.md and `.claude/modules/kernel/drivers.md`); check the amp's L/R pad. |  |  |  |
| 11.2 I2S driver, speaker on/off. |  |  |  |
| 11.3 Audio API for programs (a device fd if 2.3 exists). |  |  |  |
| 11.4 `play file.wav`; then a small synth/tracker demo. |  |  |  |

### 12. Project webpage

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 12.1 A placeholder anytime; the real page after 9.3, when there are screenshots. |  |  |  |
| 12.2 Full user and programmer documentation: a user guide (system, shell, programs, the GUI) and a programmer guide (SDK, syscalls, building programs), written as Markdown files in `/sys` for the help navigator (9.12) and for the webpage. Needs 9.12 for the in-system part; the writing itself can start earlier. Added 2026-12-08. |  |  |  |

### 14. Far future

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 14.1 GUI polish: proportional fonts. |  |  |  |
| 14.2 C compiler (+ the rest of binutils). |  |  |  |
| 14.3 Simple browser → needs 8.5, 9. |  |  |  |
| 14.4 Ace of Clubs emulator on the PC → needs 4 and a stable 9.0.1. Two halves: the ESP32 side (Espressif QEMU, could come early, see 1.5) and the graphics card side (an SDL program speaking our GPU protocol). |  |  |  |
| 14.5 Parallel (or QSPI) link to the graphics card. Not in this board's version (no pins: only 1, 38, 39, 47 are free); for a future board. |  |  |  |
| 14.6 Port DOOM (doomgeneric; WAD on the SD card) → needs 4.2, 9.0.1 (framebuffer blit), 9.0.2 (key events), 11 (optional), and a faster link (a 64 KB frame takes ~0.4 s at today's 1.2 MHz SPI). |  |  |  |
| 14.7 Firmware update from the SD card or the network (needs two app partitions). |  |  |  |
| 14.8 Games and demos showing graphics + audio. |  |  |  |
| 14.9 Shared libraries for programs (`loader.md`, open questions). |  |  |  |

## Track B: hardware (Andre)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| B1 Freeze the pin budget: kshell button, I2C/GPIO expansion header (VSync dropped with 9.0.1's plan, 2026-12-06). Free today: GPIO 1, 39, 47 (38 is BEEP). |  |  |  |
| B2 Schematic → needs B1. |  |  |  |

