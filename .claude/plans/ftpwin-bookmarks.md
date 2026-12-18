# 17.2e2: `ftpwin` bookmarks

## Goal
Save the open session's server and remote folder as a bookmark, and connect to a bookmark in one
pick, from a Bookmarks menu in `ftpwin`. Organize (rename, reorder, delete) goes through the
shared dialog.

Needs 17.2e1 (`sdk/util/bookmarks.h`, `sdk/ui/ui_bookmarks.h`, recipe `ACE_UI_BM`).

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP bookmarks (17.2e)". The list and the dialog:
  `.claude/modules/apps/ui.md`, "Bookmarks list and Organize dialog (17.2e)".
- What the code needs beyond the entries:
  - File `$HOME/.ftp-bookmarks`, loaded once at start (`bm_load`). Without `HOME` (or not
    absolute) the menu's bookmark items are dim and one line goes to stderr:
    `ftpwin: no HOME: bookmarks off`. A failed load (not ENOENT) logs
    `ftpwin: PATH: error text` and starts with an empty list.
  - `rom.cmake`: `program_sources_ftpwin` takes `ACE_UI_BM` in place of `ACE_UI`.
  - Menu "Bookmarks" between Transfer and Help: Add Bookmark (`WM_MOD_CTRL`, `'b'`), Organize
    Bookmarks..., a separator, then the first 30 bookmarks (in file order, which Organize sets;
    the text is the title, or the URL without `ftp://` when the title is empty), and with more
    than 30 a last item "More..." that opens Organize. Menu ids: `M_BM_FIRST + i` for the
    bookmarks. The menu is sent whole (`send_menu`) after each change, as now. 30 items plus
    the fixed ones fit the WM's limits (255 items, one 8 KB message: `sdk/wm/wm_proto.h:82`,
    `sdk/wm/wm_client.h:188`), but a label is at most `WM_MENU_LABEL_MAX` (40) bytes
    (`wm_proto.h:83`): cut longer titles at a UTF-8 boundary and end them with `...` (the
    Organize dialog shows the whole title).
  - Add Bookmark: dim when not connected, or without HOME. URL from `app.conn` and
    `app.path[REMOTE]` through `ftp_url_format` (`sdk/ftp/ftp_url.h:24`): no password ever,
    user left out when empty (anonymous), port left out when 21. Title asked in
    `ui_input_box_run` ("Add Bookmark", "Name:"), initial `host` + the folder (`ftp.x.org/pub`;
    the folder `/` gives just the host). Then `bm_add` and `bm_save`; ENOSPC shows
    `100 bookmarks: delete some first`. A failed save shows the path and the error in a box.
  - Opening a bookmark (menu pick or Organize's Open): `ftp_url_parse`. A bad URL shows
    `Bad bookmark: URL`. If `app.busy != IDLE`: the status line gives the same `busy: ...` text the
    remote pane gives (`ftpwin.c:268-273`, `:780`) and nothing else happens.
    If connected to the same host (case-insensitive), port and user: list the URL's folder
    (`list_remote`). Otherwise `disconnect()` if connected, then the same path as the URL
    argument: move the startup code in `main` (`ftpwin.c:1327-1342`, the `fc_params` from the
    URL, `start_path`, the Connect dialog with the password focused when there is a user and no
    password) into a function `open_url(const ftp_url_t *u)` that both use.
  - A password found in the file is used (no dialog), and never written by `ftpwin`.
  - The last-login settings `ftp.host/port/user` stay as they are (saved after any successful
    login, a bookmark's too).
  - Put the bookmark code in a new `programs/wm/ftpwin/ftp_marks.c` (+ `.h`) with
    `marks_load`, `marks_add`, `marks_open`, `marks_organize` and the menu item builder if
    `ftpwin.c` (1,350 lines) would grow by more than ~60 lines; `ftpwin.c` keeps the menu
    ids and calls it.

## Steps
1. `open_url` refactor in `ftpwin.c` (no behavior change; `ftpwin.t` still passes).
2. Load, menu, Add, open, Organize; recipe change in `rom.cmake`.
3. Board: the battery cannot pick a menu item, so `ftpwin.t` only checks loading. Write a
   `.ftp-bookmarks` with a good line, a line without a tab and a bad URL in a folder that the
   spawned `ftpwin` gets as `HOME` (through the spawn's environment in `h.lua`, if
   `posix.spawn` takes one; else the test's own `HOME`), start it on the test server and check
   the `LIST` log line and that the window is listed (no crash on the file). Everything else is
   by hand (step 5).
4. Docs: `doc/user/apps/gui/ftp.md` gets a "Bookmarks" section (the menu, Add and its
   URL, opening one, Organize, the file and its format, the 100 and 30 limits, passwords never
   written; a hand-written one is used) and Ctrl+B in the keys. If a page lists the dotfiles in
   `$HOME` (`grep -rn "\.gopher-bookmarks\|\.shrc" doc/user`), add `.ftp-bookmarks`.
5. COVERAGE `ftpwin.t`: the new board case, and under "Left out (by hand)": Add (title and
   the URL written, anonymous and with a user, port 21 left out), opening a bookmark on the same
   server (folder only) and on another (reconnect; password dialog for a user), Organize
   (rename, move, delete, Open), the menu after a restart, 31 bookmarks shows "More...", a busy
   window refusing a pick, no HOME.
6. Code map in `.claude/modules/apps/ftp.md` (`ftp_marks.[ch]` if made). Commit; delete
   this plan; move 17.2e2 to Part 2 of `TASKS.md`.

## Tests
- Host: none new beyond 17.2e1's (the program glue is UI; `ftp_url_format` is already tested).
  If `ftp_marks.c` gets a pure helper (the default title from host and folder, the
  same-server test), test it in `programs/wm/ftpwin/test/` (block in `test/host.mk`).
- Board: as in step 3.

## Open
- None.
