# 17.1f: `gopherwin` bookmarks

## Goal
Keep favorite Gopher URLs: add the current page, open one from a menu, rename, reorder and delete them.

Needs 17.1d (`gopherwin`).

## Decisions
- `.claude/modules/apps/gopher.md`, entry "Gopher GUI (17.1)", item "Bookmarks".
- What the code needs beyond the entry:
  - File: `$HOME/.gopher-bookmarks` (`HOME` from the environment; no `HOME`: bookmarks off, the menu items greyed, one stderr line). Text, one bookmark per line: `URL` TAB `title`, UTF-8; lines that don't parse (no tab, bad URL) are kept as they are when the file is rewritten and not shown. Missing file = no bookmarks. Written whole on each change (to `.gopher-bookmarks.tmp`, then `rename`), so a crash never leaves half a file.
  - Limits: 100 bookmarks, title up to 80 bytes (cut at a UTF-8 boundary). Add at the limit: message "100 bookmarks: delete some first".
  - Pure module `programs/wm/gopherwin/gopher_bm.[ch]`: load from a buffer, add, rename, move, delete, save to a buffer; host-tested. File I/O and UI stay in `gopherwin.c` (or `gopherwin_bm.c` if `gopherwin.c` passes ~600 lines).
  - Menu Bookmarks: Add Bookmark (Ctrl+D; the title defaults to the display text of the link that opened the page, kept next to the current page from this task on (else the URL without `gopher://`), edited in an input box), Organize Bookmarks... , a separator, then the first 30 bookmarks by title (opening one goes there; more than 30: a last item "More..." opens Organize).
  - Organize dialog: a `ui_list` of titles with buttons Open, Rename..., Move Up, Move Down, Delete, Close; Delete asks first. Changes are saved at once.
  - The bookmarks menu is rebuilt (`ui_window_set_menu`, the whole set as always) after each change.

## Steps
1. `gopher_bm.[ch]` and `programs/wm/gopherwin/test/test_gopher_bm.c` (entry in `test/host.mk`).
2. Menu, Add, Organize dialog, load at start and save on change.
3. Docs: `doc/user/apps/gui/gopher.md` gets a Bookmarks section (the file and its format, the limit); `doc/user/configuration.md` or the files list in the docs, if one lists dotfiles in `$HOME`, gets `.gopher-bookmarks`.
4. COVERAGE "Checks by hand": add, rename, reorder, delete, the menu after a restart, 31 bookmarks shows "More...". Code map in `.claude/modules/apps/gopher.md`.

## Tests (host)
- Load: a file with 3 good lines, a blank line, a line without tab, a bad URL: 3 bookmarks; save writes the 3 back plus the bad lines unchanged.
- Add with a long title (cut at 80 bytes, never inside a UTF-8 sequence); add the 101st: refused.
- Move up of the first and down of the last: nothing changes; delete of the middle; rename.
- Round trip: load(save(x)) == x, titles with tabs replaced by spaces on add and rename.

## Open
- Whether the terminal `gopher` reads the same file (not in this task; OPEN_QUESTIONS "Gopher GUI (17.1)").
