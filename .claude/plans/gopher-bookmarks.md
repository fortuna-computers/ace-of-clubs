# 17.1f: `gopherwin` bookmarks

## Goal
Keep favorite Gopher URLs: add the current page, open one from a menu, rename, reorder and delete them (the last three in the shared Organize dialog).

Needs 17.1d (`gopherwin`) and 17.2e1 (the shared list `sdk/util/bookmarks.h` and the Organize
dialog `sdk/ui/ui_bookmarks.h`, recipe `ACE_UI_BM`).

## Decisions
- `.claude/modules/apps/gopher.md`, entry "Gopher GUI (17.1)", item "Bookmarks"; the shared
  pieces: `.claude/modules/apps/ui.md`, "Bookmarks list and Organize dialog (17.2e)" (file
  format, limits, bad lines, saving). `ftpwin` (17.2e2, plan history in git) is the model to
  copy: same menu layout and the same glue.
- What the code needs beyond the entries:
  - File: `$HOME/.gopher-bookmarks` (no `HOME`: bookmark items dim, one stderr line).
  - `rom.cmake`: `program_sources_gopherwin` takes `ACE_UI_BM` (or `ACE_UI_MD` plus
    `sdk/ui/bm/*.c` and `ACE_UTIL_BM`; both recipes include `ACE_UI`, so don't list it twice).
  - Menu Bookmarks: Add Bookmark (Ctrl+D; the title defaults to the display text of the link
    that opened the page, kept next to the current page from this task on, else the URL without
    `gopher://`; edited in an input box; ENOSPC: `100 bookmarks: delete some first`), Organize
    Bookmarks... (`ui_bookmarks_run`; its Open goes there), a separator, then the first 30
    bookmarks (labels cut to `WM_MENU_LABEL_MAX`, 40 bytes, with `...`); more than 30: a last
    item "More..." opens Organize. The menu is rebuilt (`ui_window_set_menu`, the whole set)
    after each change and after Organize.
  - Opening a bookmark: `gopher_url` parse; a bad URL shows `Bad bookmark: URL`.

## Steps
1. Menu, Add, open, Organize, load at start (`bm_load`) and save on change (`bm_save`).
2. Docs: `doc/user/apps/gui/gopher.md` gets a Bookmarks section (the file and its format, the
   limits); a docs page that lists the dotfiles in `$HOME`, if any, gets `.gopher-bookmarks`.
3. COVERAGE "Checks by hand": add, open, Organize (rename, reorder, delete), the menu after a
   restart, 31 bookmarks shows "More...", a bad URL line. Code map in
   `.claude/modules/apps/gopher.md`.

## Tests
- Host: the list and the dialog are tested by 17.2e1. If the default title (link text, else
  the URL without the scheme) becomes a pure helper, test it.
- Board: `gopherwin` starts with a `.gopher-bookmarks` holding good and bad lines (no crash),
  if 17.1d's board test can start it with a chosen `HOME`.

## Open
- Whether the terminal `gopher` reads the same file (not in this task; OPEN_QUESTIONS "Gopher GUI (17.1)").
