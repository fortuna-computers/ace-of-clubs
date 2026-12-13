# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`.claude/STATUS.md` says which milestone is current. Each section is a table: Task (its number written in the text, not a Markdown ordered list, whose numbers viewers hide or renumber), Planned (✅ linking to the plan file in `.claude/plans/`), Implemented (✅ when done or dropped) and Effort (S/M/L, set when a plan is written, left empty once implemented; split tasks as `a: M, b: L`); task numbers never change and tasks are never removed (one exception: the 2026-12-05 reorganization, see DECISIONS). Done tasks move to `.claude/DONE.md` under the same section heading (whole sections once all are done); open tasks stay here.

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
| 3.12 Mouse support in the terminal: mouse events reach terminal programs (e.g. xterm-style reporting escape sequences), plus selecting and pasting text. The card's terminal already does it (xterm mouse reporting, copy/paste: card repo `doc/modules/terminal.md`); left here: check that the reports reach programs through our TTY, and the scope. |  |  |  |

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
| 15.1 libvterm: port it (MIT, Paul Evans' library: a VT220/xterm escape-sequence parser and screen model) and make it available to programs (SDK library or built into `/sys`, to decide). Andre chose it, 2026-12-07; it is a new dependency, so confirm the version and how it is vendored when planning. Settled 2026-12-08: `sdk/vterm/`, release 0.3.3 unchanged, `ACE_VTERM` (DECISIONS "libvterm (15.1)"). Implemented: `sdk/vterm/`, `.claude/modules/apps/vterm.md`. | ✅ | ✅ |  |
| 15.2 A small host-side/board test or demo program that feeds escape sequences through it and dumps the screen, to prove the port before 8.12 and 9.3 depend on it. Host tests in `make test` and `/sys/tests/vtdump` + `vterm.t`. Implemented: `make test` (`test_vterm`), `vtdump`, `vterm.t`. | ✅ | ✅ |  |
| 15.3 Pseudo-terminals: a kernel pty (a second TTY backend whose other end is an fd for a program, with the full line discipline, termios, foreground group and window size on the slave side), so a terminal emulator can run `sh` as a child. Added 2026-12-08 (9.3 order: 15.1/15.2, then 15.3, then 9.3). Settled 2026-12-08: BSD `openpty()`, `TIOCSWINSZ`, Unix hang-up (DECISIONS "Pseudo-terminals (15.3)"). Implemented: `kernel/drivers/pty.h` (`tty_pty.c`), `kernel/file/file_pty.c`, `sdk/include/pty.h`, `/sys/tests/ptytest` + `pty.t`. | ✅ | ✅ |  |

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
| 8.12 SSH client. Planned 2026-12-11 (DECISIONS "SSH client (8.12)"): our own on Monocypher, modern subset only (curve25519-sha256, ssh-ed25519, chacha20-poly1305@openssh.com), password and keyboard-interactive login; no libvterm (bytes pass through like telnet). Split: 8.12a `getentropy` + crypto (`ssh-crypto.md`), 8.12b protocol engine + known_hosts (`ssh-proto.md`, after a), 8.12c the `ssh` program + board tests against a private sshd on the Pi (`ssh-client.md`, after b); 8.12d ed25519 key login (`$HOME/.ssh/id_ed25519`, OpenSSH format, unencrypted) and our own `ssh-keygen -t ed25519`, not planned. | ✅ |  | a: M, b: L, c: M |
| **Maybe, later** | | |  |
| 8.6 Remote access: telnet server and/or file transfer over HTTP. Also solves the bench problem (UART0 wired either to the graphics card or to the Pi/USB bridge). |  |  |  |
| 8.7 SSH server (or similar secure remote shell) for remote login; decide the library (needs approval as a new dependency) and how it relates to 8.6 telnet. |  |  |  |
| 8.15 Name resolution in detail: a resolver config file (DNS servers, maybe search domain and static host names, like `/etc/resolv.conf` and `/etc/hosts`) that the kernel's resolver reads, filled from DHCP by default and overwritable by the `wifi` command (8.2). Today the DNS server comes only from DHCP and nothing can change it. File format and location (own file vs `config` keys), and whether a hand-set server outlives a new DHCP lease, settled at the task. Moved to "maybe" 2026-12-06: DHCP's DNS is enough for now. |  |  |  |
| 8.16 `traceroute` (our own, on raw sockets: needs per-packet TTL and ICMP "time exceeded"). Moved out of 8.4, 2026-12-06. |  |  |  |

### 9. GUI → needs 9.0

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 9.0 Prerequisites: |  |  |  |
| &nbsp;&nbsp;&nbsp;9.0.1 Graphics card protocol module on top of `gpu` (info query, events, drawing commands, raw framebuffer blit); VSync pin (dropped 2026-12-06: not needed over SPI, `fc_swap` + `fc_echo` signals a flip; DECISIONS "Graphics card protocol module"). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.2 Keyboard/mouse input reaching the ESP32 as events (key down/up), and where it physically enters. Covered by 9.0.1, no code of its own (2026-12-07, DECISIONS "Input events (9.0.2)"): built when 9.0.1 is. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.3 Client ↔ window-manager IPC, on top of 6.3's mechanism. Everything through the WM (only it opens the card); queues `/wm` + two per client; `POLLHUP` on queues; a minimal `programs/wm` and `doc/wm.md` (DECISIONS "Window-manager IPC (9.0.3)"). Needs 9.0.1 built. | ✅ | ✅ |  |
| 9.1 Window manager: a full desktop on top of 9.0.3's WM (split 2026-12-07, DECISIONS "WM menu bar (9.1.1)"). |  |  |  |
| &nbsp;&nbsp;&nbsp;9.1.1 Menu bar at the top with the focused window's menus (sent as data, per window; separators, disabled, check marks, submenus, WM-handled shortcuts, F10), frames restyled to the card demo look, theme in `[wm]` config keys reloaded live (done 2026-12-07; plan `wm-menus.md` developed and deleted: commit message, `doc/wm.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.2 The bar's own parts: the Ace of Clubs icon opening the Start menu (launches programs), a clock and a Wi-Fi icon (red line when not connected) at the right; `ace_reboot`/`ace_halt` (done 2026-12-07; plan `wm-start.md` developed and deleted: commit message, `doc/wm.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.3 Window management: minimize, maximize, Alt+Tab, the list of windows (done 2026-12-07 except the title bar's double-click, which needs the card to report a click on a move zone; plan `wm-windows.md` developed and deleted: commit message, `doc/wm.md`). | ✅ | ✅ |  |
| 9.2 Widget library (GUI toolkit for client apps, `sdk/ui/`): retained mode, absolute positions, colors from the WM theme; one core subtask, then one per widget (2026-12-07, DECISIONS "Widget library (9.2)"). Used by 9.3–9.5 apps. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.1 Core: windows, widget objects (typed functions and callbacks outside, message procs inside; custom widgets are procs), `ui_run` built on `ui_fd`/`ui_dispatch`, fd watches and timers, drawing helpers, redraw on Expose and dirty widgets, mouse capture and hover, keyboard focus and Tab order, enabled/visible; WM side: `THEME_GET` and the `THEME_CHANGED` broadcast, `[ui]` theme keys. Needs the graphics card's clip rectangle (GUI command "set clip", proposed 0x9A, reset by set target; requested in the card project 2026-12-07; built there in 489959b) (done 2026-12-07; plan `ui-core.md` developed and deleted: commit message, `sdk/ui/ui.h`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.2 Label. Needs 9.2.1. (done 2026-12-07; plan `ui-label-button.md` developed and deleted: commit messages, `sdk/ui/ui.h`; also the generic text, size-0 fit, `UI_CHANGED`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.3 Button (default button on Enter, cancel on Esc). Needs 9.2.1. (done 2026-12-07; plan `ui-label-button.md` developed and deleted: commit message, `sdk/ui/ui.h`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.4 Check box and radio button (radio groups). Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-check-radio.md` developed and deleted: commit message, `sdk/ui/ui.h`; also `UI_MSG_TAB_STOP`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.5 Text field: single line, cursor, selection, password mode. Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-field.md` developed and deleted: commit message, `sdk/ui/ui.h`; buffer logic in `sdk/ui/ui_edit.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.6 Scrollbar. Needs 9.2.1. (done 2026-12-07; plan `ui-scroll-list.md` developed and deleted with 9.2.7: commit message, `sdk/ui/ui.h`, `sdk/ui/ui_scroll.c`; also `ui_widget_invalidate_rect`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.7 List box: single and multi selection, keyboard navigation. Needs 9.2.6. (done 2026-12-07; plan `ui-scroll-list.md` developed and deleted: commit message, `sdk/ui/ui.h`; rows in `sdk/ui/ui_items.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.8 Drop-down (combo box), in a card popup. Needs 9.2.7. (done 2026-12-07; plan `ui-dropdown.md` developed and deleted: commit message, `sdk/ui/ui.h`; popups in `sdk/ui/ui_popup.c`, drop-down in `sdk/ui/ui_dropdown.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.9 Popup (context) menu, with 9.1.1's menu item data (drawn by the WM: new MENU_POPUP request). Needs 9.2.1. (done 2026-12-07; plan `ui-popup-menu.md` developed and deleted: commit message, `doc/wm.md` "Popup menus", `sdk/ui/ui.h`; WM side in `programs/wm/wm_popupmenu.c`, library side in `sdk/ui/ui_context.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.10 Group box, image, progress bar. Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-group-image-progress.md` developed and deleted: commit message, `sdk/ui/ui.h`; `sdk/ui/ui_group.c`, `ui_image.c`, `ui_progress.c`, `ui_draw_clip` in `ui_paint.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.11 Text area: plain multi-line field (forms, notes, logs); the full editor is 9.8. Needs 9.2.6. (done 2026-12-07; plan `ui-area.md` developed and deleted: commit message, `sdk/ui/ui.h`; `sdk/ui/ui_area.c`, `ui_rows.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.12 Dialogs: modal windows, message box (OK/Cancel, Yes/No), input box. Needs 9.2.3, 9.2.5. Split in two: 9.2.12a modal windows (WM owners, protocol +1, `ui_dialog_*`) (done 2026-12-07, protocol 6; plan developed: commit message, `doc/wm.md` "Modal windows", `sdk/ui/ui.h`, `sdk/ui/ui_dialog.c`); 9.2.12b message box and input box (done 2026-12-08; plan developed: `sdk/ui/ui.h`, `sdk/ui/ui_msgbox.c`, `sdk/ui/ui_inputbox.c`, the commit message). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.13 Clipboard: text kept in the WM (`CLIP_SET`/`CLIP_GET`, type byte reserved, no broadcast), `ui_clip_*`, `wm clip`; copy/cut/paste in the text field and text area. Needs 9.2.5, 9.2.11. (done 2026-12-08, protocol 7; plan `ui-clip.md` developed and deleted: commit message, `doc/wm.md` "Clipboard", `sdk/ui/ui.h`; `programs/wm/wm_clip.c`, `sdk/ui/ui_clip.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.14 Lua binding: `ui.so` C module over the C API (objects with properties, the tree owns widgets, errors raise; DECISIONS "Lua ui binding (9.2.14)"). Needs the rest of 9.2. Split in two (2026-12-08): 9.2.14a standard widgets, windows, events, loop, timers, menus, dialogs, boxes, clipboard, plus a new C event `UI_DESTROYED` (plan `ui-lua.md`); 9.2.14b custom widgets, drawing, images, Lua demo, needs 9.2.14a (plan `ui-lua-custom.md`). | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.2.15 Double-click. The card already marks double clicks (card task 17.13, flags bit 5) and fortuna_client, the WM and `ui_mouse.double_click` pass them on; split in two (2026-12-08): 9.2.15a widgets: word select in the text field and text area (drag extends by words), UI_ACTIVATE on a list box row (plan `ui-double-click.md`); 9.2.15b title bar toggles maximize, needs a card change first (prompt `.claude/prompts/card-title-double-click.md`; plan `wm-title-double-click.md`). Needs 9.2.5. Asked by Andre 2026-12-07. | ✅ |  | a: S, b: S |
| &nbsp;&nbsp;&nbsp;9.2.16 Lua fd watches: `ui.watch(fd or socket, events, fn)` over `ui_watch_fd`, so `ui.run` also serves `posix` fds and LuaSocket sockets (left out of 9.2.14 by Andre, 2026-12-08; meanwhile scripts can poll `ui.fd()` themselves). Needs 9.2.14a. Plan `ui-lua-watch.md` (2026-12-08). | ✅ |  | S |
| &nbsp;&nbsp;&nbsp;9.2.17 Tree view: expandable/collapsible nodes (indented rows with +/- or arrow markers, lazy children on expand), single selection, keyboard navigation (arrows, Left/Right to collapse/expand, Enter to activate), scrollbar, `UI_ACTIVATE` on double-click (needs 9.2.15a). Built on the list box rows (`sdk/ui/ui_items.c`). Dependency of the file manager (9.9). Needs 9.2.7. Asked by Andre 2026-12-08. Planned 2026-12-11 (DECISIONS "Tree view (9.2.17)"): opaque node pointers, lazy children via `UI_EXPAND`, [+]/[-] boxes with Win95 dotted lines, an icon slot per node; own store, not `ui_items.c`. Split in three: 9.2.17a node store, pure (plan `tree-store.md`); 9.2.17b the widget, needs 9.2.17a and 9.2.15a (plan `tree-view.md`); 9.2.17c dotted lines and icons, needs 9.2.17b (plan `tree-lines.md`). | ✅ | | a: M, b: L, c: S |
| &nbsp;&nbsp;&nbsp;9.2.18 Markdown view widget: renders a Markdown text (headings, paragraphs, lists, code blocks, bold and italic, links, tables) in a scrollable area, for the viewer app (9.11) and the help navigator (9.12). Needs 9.2.6 (scrollbar); a parser is a new dependency, to confirm when planning. Added 2026-12-08. Planned 2026-12-11 (DECISIONS "Markdown view (9.2.18)"). Split in three: 9.2.18a document model (plan `md-doc.md`); 9.2.18b layout, needs a (plan `md-layout.md`); 9.2.18c the widget, needs b (plan `md-view.md`). | ✅ |  | a: M, b: L, c: M |
| &nbsp;&nbsp;&nbsp;9.2.18d Markdown view: text selection and copy (drag to select across styles, wrapped lines and tables; Ctrl+C, Edit and context menus, `ui_clip_*`). Needs 9.2.18c. Left out of 9.2.18 by Andre, 2026-12-11. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19 Code editor widget: multi-line editor for source code, for the text editor app (9.8) and scripts. Needs 9.2.6 (scrollbar), 9.2.11 (text area), 9.2.13 (clipboard). Added 2026-12-11. Split in three: 9.2.19a editing, 9.2.19b and 9.2.19c need a and are independent of each other. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19a Code editor: editing with focus on code (configurable TAB width and tabs or spaces, no wrap, horizontal scroll, line numbers, auto-indent, monospace font, selection, clipboard, undo/redo). Needs 9.2.11. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19b Code editor: syntax highlighting, first for Lua and Markdown (per-language rules; whether to use an existing library is a new dependency, to confirm when planning). Needs 9.2.19a. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19c Code editor: vi mode (basic navigation, modes, search; `:` commands such as `:w` and `:q` bubble up to the host as a callback/event). Needs 9.2.19a. |  |  |  |
| 9.3 GUI terminal (xterm-like; needs 15.1 and 15.3): a terminal widget in `sdk/ui` (`ui_term.h`, `ACE_UI_TERM`) and the `term` program on a pty (DECISIONS "GUI terminal (9.3)"). Split in two (2026-12-08). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3a Widget and `term`: drawing with the card terminal's colors and attributes, keys, cursor, resize, title, bell, exit/hang-up, Start menu entry. Needs 15.1/15.2, 15.3. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3b Scrollback (1000 lines), selection with copy-on-select into the one clipboard, middle-click and Ctrl+Shift+C/V, Edit and context menus, xterm mouse reporting (Shift overrides). Needs 9.3a. Implemented: `sdk/ui/term/ui_term_sb.c` (scrollback ring), `ui_term_sel.c` (selection), the widget and `term`'s Edit menu; host tests in `test_ui_term.c`. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3c Terminal settings in `term` itself (Andre, 2026-12-08: not in the Settings app): font and colors (`[term]` keys), from a menu in the terminal window. Needs 9.3a. |  |  |  |
| 9.4 Useful apps, in subtasks (2026-12-08; the file manager is its own task, 9.9). |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4a Wi-Fi config, started from the Wi-Fi icon (9.1.2): scan, pick a network, password, status, off; the GUI version of 8.2's `wifi`. Needs 9.2.5, 9.2.7, 9.2.12b. Implemented: `programs/wificonf/` (`/sys/wificonf`, opened by "Configure..." in the Wi-Fi drop-down, not in the Start menu; the drop-down's items are `wm_wifi_items` in `wm_status.c`, `start_open_app` in `wm_start.c`); host tests `test_wificonf.c`, `test_wm_start.c`; board `wificonf.t`. See `modules/apps/wificonf.md`. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.4b Calendar, started from the clock icon (9.1.2): month view, today marked, month steps (no year steps: Andre, 2026-12-08); uses the clock (7, 8). Plan `wm-calendar.md` (2026-12-08: the clock's drop-down itself, drawn by the WM; do after 9.4a). | ✅ |  | M |
| &nbsp;&nbsp;&nbsp;9.4c Programmer calculator: integer math in hex, decimal, octal and binary, bit operations, a display in each base. Needs 9.2.2, 9.2.3. Reworked 2026-12-08 (Andre): a dual calculator, Standard (pocket, `double`) and Programmer (8/16/32/64 bits, signed or unsigned, expressions with parentheses, HEX/DEC/OCT/BIN labels), switched from a View menu; Start menu submenu Accessories. Split in two, plans `calc-engine.md` (9.4c-a) and `calc-ui.md` (9.4c-b, after 9.4c-a). | ✅ |  | a: M, b: M |
| &nbsp;&nbsp;&nbsp;9.4d Notepad: a text area with open and save (file name through 9.2.12b), copy/paste (9.2.13). Needs 9.2.11, 9.2.12b, 9.2.13. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4e Simple games, first Solitaire, then Flappy Bird (both optional, as Andre suggested: pick them when planned). Key events (9.0.2) and timers (9.2.1). Needs 9.2.1. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4f Settings app `/sys/settings` (reworked 2026-12-08, Andre: DECISIONS "Settings app (9.4f)"): a category list of pages, Apply/Revert/Restore defaults. Terminal settings moved to `term` itself (9.3c). Needs 9.2.7, 9.2.5. Split in three: 9.4f-a window, page mechanism, Background and Appearance (theme files), plan `settings-appearance.md`; 9.4f-b Date & time and System pages, plan `settings-system.md` (after 9.4f-a); 9.4f-c Input page (keyboard layout, double-click time, pointer speed, key repeat), waits for the card change in `.claude/prompts/card-input-settings.md` (to paste into a card session). | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.4g Decide the Settings app's memory overview (PLAN session, Andre decides): where it lives (a "Memory" block on the System page of 9.4f-b, or its own page); what it shows (internal RAM and PSRAM used/free/largest block, use per process, refresh by timer); and the kernel interface that feeds it, since no call lets a program read memory use today (`mem_list_t` tracks bytes per process and kind; free space is only in the ESP-IDF heap; see `modules/kernel/memory.md`). Output: DECISIONS entry and a plan file; then update `plans/settings-system.md`. Needs 9.4f-a. |  |  |  |
| 9.5 Programming IDE (from the 3.4 editor; Lua first, C later). |  |  |  |
| 9.6 Boot into the GUI by default; a physical button enters kshell (idea: the DevKit's BOOT button, GPIO 0, costs no pin). Done 2026-12-08 (Andre's call): init starts `/sys/wm -s` by default (`[init] session`, `programs/init/init.c`). | ✅ | ✅ |  |
| 9.7 Desktop management: a program (and/or WM config) to control the WM desktop: set the background (color, image), and similar desktop settings (e.g. persisted through `config`, 7). Needs 9.1; needs a design pass on where the settings live and how a client tells the WM (extends 9.0.3 IPC). |  |  |  |
| 9.8 Multi-line editor widget: a larger task in several steps, base for a text editor, a programming editor (syntax highlighting later, free and vi modes) and maybe the GUI terminal. To be defined. Needs 9.2.11. |  |  |  |
| 9.9 File manager (GUI, Andre 2026-12-08: too large for 9.4): a tree view of the volumes and folders (`/sys`, `/sd`), with open, copy, move, rename, delete, new folder, and confirmation through 9.2.12b. Needs 9.2.17, 9.2.12b, 9.2.13. To be split into subtasks when planned. |  |  |  |
| 9.10 Pixel art editor (GUI, Andre 2026-12-08): draw and edit small pictures with a pixel grid, a 16-color palette, and a transparent color; save and load in the card's image format, FVB (4 bpp, uncompressed or RLE; spec in `../fortuna-graphics-card/doc/modules/images.md`), so a picture made here shows on the card unchanged. Palette, how the grid is drawn (a new widget or a program only), and the file dialogs to settle at planning. Needs 9.2.12. Added 2026-12-08. |  |  |  |
| 9.11 Markdown viewer app (GUI): opens a Markdown file (`/sys`, `/sd`) in a window with the 9.2.18 widget; Back/forward and a table of contents from the headings. Needs 9.2.12 (open dialog), 9.2.18. Added 2026-12-08. |  |  |  |
| 9.12 Help navigator (GUI): browses the system's help as Markdown (index of the programs and the shell, links between pages, search by name); the pages are the user documentation of 12.2. Needs 9.11, 9.2.18. Added 2026-12-08. |  |  |  |
| 9.13 Multiple virtual displays (virtual desktops): the WM keeps several desktops, each with its own windows; switch with keys (e.g. Ctrl+Alt+Left/Right) and from the bar, move a window to another desktop, and Alt+Tab and the window list show the current desktop. Open: how many, whether the Start menu and bar are shared, the protocol impact (clients see only their desktop's Expose/visibility), and whether it reuses minimize. Needs 9.1.3. Added 2026-12-11. |  |  |  |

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

