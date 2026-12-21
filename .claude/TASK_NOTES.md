# Task notes

Full original descriptions of the `TASKS.md` rows that were shortened (2026-12-12): the history, settled points and open questions that used to sit in the table. Not read at session start: grep the task number (`grep -n -A1 '^## 9.2.17' .claude/TASK_NOTES.md`). The current plan or module file is the source of truth for a task; this file is where the row's own words went.

## 15.1

15.1 libvterm: port it (MIT, Paul Evans' library: a VT220/xterm escape-sequence parser and screen model) and make it available to programs (SDK library or built into `/sys`, to decide). Andre chose it, 2026-12-07; it is a new dependency, so confirm the version and how it is vendored when planning. Settled 2026-12-08: `sdk/vterm/`, release 0.3.3 unchanged, `ACE_VTERM` (DECISIONS "libvterm (15.1)"). Implemented: `sdk/vterm/`, `.claude/modules/apps/vterm.md`.

## 15.3

15.3 Pseudo-terminals: a kernel pty (a second TTY backend whose other end is an fd for a program, with the full line discipline, termios, foreground group and window size on the slave side), so a terminal emulator can run `sh` as a child. Added 2026-12-08 (9.3 order: 15.1/15.2, then 15.3, then 9.3). Settled 2026-12-08: BSD `openpty()`, `TIOCSWINSZ`, Unix hang-up (DECISIONS "Pseudo-terminals (15.3)"). Implemented: `kernel/drivers/pty.h` (`tty_pty.c`), `kernel/file/file_pty.c`, `sdk/include/pty.h`, `/sys/tests/ptytest` + `pty.t`.

## 8.12

8.12 SSH client. Planned 2026-12-11 (DECISIONS "SSH client (8.12)"): our own on Monocypher, modern subset only (curve25519-sha256, ssh-ed25519, chacha20-poly1305@openssh.com), password and keyboard-interactive login; no libvterm (bytes pass through like telnet). Split: 8.12a `getentropy` + crypto (`ssh-crypto.md`), 8.12b protocol engine + known_hosts (`ssh-proto.md`, after a), 8.12c the `ssh` program + board tests against a private sshd on the Pi ([`ssh-client.md`](plans/ssh-client.md), after b); 8.12d ed25519 key login (`$HOME/.ssh/id_ed25519`, OpenSSH format, unencrypted) and our own `ssh-keygen -t ed25519`, not planned.

## 8.15

8.15 Name resolution in detail: a resolver config file (DNS servers, maybe search domain and static host names, like `/etc/resolv.conf` and `/etc/hosts`) that the kernel's resolver reads, filled from DHCP by default and overwritable by the `wifi` command (8.2). Today the DNS server comes only from DHCP and nothing can change it. File format and location (own file vs `config` keys), and whether a hand-set server outlives a new DHCP lease, settled at the task. Moved to "maybe" 2026-12-06: DHCP's DNS is enough for now.

## 9.1.1

9.1.1 Menu bar at the top with the focused window's menus (sent as data, per window; separators, disabled, check marks, submenus, WM-handled shortcuts, F10), frames restyled to the card demo look, theme in `[wm]` config keys reloaded live (done 2026-12-07; plan `wm-menus.md` developed and deleted: commit message, `doc/wm.md`).

## 9.2.1

9.2.1 Core: windows, widget objects (typed functions and callbacks outside, message procs inside; custom widgets are procs), `ui_run` built on `ui_fd`/`ui_dispatch`, fd watches and timers, drawing helpers, redraw on Expose and dirty widgets, mouse capture and hover, keyboard focus and Tab order, enabled/visible; WM side: `THEME_GET` and the `THEME_CHANGED` broadcast, `[ui]` theme keys. Needs the graphics card's clip rectangle (GUI command "set clip", proposed 0x9A, reset by set target; requested in the card project 2026-12-07; built there in 489959b) (done 2026-12-07; plan `ui-core.md` developed and deleted: commit message, `sdk/ui/ui.h`).

## 9.2.9

9.2.9 Popup (context) menu, with 9.1.1's menu item data (drawn by the WM: new MENU_POPUP request). Needs 9.2.1. (done 2026-12-07; plan `ui-popup-menu.md` developed and deleted: commit message, `doc/wm.md` "Popup menus", `sdk/ui/ui.h`; WM side in `programs/wm/wm_popupmenu.c`, library side in `sdk/ui/ui_context.c`).

## 9.2.12

9.2.12 Dialogs: modal windows, message box (OK/Cancel, Yes/No), input box. Needs 9.2.3, 9.2.5. Split in two: 9.2.12a modal windows (WM owners, protocol +1, `ui_dialog_*`) (done 2026-12-07, protocol 6; plan developed: commit message, `doc/wm.md` "Modal windows", `sdk/ui/ui.h`, `sdk/ui/ui_dialog.c`); 9.2.12b message box and input box (done 2026-12-08; plan developed: `sdk/ui/ui.h`, `sdk/ui/ui_msgbox.c`, `sdk/ui/ui_inputbox.c`, the commit message).

## 9.2.13

9.2.13 Clipboard: text kept in the WM (`CLIP_SET`/`CLIP_GET`, type byte reserved, no broadcast), `ui_clip_*`, `wm clip`; copy/cut/paste in the text field and text area. Needs 9.2.5, 9.2.11. (done 2026-12-08, protocol 7; plan `ui-clip.md` developed and deleted: commit message, `doc/wm.md` "Clipboard", `sdk/ui/ui.h`; `programs/wm/wm_clip.c`, `sdk/ui/ui_clip.c`).

## 9.2.14

9.2.14 Lua binding: `ui.so` C module over the C API (objects with properties, the tree owns widgets, errors raise; DECISIONS "Lua ui binding (9.2.14)"). Needs the rest of 9.2. Split in two (2026-12-08): 9.2.14a standard widgets, windows, events, loop, timers, menus, dialogs, boxes, clipboard, plus a new C event `UI_DESTROYED` (plan `ui-lua.md`); 9.2.14b custom widgets, drawing, images, Lua demo, needs 9.2.14a (plan `ui-lua-custom.md`).

## 9.2.15

9.2.15 Double-click. The card already marks double clicks (card task 17.13, flags bit 5) and fortuna_client, the WM and `ui_mouse.double_click` pass them on; split in two (2026-12-08): 9.2.15a widgets: word select in the text field and text area (drag extends by words), UI_ACTIVATE on a list box row (plan `ui-double-click.md`); 9.2.15b title bar toggles maximize, needs a card change first (prompt `git show 3ff2db9:doc/card-prompts/card-title-double-click.md`; plan `wm-title-double-click.md`). Needs 9.2.5. Asked by Andre 2026-12-07.

## 9.2.17

9.2.17 Tree view: expandable/collapsible nodes (indented rows with +/- or arrow markers, lazy children on expand), single selection, keyboard navigation (arrows, Left/Right to collapse/expand, Enter to activate), scrollbar, `UI_ACTIVATE` on double-click (needs 9.2.15a). Built on the list box rows (`sdk/ui/ui_items.c`). Dependency of the file manager (9.9). Needs 9.2.7. Asked by Andre 2026-12-08. Planned 2026-12-11 (DECISIONS "Tree view (9.2.17)"): opaque node pointers, lazy children via `UI_EXPAND`, [+]/[-] boxes with Win95 dotted lines, an icon slot per node; own store, not `ui_items.c`. Split in three: 9.2.17a node store, pure (plan `tree-store.md`); 9.2.17b the widget, needs 9.2.17a and 9.2.15a (plan `tree-view.md`); 9.2.17c dotted lines and icons, needs 9.2.17b (plan `tree-lines.md`).

## 9.2.18

9.2.18 Markdown view widget: renders a Markdown text (headings, paragraphs, lists, code blocks, bold and italic, links, tables) in a scrollable area, for the viewer app (9.11) and the help navigator (9.12). Needs 9.2.6 (scrollbar); a parser is a new dependency, to confirm when planning. Added 2026-12-08. Planned 2026-12-11 (DECISIONS "Markdown view (9.2.18)"). Split in three: 9.2.18a document model (plan `md-doc.md`); 9.2.18b layout, needs a (plan `md-layout.md`); 9.2.18c the widget, needs b (plan `md-view.md`).

## 9.3b

9.3b Scrollback (1000 lines), selection with copy-on-select into the one clipboard, middle-click and Ctrl+Shift+C/V, Edit and context menus, xterm mouse reporting (Shift overrides). Needs 9.3a. Implemented: `sdk/ui/term/ui_term_sb.c` (scrollback ring), `ui_term_sel.c` (selection), the widget and `term`'s Edit menu; host tests in `test_ui_term.c`.

## 9.4a

9.4a Wi-Fi config, started from the Wi-Fi icon (9.1.2): scan, pick a network, password, status, off; the GUI version of 8.2's `wifi`. Needs 9.2.5, 9.2.7, 9.2.12b. Implemented: `programs/wificonf/` (`/sys/wificonf`, opened by "Configure..." in the Wi-Fi drop-down, not in the Start menu; the drop-down's items are `wm_wifi_items` in `wm_status.c`, `start_open_app` in `wm_start.c`); host tests `test_wificonf.c`, `test_wm_start.c`; board `wificonf.t`. See `modules/apps/wificonf.md`.

