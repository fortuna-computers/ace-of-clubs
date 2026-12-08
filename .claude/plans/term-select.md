# Plan: 9.3b GUI terminal: scrollback, selection, copy/paste, mouse reporting

## Goal
Complete the terminal widget (`sdk/ui/term/`, 9.3a) with what makes it usable
day to day: 1000 lines of scrollback with a scrollbar, mouse selection with
copy-on-select, middle-click paste, Ctrl+Shift+C/V, an Edit and a right-click
menu, and xterm mouse reporting for programs that ask for it.

**Needs** 9.3a built (`plans/term.md`; check `git log`). Reference: the card's
`~/prj/fortuna-graphics-card/src/terminal/selection.c` and its doc
`doc/modules/terminal.md` ("Copy and paste", "Mouse support"); same author and
license, adapting is fine (say so in the header comment).

## Decisions (Andre, 2026-12-08)
1. **Scrollback**: `[term] scrollback` lines (default 1000) kept above the
   screen from libvterm's `sb_pushline`/`sb_popline` (resize pulls lines back).
   Stored compactly (characters plus a packed pen per cell, not
   `VTermScreenCell`), in one ring, ~80 bytes a line at 80 columns.
   A vertical scrollbar (`ui_scroll_new`) at the widget's right, and
   Shift+PgUp/PgDn (a page), Shift+Up/Down (a line), the wheel (3 lines; only
   when the program doesn't take mouse reports). Any key sent to the program,
   or any output, snaps back to the bottom. Only the main screen scrolls back
   (the alternate screen, e.g. `vi`, has none, as xterm).
2. **Selection as the card's terminal**: left drag selects cell to cell in
   reading order (into the scrollback too, scrolling when the pointer passes
   the top/bottom edge); double-click selects a word (letters, digits,
   anything beyond ASCII and `_-./~:@+%#=?&`; other runs select as a run),
   drag after it grows by words; drawn inverted. New output that moves the
   selected text clears the selection. Copied text: rows joined with `\n`,
   trailing blanks of each row dropped, wrapped rows joined without `\n`.
   (No triple-click: the card reports only doubles.)
3. **One clipboard, copy-on-select**: releasing a selection copies it to the
   WM clipboard at once (`ui_clip_set_text`), as PuTTY; there is no separate
   PRIMARY buffer. **Middle click pastes** the clipboard. Ctrl+Shift+C copies
   (the selection again), Ctrl+Shift+V pastes; plain Ctrl+C stays the
   interrupt byte.
4. **Paste**: through libvterm's paste: bracketed (`ESC[200~`...`ESC[201~`)
   when the program turned it on (`ESC[?2004h`), else raw with `\n` sent as
   `\r`. Goes out as `UI_TERM_INPUT` like keys (the program's master writes
   may wait: 15.3 decision 6).
5. **Mouse reporting**: when the program enables it (libvterm tracks the
   modes: `settermprop` `VTERM_PROP_MOUSE`), clicks, drags, wheel and moves
   go to libvterm's `vterm_mouse_move`/`vterm_mouse_button` (out as
   `UI_TERM_INPUT`); with **Shift** held the mouse selects instead (the
   program gets nothing of those clicks). The right button opens the menu
   only when the program doesn't take mouse reports, or with Shift.
6. **Menus**: the widget's right-click menu Copy, Paste, Select All (screen
   plus scrollback), and Clear Scrollback; `term` adds an Edit menu to its
   bar with the same items and the shortcuts Ctrl+Shift+C/V shown, through
   `UI_MSG_EDIT` / `ui_widget_edit` (9.2.13) plus a new
   `ui_term_clear_scrollback(t)`.

## Steps
1. `sdk/ui/term/ui_term_sb.c`: the scrollback ring (pure: push a row, pop a
   row, get row n, clear, capacity from the setting; rows of any width).
   Host-tested alone.
2. Widget: scroll offset state, scrollbar child, keys and wheel, paint rows
   from the ring when scrolled, snap to bottom on input/output.
3. `sdk/ui/term/ui_term_sel.c`: selection model (anchor, extent, word
   classes, text extraction across screen and ring; pure where possible,
   adapted from the card's `selection.c`), drawing inverted, copy on release.
4. Clipboard and paste: Ctrl+Shift+C/V, middle click, `UI_MSG_EDIT`.
5. Mouse reporting and the Shift override.
6. Menus: context menu in the widget; `term`'s Edit menu.
7. `[term] scrollback` in `programs/etc/system.conf`.
8. `.claude/modules/apps/ui.md` Code map: the new files. Annotate 9.3b in
   `.claude/TASKS.md`; mark 9.3 done; delete this plan in the same commit.

## Tests
- **Host (`make test`)**:
  - ring: push past capacity drops the oldest; pop returns the newest;
    width changes; clear; capacity 0 keeps nothing.
  - 30 lines into a 10-row terminal -> 20 in the ring; Shift+PgUp shows lines
    11-20 (page = rows); a key snaps back and sends the key.
  - selection: drag from (1,2) to (2,3) -> text with one `\n`; trailing blanks
    dropped; a wrapped row joins without `\n`; a wide character selected
    whole; double-click on `/sys/tests/hello` selects the whole path;
    on blanks selects the blank run.
  - copy on release calls the fake backend's clipboard set with that text;
    middle click -> `UI_TERM_INPUT` with the clipboard text (`\n` -> `\r`);
    after `ESC[?2004h` it is bracketed.
  - mouse reporting: after `ESC[?1000h`, a click sends `ESC[M...`; with
    Shift it selects instead; after `ESC[?1006h` SGR form `ESC[<0;x;yM`.
  - output while scrolled back snaps the view to the bottom (decision 1).
  - Select All then copy = ring + screen text.
- **By hand (STATUS list)**: select and paste between two terminals and into
  a `uidemo` text field; middle click; `vi` with `:set mouse=a` (neatvi may
  not support it; then `gopher` or a mouse test program); wheel in `sh` vs
  in a reporting program; Clear Scrollback.

## Left open
- Triple-click line selection: needs the card to report triples.
- Rectangular (Alt+drag) selection: not now.
- Search in the scrollback: not now.
