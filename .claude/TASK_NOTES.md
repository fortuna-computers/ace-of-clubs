# Task notes

Full original descriptions of the `TASKS.md` rows that were shortened (2026-12-12): the history, settled points and open questions that used to sit in the table. Not read at session start: grep the task number (`grep -n -A1 '^## 9.2.17' .claude/TASK_NOTES.md`). The current plan or module file is the source of truth for a task; this file is where the row's own words went.

## 3.12

3.12 Mouse support in the terminal: mouse events reach terminal programs (e.g. xterm-style reporting escape sequences), plus selecting and pasting text. The card's terminal already does it (xterm mouse reporting, copy/paste: card repo `doc/modules/terminal.md`); left here: check that the reports reach programs through our TTY, and the scope.

## 15.1

15.1 libvterm: port it (MIT, Paul Evans' library: a VT220/xterm escape-sequence parser and screen model) and make it available to programs (SDK library or built into `/sys`, to decide). Andre chose it, 2026-12-07; it is a new dependency, so confirm the version and how it is vendored when planning. Settled 2026-12-08: `sdk/vterm/`, release 0.3.3 unchanged, `ACE_VTERM` (DECISIONS "libvterm (15.1)"). Implemented: `sdk/vterm/`, `.claude/modules/apps/vterm.md`.

## 15.3

15.3 Pseudo-terminals: a kernel pty (a second TTY backend whose other end is an fd for a program, with the full line discipline, termios, foreground group and window size on the slave side), so a terminal emulator can run `sh` as a child. Added 2026-12-08 (9.3 order: 15.1/15.2, then 15.3, then 9.3). Settled 2026-12-08: BSD `openpty()`, `TIOCSWINSZ`, Unix hang-up (DECISIONS "Pseudo-terminals (15.3)"). Implemented: `kernel/drivers/pty.h` (`tty_pty.c`), `kernel/file/file_pty.c`, `sdk/include/pty.h`, `/sys/tests/ptytest` + `pty.t`.

## 8.12

8.12 SSH client. Planned 2026-12-11 (DECISIONS "SSH client (8.12)"): our own on Monocypher, modern subset only (curve25519-sha256, ssh-ed25519, chacha20-poly1305@openssh.com), password and keyboard-interactive login; no libvterm (bytes pass through like telnet). Split: 8.12a `getentropy` + crypto (`ssh-crypto.md`), 8.12b protocol engine + known_hosts (`ssh-proto.md`, after a), 8.12c the `ssh` program + board tests against a private sshd on the Pi (`ssh-client.md`, after b); 8.12d ed25519 key login (`$HOME/.ssh/id_ed25519`, OpenSSH format, unencrypted) and our own `ssh-keygen -t ed25519`, not planned.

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

9.2.15 Double-click. The card already marks double clicks (card task 17.13, flags bit 5) and fortuna_client, the WM and `ui_mouse.double_click` pass them on; split in two (2026-12-08): 9.2.15a widgets: word select in the text field and text area (drag extends by words), UI_ACTIVATE on a list box row (plan `ui-double-click.md`); 9.2.15b title bar toggles maximize, needs a card change first (prompt `.claude/prompts/card-title-double-click.md`; plan `wm-title-double-click.md`). Needs 9.2.5. Asked by Andre 2026-12-07.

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

9.4f Settings app `/sys/settings` (reworked 2026-12-08, Andre: DECISIONS "Settings app (9.4f)"): a category list of pages, Apply/Revert/Restore defaults. Terminal settings moved to `term` itself (9.3c). Needs 9.2.7, 9.2.5. Split in three: 9.4f-a window, page mechanism, Background and Appearance (theme files), plan `settings-appearance.md`; 9.4f-b Date & time and System pages, plan `settings-system.md` (after 9.4f-a); 9.4f-c Input page (keyboard layout, double-click time, pointer speed, key repeat), waits for the card change in `.claude/prompts/card-input-settings.md` (to paste into a card session).

## 9.4g

9.4g Decide the Settings app's memory overview (PLAN session, Andre decides): where it lives (a "Memory" block on the System page of 9.4f-b, or its own page); what it shows (internal RAM and PSRAM used/free/largest block, use per process, refresh by timer); and the kernel interface that feeds it, since no call lets a program read memory use today (`mem_list_t` tracks bytes per process and kind; free space is only in the ESP-IDF heap; see `modules/kernel/memory.md`). Output: DECISIONS entry and a plan file; then update `plans/settings-system.md`. Needs 9.4f-a.

## 9.10

9.10 Pixel art editor (GUI, Andre 2026-12-08): draw and edit small pictures with a pixel grid, a 16-color palette, and a transparent color; save and load in the card's image format, FVB (4 bpp, uncompressed or RLE; spec in `../fortuna-graphics-card/doc/modules/images.md`), so a picture made here shows on the card unchanged. Palette, how the grid is drawn (a new widget or a program only), and the file dialogs to settle at planning. Needs 9.2.12. Added 2026-12-08.

## 9.13

9.13 Multiple virtual displays (virtual desktops): the WM keeps several desktops, each with its own windows; switch with keys (e.g. Ctrl+Alt+Left/Right) and from the bar, move a window to another desktop, and Alt+Tab and the window list show the current desktop. Open: how many, whether the Start menu and bar are shared, the protocol impact (clients see only their desktop's Expose/visibility), and whether it reuses minimize. Needs 9.1.3. Added 2026-12-11.