## 9.4c

9.4c Programmer calculator: integer math in hex, decimal, octal and binary, bit operations, a display in each base. Needs 9.2.2, 9.2.3. Reworked 2026-12-08 (Andre): a dual calculator, Standard (pocket, `double`) and Programmer (8/16/32/64 bits, signed or unsigned, expressions with parentheses, HEX/DEC/OCT/BIN labels), switched from a View menu; Start menu submenu Accessories. Split in two, plans `calc-engine.md` (9.4c-a) and `calc-ui.md` (9.4c-b, after 9.4c-a).

## 9.4f

9.4f Settings app `/sys/settings` (reworked 2026-12-08, Andre: DECISIONS "Settings app (9.4f)"): a category list of pages, Apply/Revert/Restore defaults. Terminal settings moved to `term` itself (9.3c). Needs 9.2.7, 9.2.5. Split in three: 9.4f-a window, page mechanism, Background and Appearance (theme files), plan `settings-appearance.md`; 9.4f-b Date & time and System pages, plan `settings-system.md` (after 9.4f-a); 9.4f-c Input page: keyboard layout only (2026-12-14, Andre dropped double-click time, pointer speed and key repeat), dropped 2026-12-17 (Andre: the layout is chosen on the graphics card itself).

## 9.4g

9.4g Decide the Settings app's memory overview (PLAN session, Andre decides): where it lives (a "Memory" block on the System page of 9.4f-b, or its own page); what it shows (internal RAM and PSRAM used/free/largest block, use per process, refresh by timer); and the kernel interface that feeds it, since no call lets a program read memory use today (`mem_list_t` tracks bytes per process and kind; free space is only in the ESP-IDF heap; see `modules/kernel/memory.md`). Output: DECISIONS entry and a plan file; then update `plans/settings-system.md`. Needs 9.4f-a.

