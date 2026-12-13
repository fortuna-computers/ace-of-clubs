# Plan: 9.4d4 Notepad: find, replace, go to, time/date, font, settings

## Goal
Enable the menu items 9.4d3 left disabled: Find (Ctrl+F), Find Next (F3), Find
Previous (Shift+F3), Replace (Ctrl+H), Go To (Ctrl+G), Time/Date (F5), Format >
Font; and remember Word Wrap, Status Bar and the font in `[notepad]`. One
layer (the program), one tested commit. Effort M.

Needs 9.4d3, 9.4d2 (`ui_find_dialog_run`) and 9.2.20 (`ui_font_dialog_run`).
Check they are in (`grep -n "ui_find_dialog_run\|ui_font_dialog_run" sdk/ui/ui.h`,
`ls programs/notepad`); if not, stop and say so.

## Decisions
See `modules/apps/notepad.md`, Decisions, "Notepad (9.4d)". What the code needs
beyond it:

```c
// np_text.h (pure, host-tested)
// The next match of what in text from off (the selection's end going down,
// its start going up), flags UI_FIND_CASE/WORD/UP/WRAP (ui.h; np_text.c
// takes them as plain unsigned so the host test needs no ui.h: define
// NP_FIND_* with the same values and a static_assert in notepad.c).
// true and [*s, *e) when found.
bool np_find(const char *text, size_t len, size_t off, const char *what,
             unsigned flags, size_t *s, size_t *e);
// A copy of text with every match of what replaced by with (flags CASE and
// WORD; UP and WRAP ignored), *count = the matches. malloc'd; NULL on ENOMEM.
char *np_replace_all(const char *text, const char *what, const char *with,
                     unsigned flags, size_t *count);
// "HH:MM YYYY-MM-DD" of t in local time (out >= 17 bytes).
void np_time_date(char *out, size_t size, time_t t);
```

- Whole word: the match's neighbours are not word characters (ASCII letters,
  digits, `_`, and any byte >= 0x80, as `ui_edit.c`'s `is_word`).
- Case folding: ASCII letters only.
- Find from the selection: down starts at the selection's end, up ends at
  its start, so repeated Find Next walks the matches.
- Not found: a box "Cannot find "what"" (`UI_MB_INFO`) over the find dialog if
  it's open, else over the window; the selection stays.
- Replace (one): if the selection is exactly a match of what (by the flags),
  `ui_area_replace` it with `with`, then find the next; else just find the
  next (Windows' behavior).
- Replace All: `np_replace_all` on `ui_widget_text`, then one
  `ui_area_replace(area, 0, len, new)` (one undo step); EFBIG past `NP_MAX`:
  a box "The result is too big (N KB)"; a box "Replaced N occurrences" (0:
  "Cannot find").
- F3 / Shift+F3 with no request yet: open the Find dialog. Shift+F3 sets UP
  on a copy of the last request. The last request lives for the process.
- Find dialog's initial "Find what": the selection if it is non-empty, on
  one line and fits `UI_FIND_TEXT_MAX`, else the last request's.
- Go To: `ui_input_box_run(win, "Go To Line", "Line number:", buf, ...)`,
  filled with the current line; not a number or past the last line: a box
  "The line number is beyond the total number of lines" (Windows' text) and
  the input box again; disabled (greyed) while word wrap is on.
- Time/Date: `ui_area_replace` over the selection with `np_time_date(time(NULL))`.
- Font: `ui_font_dialog_run(win, NULL, &font)`, `ui_widget_set_font(area, font)`
  (and the status bar keeps font 0).
- Settings: read at start with `ace_config_get("notepad", key, ...)` (as
  `programs/term/term.c:85`), bad values -> default; written with
  `ace_config_set` when the user changes them; `wrap`, `statusbar` are 0/1,
  `font` 0-4. Defaults in `programs/etc/system.conf`, a `[notepad]` section
  after `[term]` with comments in its style.

## Steps
1. `np_text.[ch]`: `np_find`, `np_replace_all`, `np_time_date`; host tests.
2. `notepad.c`: the items enabled (Go To greyed with wrap), the find and
   replace handlers (`ui_find_dialog_run` with a callback doing the work on
   each `UI_FIND`), F3 / Shift+F3, Go To, Time/Date, Font, the settings.
3. `programs/etc/system.conf`: `[notepad]`. Check that `doc/user/configuration.md`
   lists the sections and add `[notepad]` there.
4. Board test `test/board/notepad.t`: `config notepad.wrap` style check that
   the defaults are readable (if `config` gets keys from `system.conf`: see
   `test/board/config.t`); the rest by hand (COVERAGE.md "Checks by hand":
   Find, Replace, F3, Go To, Font, the settings kept after a restart).
5. Docs: `doc/user/apps/gui/notepad.md` (the new commands, the keys, the
   `[notepad]` keys); `modules/apps/notepad.md` Code map if files were added.
6. Build, `make test`, `make board-test BOARD_TEST_ARGS="notepad config"`,
   commit, delete this plan, update the TASKS.md row (all of 9.4d done: move
   it to Part 2).

## Tests (host)
- `np_find` down: "abcabc" from 0 "bc" -> [1,3); from 3 -> [4,6); from 6
  without WRAP: false; with WRAP -> [1,3).
- Up: from 6 -> [4,6); from 4 -> [1,3); from 1 without WRAP: false; with WRAP
  -> [4,6).
- CASE: "ABC" finds "abc" only without CASE.
- WORD: "cat concat cat_x cat." "cat" -> [0,3) then [17,20) (not inside
  "concat", not "cat_x").
- UTF-8: "é" next to a word letter is a word character; finding "é" works.
- `what` longer than the text: false; empty `what`: false.
- `np_replace_all`: "aXbXc" X->YY = "aYYbYYc", count 2; with "" deletes;
  WORD and CASE honored; no match: count 0, same text; a replacement that
  contains `what` ("a" -> "aa") doesn't loop.
- `np_time_date`: a fixed `time_t` (TZ=UTC) -> the expected string.

## Open
- Replace All on a 64 KB text builds a second 64 KB copy (fine in PSRAM).
- No "Find" history across runs (not in `[notepad]`).
