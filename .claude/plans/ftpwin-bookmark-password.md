# Plan: FTP bookmarks keep the password (17.2i)

## Goal
Add Bookmark in `ftpwin` saves the session's password in the bookmark's URL
(`ftp://user:pass@host[:port]/folder`), so opening it logs in without the Connect dialog.
Wherever a bookmark's URL is shown, the password is hidden.

## Decisions
`modules/apps/ftp.md` DECISIONS "FTP bookmarks keep the password (17.2i)" (it supersedes the
"never written by `ftpwin`" part of "FTP bookmarks (17.2e)"). What the code needs on top:

- `ftp_url_format` (`sdk/ftp/ftp_url.c:114`) writes `user:pass@` when both `u->user` and
  `u->pass` are non-empty. The password is encoded with the user's rules (`<= 32`, `>= 127`, `%`,
  `:`, `@`, `/` as `%XX`). A password without a user is not written. The only caller,
  `programs/wm/ftpwin/ftp_marks.c:97`, clears `pass` today (`clean.pass[0] = '\0'`). Change the
  header comment at `sdk/ftp/ftp_url.h:22` ("the password left out" -> "the password written
  when there is a user and a password").
- New in `sdk/util/bookmarks.h`, next to `bm_url`:
  ```c
  // url with the password of its user info left out ("s://u:p@h/x" -> "s://u@h/x"), for showing
  // a bookmark on screen. Scheme-neutral: the authority is what follows "://" up to the next
  // '/', '?' or '#' (or the end); in it, from the first ':' before the last '@' up to that '@'
  // is removed. A URL without "://" or without user info is copied as it is. Cut to size - 1
  // bytes at a UTF-8 boundary (size 0 writes nothing). Returns out.
  char *bm_url_display(const char *url, char *out, size_t size);
  ```

## Steps
1. `sdk/ftp/ftp_url.c`: write the password in `ftp_url_format`, and update the header
   comment.
2. `programs/wm/ftpwin/ftp_marks.c` `marks_add`: stop clearing `pass`. `add_bookmark`
   (`ftpwin.c:1027`) copies `app.conn.pass` into `u.pass` when `app.conn.user` is non-empty.
   `app.conn` keeps the password the session logged in with (`ftpwin.c:325`). Remove the
   comment "never the password" at `ftpwin.c:1033`. Leave the `ftp.*` config comment at
   `ftpwin.c:294` as it is: that one still never stores the password.
3. `sdk/util/bookmarks.[ch]`: add `bm_url_display`.
4. Use it everywhere a URL is shown:
   - `ftp_marks.c` `make_label` (a menu label for an empty title): run the URL through
     `bm_url_display` into a local buffer, then strip `ftp://` and cut as today.
   - `sdk/ui/bm/ui_bookmarks.c` `shown()` (an Organize row for an empty title) and the
     Rename prompt (`ui_input_box_run(..., bm_url(...), ...)`). `shown` returns a pointer, so
     give `state` a display buffer, or have the list fill call `bm_url_display` into a
     per-row buffer. Pick whichever is simpler; the list widget may copy the text (check
     `ui_list` before relying on one shared buffer).
   - `ftpwin.c` `open_bookmark`: the `Bad bookmark: %s` box.
5. Docs (same commit):
   - `doc/user/apps/gui/ftp.md`, "Bookmarks": Add Bookmark saves `ftp://[user[:password]@]host[:port]/folder`.
     The bold "the password is never written" becomes: a login with a user saves its password
     too, in plain text. Add a warning that `.ftp-bookmarks` holds passwords readable by
     anyone with the SD card (FAT has no permissions); delete a bookmark to forget its password.
     A bookmark whose password stopped working fails with the login error: delete it and add
     it again. Bookmarks saved before 17.2i have no password and still ask. On screen the
     password is never shown. The "Connect" section's "the password is never kept" stays (it is
     about the `ftp.*` settings).
   - `doc/developer/ftp.md`: `ftp_url_format` writes the password.
   - `doc/developer/util.md`: `bm_url_display`.
6. `.claude/modules/apps/ftp.md` Code map: one line on `bm_url_display` use is enough, if
   the map names `ftp_marks.c`'s functions. `.claude/COVERAGE.md`, "Checks by hand"
   (ftpwin): add a bookmark after a user login, reopen it from the menu (no dialog), check
   the file holds the password and that Organize with an empty title shows `user@host`.
7. Delete this plan file and update the 17.2i row in `TASKS.md` (Planned).

## Tests
- `sdk/ftp/test/test_ftp_parse.c` (next to the format checks at line 61):
  - user `bob`, pass `p@ss:w/d%` -> `ftp://bob:p%40ss%3Aw%2Fd%25@h/`; `ftp_url_parse` of that
    gives back the same user and password.
  - a password with no user -> no user info at all (`ftp://h/`).
  - a user without a password -> `ftp://bob@h/` (as today).
  - a password that makes the URL too long -> -1, ENAMETOOLONG.
- `sdk/util/test/test_bookmarks.c`, `bm_url_display`:
  - `ftp://bob:secret@h:2121/pub` -> `ftp://bob@h:2121/pub`
  - `ftp://bob@h/pub` and `ftp://h/pub` -> unchanged
  - `ftp://h/a:b@c` (`:` and `@` only in the path) -> unchanged
  - `ftp://bob:p%40ss@h/` -> `ftp://bob@h/`
  - `ftp://:pw@h/` -> `ftp://@h/`
  - `gopher://h:70/1/x` (a port, no user info) -> unchanged
  - no `://` (`junk`) -> unchanged
  - size 8 for a longer URL -> the first 7 bytes, NUL-terminated; a cut inside a UTF-8
    sequence backs up to its start; size 0 -> nothing written
- Run `make test` (host). The board battery: `ftpwin.t` doesn't change (the window can't
  be driven). Run `BOARD_TEST_ARGS="ftpwin gopherwin"` to check that both still start.

## Open
- Nothing for Andre. Possible later task: after a failed login from a bookmark with a
  password, offer the Connect dialog (default 4 of the sheet: not in this task).