Planned 2026-12-13, widened by Andre to memory and processes with Kill: settings.md DECISIONS "Processes page and ace_mem_info (9.4g)"; the note about `settings-system.md` is superseded.

## 9.10

9.10 Pixel art editor (GUI, Andre 2026-12-08): draw and edit small pictures with a pixel grid, a 16-color palette, and a transparent color; save and load in the card's image format, FVB (4 bpp, uncompressed or RLE; spec in `../fortuna-graphics-card/doc/modules/images.md`), so a picture made here shows on the card unchanged. Palette, how the grid is drawn (a new widget or a program only), and the file dialogs to settle at planning. Needs 9.2.12. Added 2026-12-08.

## 9.14

9.14 Multiple virtual displays (virtual desktops): the WM keeps several desktops, each with its own windows; switch with keys (e.g. Ctrl+Alt+Left/Right) and from the bar, move a window to another desktop, and Alt+Tab and the window list show the current desktop. Open: how many, whether the Start menu and bar are shared, the protocol impact (clients see only their desktop's Expose/visibility), and whether it reuses minimize. Needs 9.1.3. Added 2026-12-11.

## 16.1

16.1 Faster development tasks: `boot.t` stops listing `/sys/tests` whole; agents iterate without the board; plan size limit; a code map for the WM. Done (plan deleted).

## 16.2

16.2 Bug: a label is not cleaned when its text changes, so the new text is drawn over the old one. A label must erase its area (background) before redrawing. Add a test that changes a label's text.

## 1.5

1.5 Possible: Espressif QEMU to run the firmware without the board (needs OK for a new tool). First half of 14.4.

## 1.7

1.7 Program folders: move the shell programs into `/sys/sh` and the graphic (window manager) programs into `/sys/wm`, and add both to the PATH. Which program is which, and where the PATH is set, to settle at planning; the move touches `programs/`, the ROM build (`kernel/main/rom.cmake`) and the SDK. Added 2026-12-08.

## 3.5

3.5 binutils, small: `readelf`/`nm`/`size`/`strings` (most of it is useful only with the C compiler, 14.2).

## 3.10

3.10 MOTD and a `help` command for the shell: a message of the day shown when the shell starts (file location and content to settle at the task), and `help` listing the shell's builtins and the programs in `/sys`.

## 6.4

6.4 `poll()` on pipes, the TTY, message queues and sockets (→ needed by 8, 9.0.3). Done 2026-12-06: `poll`, `select`, Lua `posix.poll` (DECISIONS "poll and select"; `files.md`); sockets with 8.8 (a socket in the set: 10 ms steps).

## 15.2

15.2 A small host-side/board test or demo program that feeds escape sequences through it and dumps the screen, to prove the port before 8.12 and 9.3 depend on it. Host tests in `make test` and `/sys/tests/vtdump` + `vterm.t`. Implemented: `make test` (`test_vterm`), `vtdump`, `vterm.t`.

## 8.1

8.1 Wi-Fi in the kernel: station mode, DHCP, DNS, connect at boot, reconnect when the link drops; `<ace/wifi.h>` and Lua `ace.wifi_*` (done 2026-12-06, `networking.md`).

## 8.8

8.8 Sockets for programs: a socket file kind, the BSD socket API in the SDK, `getaddrinfo` (done 2026-12-06, `networking.md`).

## 8.2

8.2 `wifi` command: scan, set network and password, status (with MAC, IP, netmask, gateway, DNS: it stands in for `ifconfig`), off (terminal; GUI version in 9.3).

## 8.14

8.14 `ping` (ICMP raw socket): the first end-to-end test. Our own, not toybox (DECISIONS 2026-12-06).

## 8.4

8.4 netutils, our own: `nc` (netcat) and `host` (DNS lookup). `ifconfig` dropped (`wifi status` shows the addresses), `traceroute` moved to 8.16 (DECISIONS 2026-12-06 "netutils (8.4)").

## 8.17

8.17 Lua `ssl` module: a LuaSec-compatible subset (`ssl.wrap`, `dohandshake`, `ssl.https`) over `<ace/tls.h>` → needs 8.11, 8.13 (split out of 8.11, 2026-12-06).

## 8.6

8.6 Remote access: telnet server and/or file transfer over HTTP. Also solves the bench problem (UART0 wired either to the graphics card or to the Pi/USB bridge).

## 8.7

8.7 SSH server (or similar secure remote shell) for remote login; decide the library (needs approval as a new dependency) and how it relates to 8.6 telnet.

## 8.16

8.16 `traceroute` (our own, on raw sockets: needs per-packet TTL and ICMP "time exceeded"). Moved out of 8.4, 2026-12-06.

## 9.0.1

9.0.1 Graphics card protocol module on top of `gpu` (info query, events, drawing commands, raw framebuffer blit); VSync pin (dropped 2026-12-06: not needed over SPI, `fc_swap` + `fc_echo` signals a flip; DECISIONS "Graphics card protocol module").

## 9.0.2

9.0.2 Keyboard/mouse input reaching the ESP32 as events (key down/up), and where it physically enters. Covered by 9.0.1, no code of its own (2026-12-07, DECISIONS "Input events (9.0.2)"): built when 9.0.1 is.

## 9.0.3

9.0.3 Client ↔ window-manager IPC, on top of 6.3's mechanism. Everything through the WM (only it opens the card); queues `/wm` + two per client; `POLLHUP` on queues; a minimal `programs/wm` and `doc/wm.md` (DECISIONS "Window-manager IPC (9.0.3)"). Needs 9.0.1 built.

## 9.1

9.1 Window manager: a full desktop on top of 9.0.3's WM (split 2026-12-07, DECISIONS "WM menu bar (9.1.1)").

## 9.1.2

9.1.2 The bar's own parts: the Ace of Clubs icon opening the Start menu (launches programs), a clock and a Wi-Fi icon (red line when not connected) at the right; `ace_reboot`/`ace_halt` (done 2026-12-07; plan `wm-start.md` developed and deleted: commit message, `doc/wm.md`).

## 9.1.3

9.1.3 Window management: minimize, maximize, Alt+Tab, the list of windows (done 2026-12-07 except the title bar's double-click, which needs the card to report a click on a move zone; plan `wm-windows.md` developed and deleted: commit message, `doc/wm.md`).

## 9.2

9.2 Widget library (GUI toolkit for client apps, `sdk/ui/`): retained mode, absolute positions, colors from the WM theme; one core subtask, then one per widget (2026-12-07, DECISIONS "Widget library (9.2)"). Used by 9.3–9.5 apps.

## 9.2.2

9.2.2 Label. Needs 9.2.1. (done 2026-12-07; plan `ui-label-button.md` developed and deleted: commit messages, `sdk/ui/ui.h`; also the generic text, size-0 fit, `UI_CHANGED`).

## 9.2.3

9.2.3 Button (default button on Enter, cancel on Esc). Needs 9.2.1. (done 2026-12-07; plan `ui-label-button.md` developed and deleted: commit message, `sdk/ui/ui.h`).

## 9.2.4

9.2.4 Check box and radio button (radio groups). Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-check-radio.md` developed and deleted: commit message, `sdk/ui/ui.h`; also `UI_MSG_TAB_STOP`).

## 9.2.5

9.2.5 Text field: single line, cursor, selection, password mode. Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-field.md` developed and deleted: commit message, `sdk/ui/ui.h`; buffer logic in `sdk/ui/ui_edit.c`).

## 9.2.6

9.2.6 Scrollbar. Needs 9.2.1. (done 2026-12-07; plan `ui-scroll-list.md` developed and deleted with 9.2.7: commit message, `sdk/ui/ui.h`, `sdk/ui/ui_scroll.c`; also `ui_widget_invalidate_rect`).

## 9.2.7

9.2.7 List box: single and multi selection, keyboard navigation. Needs 9.2.6. (done 2026-12-07; plan `ui-scroll-list.md` developed and deleted: commit message, `sdk/ui/ui.h`; rows in `sdk/ui/ui_items.c`).

## 9.2.8

9.2.8 Drop-down (combo box), in a card popup. Needs 9.2.7. (done 2026-12-07; plan `ui-dropdown.md` developed and deleted: commit message, `sdk/ui/ui.h`; popups in `sdk/ui/ui_popup.c`, drop-down in `sdk/ui/ui_dropdown.c`).

## 9.2.10

9.2.10 Group box, image, progress bar. Needs 9.2.1, 9.2.2/9.2.3. (done 2026-12-07; plan `ui-group-image-progress.md` developed and deleted: commit message, `sdk/ui/ui.h`; `sdk/ui/ui_group.c`, `ui_image.c`, `ui_progress.c`, `ui_draw_clip` in `ui_paint.c`).

## 9.2.11

9.2.11 Text area: plain multi-line field (forms, notes, logs); the full editor is 9.8. Needs 9.2.6. (done 2026-12-07; plan `ui-area.md` developed and deleted: commit message, `sdk/ui/ui.h`; `sdk/ui/ui_area.c`, `ui_rows.c`).

## 9.2.16

9.2.16 Lua fd watches: `ui.watch(fd or socket, events, fn)` over `ui_watch_fd`, so `ui.run` also serves `posix` fds and LuaSocket sockets (left out of 9.2.14 by Andre, 2026-12-08; meanwhile scripts can poll `ui.fd()` themselves). Needs 9.2.14a. Plan `ui-lua-watch.md` (2026-12-08).

## 9.2.18d

9.2.18d Markdown view: text selection and copy (drag to select across styles, wrapped lines and tables; Ctrl+C, Edit and context menus, `ui_clip_*`). Needs 9.2.18c. Left out of 9.2.18 by Andre, 2026-12-11.

## 9.2.19

9.2.19 Code editor widget: multi-line editor for source code, for the text editor app (9.8) and scripts. Needs 9.2.6 (scrollbar), 9.2.11 (text area), 9.2.13 (clipboard). Added 2026-12-11. Split in three: 9.2.19a editing, 9.2.19b and 9.2.19c need a and are independent of each other.

## 9.2.19a

9.2.19a Code editor: editing with focus on code (configurable TAB width and tabs or spaces, no wrap, horizontal scroll, line numbers, auto-indent, monospace font, selection, clipboard, undo/redo). Needs 9.2.11.

## 9.2.19b

9.2.19b Code editor: syntax highlighting, first for Lua and Markdown (per-language rules; whether to use an existing library is a new dependency, to confirm when planning). Needs 9.2.19a.

## 9.2.19c

9.2.19c Code editor: vi mode (basic navigation, modes, search; `:` commands such as `:w` and `:q` bubble up to the host as a callback/event). Needs 9.2.19a.

## 9.2.19d

9.2.19d Code editor: code folding by syntax (functions and long comments; Markdown heading sections). Added 2026-12-13 by the 9.2.19 planning. Needs 9.2.19b.

## 9.2.20

9.2.20 Font dialog: a standard modal dialog in the widget library to pick one of the built-in fonts (0-4) with a preview, like Win32's ChooseFont. Asked by Andre 2026-12-13 while planning 9.2.19 (the code editor's font is set by the app). Users: the IDE (9.5), `term` (9.3c), Notepad (9.4d).

## 9.2.21

9.2.21 Open/Load/Save dialog: a global standard dialog in the WM (the window manager's own, shared by every app, not each app's own) to pick a file to open, load or save, browsing `/sys` and `/sd`. Asked by Andre 2026-12-13 with the `/doc` session. Users: Notepad (9.4d, open and save), the pixel art editor (9.10, load and save FVB), the Markdown viewer (9.11, open), the IDE (9.5). Planned 2026-12-13: a library dialog, not the WM (ui.md "File dialog (9.2.21)").

## 9.3

9.3 GUI terminal (xterm-like; needs 15.1 and 15.3): a terminal widget in `sdk/ui` (`ui_term.h`, `ACE_UI_TERM`) and the `term` program on a pty (DECISIONS "GUI terminal (9.3)"). Split in two (2026-12-08).

## 9.3a

9.3a Widget and `term`: drawing with the card terminal's colors and attributes, keys, cursor, resize, title, bell, exit/hang-up, Start menu entry. Needs 15.1/15.2, 15.3.

## 9.3c

9.3c Terminal settings in `term` itself (Andre, 2026-12-08: not in the Settings app): font and colors (`[term]` keys), from a menu in the terminal window. Needs 9.3a.

## 9.4b

9.4b Calendar, started from the clock icon (9.1.2): month view, today marked, month steps (no year steps: Andre, 2026-12-08); uses the clock (7, 8). Plan `wm-calendar.md` (2026-12-08: the clock's drop-down itself, drawn by the WM; do after 9.4a).

## 9.4d

9.4d Notepad: a text area with open and save (file name through 9.2.12b), copy/paste (9.2.13). Needs 9.2.11, 9.2.12b, 9.2.13.

## 9.4e

9.4e Simple games, first Solitaire, then Flappy Bird (both optional, as Andre suggested: pick them when planned). Key events (9.0.2) and timers (9.2.1). Needs 9.2.1.

2026-12-13: on hold until the game library (9.17). Candidates offered: Minesweeper, Solitaire (Klondike), 2048, Snake, a falling-blocks game, a Flappy-style scroller, Reversi/four in a row vs. the computer; Claude's pick was Minesweeper + Snake first.

2026-12-13 (planned): Andre picked Tetris, Space Invaders and Lunar Lander clones, Snake and Klondike; built as original games in those genres (Drop, Swarm, Lander), see `modules/apps/games.md`.

## 9.6

9.6 Boot into the GUI by default; a physical button enters kshell (idea: the DevKit's BOOT button, GPIO 0, costs no pin). Done 2026-12-08 (Andre's call): init starts `/sys/wm -s` by default (`[init] session`, `programs/init/init.c`).

## 9.7

9.7 Desktop management: a program (and/or WM config) to control the WM desktop: set the background (color, image), and similar desktop settings (e.g. persisted through `config`, 7). Needs 9.1; needs a design pass on where the settings live and how a client tells the WM (extends 9.0.3 IPC).

## 9.8

9.8 Multi-line editor widget: a larger task in several steps, base for a text editor, a programming editor (syntax highlighting later, free and vi modes) and maybe the GUI terminal. To be defined. Needs 9.2.11.

## 9.9

9.9 File manager (GUI, Andre 2026-12-08: too large for 9.4): a tree view of the volumes and folders (`/sys`, `/sd`), with open, copy, move, rename, delete, new folder, and confirmation through 9.2.12b. Needs 9.2.17, 9.2.12b, 9.2.13. Planned 2026-12-13 (`modules/apps/files.md` "File manager (9.9)", `modules/apps/ui.md` "Drag and drop (9.9a)"): two panes (folder tree + list), built-in open table, internal Cut/Copy/Paste, in-window drag-and-drop; split a1, a2, b, c, d.

## 9.11

9.11 Markdown viewer app (GUI): opens a Markdown file (`/sys`, `/sd`) in a window with the 9.2.18 widget; Back/forward and a table of contents from the headings. Needs 9.2.12 (open dialog), 9.2.18. Added 2026-12-08. Planned 2026-12-13 (mdview.md, "Markdown viewer (9.11)"): reshaped by Andre as a plain one-page viewer (no history, no table of contents) with Edit; plan `mdview-app.md`.

## 9.12

9.12 Help navigator (GUI): browses the system's help as Markdown (index of the programs and the shell, links between pages, search by name); the pages are the user documentation of 12.2. Needs 9.11, 9.2.18. Added 2026-12-08. Planned 2026-12-13 (help.md, "Help (9.12)"; DECISIONS "Documentation on the device (9.12a)"): its own program, a tree from `doc/README.md` beside the page, no search for now; split a/b/c, plans `help-rom-docs.md`, `help-tree.md`, `help-app.md`.

## 10.1

10.1 The DS1307 already shares the bus (GPIO 8/9): programs need a shared, locked bus. Done 2026-12-06: `drivers/i2c`, `<ace/i2c.h>`, the `i2c` command (`drivers.md` "I2C bus driver").

## 11 (reorganized 2026-12-13)

11.2 was "I2S driver, speaker on/off"; 11.3 "Audio API for programs (a device fd if 2.3 exists)"; 11.4 "`play file.wav`; then a small synth/tracker demo". Split after the audio design (`modules/kernel/audio.md`). Estimates: 2a S, 2b S, 2c S-M, 3a M, 3b M-L, 3c M, 3d S, 4a S, 4b M, 5-7 S. Lua bindings for audio stay in 5.2. Free GPIOs: 1, 39, 47 (and 15/16, freed by the SD DAT1/DAT2 decision; check): the encoder needs 3, XSMT one more.

## 11.1

11.1 Wire the Lonely Binary I2S kit (wiring in DECISIONS.md and `.claude/modules/kernel/drivers.md`); check the amp's L/R pad.

## 12.2

12.2 Full user and programmer documentation: a user guide (system, shell, programs, the GUI) and a programmer guide (SDK, syscalls, building programs), written as Markdown files in `doc/` (the single source; standard in `.claude/DOCUMENTATION.md`), browsed on GitHub and, once the help navigator (9.12) is done, copied into the firmware. Done by DEVELOP. Needs 9.12 for the in-system part; the writing itself can start earlier. Added 2026-12-08. Planned 2026-12-13 (DECISIONS "Documentation standard (12.2)"): split in nine, 12.2a skeleton and `make examples-test` (plan `docs-skeleton.md`), 12.2b-i the pages (shared plan `docs-pages.md`, one section each; the last developed deletes it). Screenshots come from 12.3, done first.

## 14.4

14.4 Ace of Clubs emulator on the PC → needs 4 and a stable 9.0.1. Two halves: the ESP32 side (Espressif QEMU, could come early, see 1.5) and the graphics card side (an SDL program speaking our GPU protocol).

## 14.5

14.5 Parallel (or QSPI) link to the graphics card. Not in this board's version (no pins: only 1, 38, 39, 47 are free); for a future board.

## 14.6

14.6 Port DOOM (doomgeneric; WAD on the SD card) → needs 4.2, 9.0.1 (framebuffer blit), 9.0.2 (key events), 11 (optional), and a faster link (a 64 KB frame takes ~0.4 s at today's 1.2 MHz SPI).

## B1

B1 Freeze the pin budget: kshell button, I2C/GPIO expansion header (VSync dropped with 9.0.1's plan, 2026-12-06). Free today: GPIO 1, 39, 47 (38 is BEEP).

## 12.3

12.3 Screenshots (added and planned 2026-12-13, Andre; `modules/apps/gui.md` "Screenshots (12.3)"). 12.3a, the card change, asked of the graphics card project (prompt given in the conversation 2026-12-13): a command that starts a capture of a rectangle (all zeros = whole screen) of the composed screen as shown, without pointer or FPS overlay, in graphics and GUI modes; a command asking for the next chunk; a chunk event (length, up to ~240 bytes of the FVB stream, a last flag), one chunk per request; builders and the event in `fortuna_client`; protocol version +1; opcodes chosen there. Done by the card 2026-12-13 (commit 3f23d6b, protocol 4: 0x03 start, 0x04 next, event type 10; details in plan `screenshot.md`). 12.3b, plan `screenshot.md`, needs 12.3a.

## 9.16

9.16 Hex editor `hexedit` (Andre 2026-12-13, while planning 9.9): the file manager opens binary files (a NUL in the first 512 bytes) with `/sys/hexedit PATH`; until it exists that open fails with an error box. GUI or terminal program: to be decided when planned.

## 16.6

16.6 ROM disk in its own partition (Andre 2026-12-14, after timing `make flash`). Measured on the Pi host (4 cores, 1.8 GB RAM, ~750 MB in swap): a no-change rebuild takes ~52 s, 40.9 s of it linking `ace-of-clubs.elf` (18 MB ELF, 10.5 MB map with `--cref`; no LTO, `-Og`). The `build_time.c` stamp forces that relink on every build that changes anything. The ROM disk is 5.15 MB (296 files, `#embed`ded by `main/rom.cmake` into `fs_rom_files.c`, a 5.1 MB object); the kernel without it is ~1.4 MB. Today one `factory` app partition of 0xFF0000 holds both.
Sketch from the conversation (not decided): `factory` app 4 MB at 0x10000, `rom` data partition ~12 MB at 0x410000; `rom.cmake` writes one image (header, file table of name/offset/size, data) instead of a C file; `make flash` flashes both, each diffed; at mount the kernel maps the partition with `esp_partition_mmap` (reads stay zero-copy) and points `fs_rom_files`/`fs_rom_file_count` at the mapped table (`fs/fs_rom_dir.h` already takes them as parameters). Risk: a kernel and ROM image from different builds (programs depend on the ABI): the header carries a magic and a build/ABI id, checked at mount.
Open for PLAN (Andre's calls): partition sizes, and whether to keep flash for something else (OTA slot, writable data partition); on a version mismatch, refuse to mount or mount with a warning. Module structure and flash layout change: Andre decides.

## 16.27-16.39

From Andre's `.claude/BUGS.md` (2026-12-15, his first round of testing the GUI by hand), sorted into tasks by a PLAN session the same day. The board was not connected, so nothing was reproduced on it; causes named in the rows were found in the code.

## 16.33

Andre's layout (BUGS.md): About Ace of Clubs (its window is blank, 16.31); separator; Accessories: Calculator, Notepad, Music Player; Programming: Terminal, IDE, Synthesizer, Pixel editor, Hex Editor, I2C bus; Games (as today); Settings; Help; remove Demos; separator; remove kshell; Quit GUI (only if the WM was started by hand: already so, `wm_startmenu.c:249`); Restart...; Turn off.... File Manager was not in his list: provisional pick, Accessories (ask Andre). Window list icon: a small number with the window count.

## 16.34

IDE item, Andre's words: "Buttons Play/Stop should now show up when choosing a project". Read as "only show up once a project is chosen" (provisional; ask Andre if unsure).

## 17.3

Notes from a discussion with Andre, 2026-12-17. Planned 2026-12-18: the choices are in document.md (was markdown.md) "HTML widget (17.3)" and plans `html-rename`, `html-model`, `html-forms`; these notes are background only.

- **No CSS** (Andre agreed): with 16 colors and a few bitmap fonts most of it can't be shown. Do what text browsers do (Lynx, w3m, Links): honor only what changes meaning (`display:none`, maybe bold/italic from inline `style`). E-mail HTML nests tables for layout: linearize them heuristically, as w3m does.
- **Libraries looked at:** litehtml (the only HTML+CSS layout engine packaged as a library, but C++/STL, and our SDK builds C only); NetSurf's hubbub/libcss/libdom (C, MIT; cascade but no layout, about 5 libraries to port); gumbo (Google's HTML5 parser, C99, no dependencies, pluggable allocator; archived upstream, a community fork continues it: check how active it is); lexbor (C, HTML5 + CSS parser, larger, no layout). Suggested: gumbo, or a lenient hand-written tokenizer (real-world HTML is messy, so a spec parser pays off). A new library: Andre's call.
- **Suggested shape:** parse, walk the tree into the document model `ui_md` already uses (blocks, styled runs, links, tables, headings with anchors; md4c feeds it the same way through `sdk/ui/md/md_doc.c`), and reuse its layout, painting, selection and copy. 17.6's images then work in both views.
- **Forms (Andre: HTML needs more than Markdown).** Browsers treat `<input>`, `<select>`, `<textarea>`, `<button>` and `<img>` as *replaced elements*: an opaque box of a given size that the layout places like a big glyph; Dillo and NetSurf lay a real toolkit widget over it and move it with the scroll. Here: the layout gets an **inline object** (kind, width, height, index; one cell in `flow()`, the line growing to fit; 17.6c's images are a block-level form of the same idea). The HTML widget creates real child controls (`ui_field`, `ui_textedit`, `ui_check`, `ui_radio`, `ui_dropdown`, `ui_button`), places them from the fragments, moves them on scroll and resize, and handles focus and Tab order across links and controls. Rejected alternative: Lynx-style fake controls (`[____]`, `(*)`, edited in a popup): simpler, but looks like a text browser.
- **Who does what:** the model and layout know only inline objects, not forms. The HTML widget keeps the controls' values and on submit raises an event with the fields (name=value pairs, action URL, GET/POST), as `UI_LINK` does for clicks. The program (browser 17.5, e-mail 17.4) encodes and sends the request; the widget does no I/O (same rule as 17.6c images). An e-mail client can ignore forms.
- **Other HTML-only needs (no CSS):** definition lists; table `colspan`/`rowspan` (the hard one: today's table is a plain grid); in-page anchors (`#id`); `<br>`, `<hr>`; text alignment (`align=center`, common in e-mail).
- **Open, Andre's call (module structure, interface):** generalize `ui_md_doc` into a format-neutral rich-document model that both Markdown and HTML feed, with an inline-object kind added (suggested: one layout, so selection, copy and images work everywhere; costs a rename and an interface change), or give HTML its own model and copy parts of the layout.

## 14.26

14.26 CP/M emulator. Added 2026-12-19 (Andre). Picked as the best-fitting emulator for the hardware: text only, so it runs over the TTY/pty (UART, `term`) and the ~150 KB/s card link does not matter; guest RAM and disk images fit easily in PSRAM/`/sd`. Runs Zork, WordStar, MBASIC, Turbo Pascal. Candidate core RunCPM (MIT, already runs on ESP32): a new dependency, needs Andre's OK.

## 14.27

14.27 CHIP-8 emulator. Added 2026-12-19 (Andre). CHIP-8 / SUPER-CHIP / XO-CHIP: 64x32 to 128x64 at 1 bpp, so frames are tiny over the card link; simple enough to write ourselves (no dependency); a window or full screen through the game library (9.17), sound with `game_beep`/sfx. Free homebrew ROMs. Considered next, not added: ZX Spectrum (dirty 8x8 cells), Game Boy; NES waits for 14.5 (link speed, 8 bpp palette).

## 16.58

16.58 Flash-only shared libraries. Added 2026-12-19 (Andre), from a flash audit: `/sys` was 12.45 MB of the 12.52 MB `rom` partition (67 KB free), and 17.5c1 (`web`, 433 KB) was skipped for not fitting. Measured on the built programs (`nm` on the `.debug` ELFs, code and data only, no `.bss`): window programs carry 2.2 MB of duplicated code (all programs: 4.4 MB). By library, within `wm/`: ui ~630 KB (a 91 KB core in 15+ of 20 programs; `list_proc`, `area_proc`, `tree_proc`, `field_proc`, `hex_proc` in ~20 each), image decoders (stb_image, spng, JPEG) ~190 KB, wm protocol (`wm_pack`/`wm_unpack`, 33 programs) ~96 KB, md4c ~80 KB, zlib ~75 KB; elsewhere mp3 (86 KB, 11 programs) and xm. A 150 KB trivial window program is ~125 KB of code plus ELF overhead. Estimated saving after the whole-library and import costs: ui only ~1.7 MB, the five window libraries ~2 MB, every library for every program ~3.5–4 MB. Design: each process loads its own copy (the per-process `dlopen` of 5.1 already works); what's missing is a program naming the libraries it needs so they load at spawn, and the SDK building the `.so`s. No PSRAM saving (each running window program still holds ~120 KB of library code); load-once sharing is 14.9 and hard on Xtensa (loader.md "No code sharing for now": literal pools hold absolute addresses of globals).

## 16.59

16.59 Test programs out of the user ROM image. Added 2026-12-19 (Andre), same audit as 16.58: `/sys/tests` is 74 files, 2.45 MB (20% of `/sys`): `uitest` 526 KB, `uidemo` 491 KB, `wide.png` 233 KB, `imgsmoke` 160 KB. Options for planning: a test build of the ROM image, or the battery copying them to `/sd`. Check how the board battery and test mode find them first.

## 18.11.3

18.11.3 Out of memory after using some programs. Added 2026-12-21 (Andre). Same day, Andre: after a while in use many programs stop opening; `cpm` fails with "Not enough space" (strerror of ENOMEM). A first look over the UART found nothing: opening the CH340 port from pyserial reset the board (the DevKit's auto-reset circuit: pyserial deasserts DTR and RTS one at a time, so for a moment only one is asserted, which pulls EN or GPIO0 low; GPIO0 low acts as the BOOT button and enters kshell), so the leaked state was lost. Right after the reset `ps` showed only init (14K), sh (49K) and wm (297K). Since the failing state had no other live process, the memory is not held by a running program: a leak in the kernel or wm (allocations not freed when a program exits) or heap fragmentation. Next time it happens, without rebooting and without connecting over serial: in kshell, `heap` (free vs. largest block per heap: small total = leak, large free but small largest block = fragmentation) and `ps` (descriptors open of 40; near 40 = leaked descriptors), and note which programs were used before. Then bisect by running programs one at a time while watching `heap`. Inspecting a live board from the PC needs a serial open that leaves DTR/RTS untouched (task 16.69). Probably the same bug as 16.52 (internal RAM running out, same "Not enough space"; plan ram-hunt, `memwatch` logger already built).

## 16.69
16.69 Attach to the running board from the PC without resetting it (Andre, 2026-12-21): a small script (from `test/board/run.py`'s serial code) that opens the UART leaving DTR/RTS as the OS sets them (deasserting them one at a time trips the DevKit's auto-reset: EN low resets, GPIO0 low enters kshell), runs sh or kshell commands (`ps`, `heap`, `tasks`) and prints their output; so a session can inspect a live fault such as 16.52 without losing it. Check first that open and close both leave the board running. A new tool: Andre approved the task, the design is for PLAN. (Planned 2026-12-21 on the debug USB port instead: DECISIONS "Attach over the debug USB port (16.69)".)
