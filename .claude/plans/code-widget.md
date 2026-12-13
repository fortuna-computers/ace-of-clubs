# Plan 9.2.19a2: code editor widget

## Goal
The `ui_code` widget on the a1 buffer (`sdk/ui/code/code_buf.c`): drawing with a line-number gutter, scrollbars, keys, mouse, selection, clipboard, undo, bracket matching, find/replace through the app. Needs 9.2.19a1 done.

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (Widget). The model to follow for every pattern (data, sync, blink, scrollbars, clipboard menu) is the text area, `sdk/ui/ui_area.c`; read `modules/apps/ui.md` "Adding a widget" first.

## Public API (append to `sdk/ui/ui_code.h`; events at the end of `ui.h`'s event enum, after `UI_TERM_BELL`)
```c
// Events (ui.h): UI_CODE_CURSOR (arg NULL), UI_CODE_FIND, UI_CODE_REPLACE (arg NULL).
#define UI_CODE_NO_LINE_NUMBERS 0x01
ui_widget *ui_code_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
// ui_widget_set_text loads (cursor 0:0, view top, undo cleared, unmodified).
char *ui_code_text(ui_widget *w, size_t *len);          // malloc'd; NULL + errno
size_t ui_code_replaced(ui_widget *w);                  // U+FFFD made by the last load
int ui_code_line_count(ui_widget *w);
const char *ui_code_line(ui_widget *w, int n, size_t *len);  // valid until the next edit
int ui_code_cursor(ui_widget *w, ui_code_pos *p);
int ui_code_set_cursor(ui_widget *w, ui_code_pos p);    // clamps, clears selection, scrolls
int ui_code_select(ui_widget *w, ui_code_pos anchor, ui_code_pos cursor);  // scrolls
int ui_code_selection(ui_widget *w, ui_code_pos *a, ui_code_pos *b);  // ordered; a==b: none
int ui_code_insert(ui_widget *w, const char *utf8);     // replaces the selection; one step
int ui_code_set_tabs(ui_widget *w, int width, bool spaces);   // width 1..16
int ui_code_set_readonly(ui_widget *w, bool on);
bool ui_code_modified(ui_widget *w);
int ui_code_set_modified(ui_widget *w, bool modified);  // false = save point here
int ui_code_undo(ui_widget *w);  int ui_code_redo(ui_widget *w);
bool ui_code_can_undo(ui_widget *w);  bool ui_code_can_redo(ui_widget *w);
#define UI_CODE_BACKWARD 0x01
#define UI_CODE_ICASE    0x02
#define UI_CODE_WORD     0x04
int ui_code_find(ui_widget *w, const char *needle, unsigned flags);   // 1 found+selected, 0 not
int ui_code_find_again(ui_widget *w, bool backward);    // last needle/flags; 0 if none
int ui_code_replace(ui_widget *w, const char *repl);    // selection == last match: replace, find next
int ui_code_replace_all(ui_widget *w, const char *needle, const char *repl, unsigned flags);
```
All take the widget first and check its proc (EINVAL otherwise); errors via `ui__fail`. Program calls emit no events.

## Behavior
- Layout: bevel 2 px + pad 3 px (as the area), gutter, text. Gutter width = (max(3, digits(lines)) + 1) cells; digits right-aligned, `TEXT_DISABLED` on `FACE`, the cursor's line in `TEXT`; a 1 px `BEVEL_DARK` line at its right. Leave the gutter code in one function so d can add fold boxes.
- Text: one row per buffer line, no wrap; `\t` to the next stop of the tab width; one code point = one cell. Selection `HIGHLIGHT`/`HIGHLIGHT_TEXT`. Cursor: blinking 1 px bar as the area.
- Scrollbars: vertical always, horizontal when the widest line (track a max width, recompute lazily) exceeds the view. Cursor kept in view, 4 cells from the side edges; PgUp/PgDn move by a page.
- Keys (consumed): arrows, Ctrl+Left/Right by word (a1's word moves), Up/Down by line with a goal column (in cells), Home smart (first non-blank ↔ col 0), End, PgUp/PgDn, Ctrl+Home/End, Shift extends, Ctrl+A, Backspace/Delete (Ctrl: word; Backspace inside leading spaces with spaces mode: to the previous stop), Enter (newline + the line's leading whitespace), Tab (spaces to next stop or `\t`; with a multi-line selection: indent those lines, one step), Shift+Tab (outdent the cursor's or selected lines), Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z, Ctrl+F → `UI_CODE_FIND`, Ctrl+H → `UI_CODE_REPLACE`, F3/Shift+F3 → `ui_code_find_again`, clipboard keys through `ui__clip_key`. Ctrl+Tab/Ctrl+Shift+Tab bubble (focus); Ctrl+Enter emits `UI_ACTIVATE` (else bubbles). Read-only: no edits; Tab bubbles.
- Undo runs: every cursor move not caused by typing calls `code_buf_break_run`.
- Mouse: click places (round to the nearest boundary, as the area), drag selects with auto-scroll when outside (reuse the area's timer approach), Shift+click extends, double-click selects `code_buf_word_at` (drag then extends by words), wheel 3 lines; gutter click selects the whole line, drag selects lines.
- Bracket matching: when the char after or before the cursor is one of `()[]{}`, scan (nesting-aware, whole buffer, up to 10,000 lines away) for its partner; draw a 1 px `HIGHLIGHT` box around both. Keep the scan in `code_brackets.c` (pure, a function taking the buffer and a skip callback that b fills to ignore strings/comments).
- Events: `UI_CHANGED` after each user edit; `UI_CODE_CURSOR` after a user move of cursor or selection (and after an edit that moved it).
- Repaint: an in-line edit invalidates that row (plus the gutter on a digit-count change); line inserts/removes invalidate from that row down; scrolling invalidates the view. One bounding rect per widget (core): keep invalidations small.
- Fit: size 0 → 80x25 cells + gutter + bar + borders (`ui__font_cell` of the widget's font).
- Context menu: `ui__clip_menu` (the built-in one), as the area.

## Steps
1. `sdk/ui/code/ui_code.c` (proc, API, drawing), `code_view.c` if it grows past ~700 lines (keys/mouse), `code_brackets.c`. Private header `sdk/ui/code/code_internal.h`.
2. Events in `ui.h`; API in `ui_code.h`.
3. Host test `sdk/ui/test/test_ui_code.c` with its own Makefile lines (model: `test_ui_term`, `kernel/Makefile:298-302`, without vterm).
4. `programs/tests/uitest/uitest.c`: `test_code()` (create, set text, keys through the fake-free real path: set/get text, cursor, undo, find); `uitest` and `uidemo` switch to `${ACE_UI_CODE}` in `kernel/main/rom.cmake:58-59` (it includes `ACE_UI`).
5. `uidemo`: a "Code editor" window (resizable, the widget fills it; a few hundred lines of sample Lua text built in; a label under it shows `Ln x, Col y` and "modified" from `UI_CODE_CURSOR`/`UI_CHANGED`; Ctrl+F opens an input box and calls `ui_code_find`).
6. Code map in `modules/apps/code-editor.md`; COVERAGE.md lines for uitest's new checks; `doc/` pages per `.claude/DOCUMENTATION.md` if a widget page exists for the SDK (grep `doc/` for `ui_area`).

## Tests
Host (`test_ui_code.c`, fake backend): load/text round trip; typing and Backspace emit UI_CHANGED, program calls don't; auto-indent; Tab spaces vs `\t`, Shift+Tab, multi-line indent one undo; smart Home; Up/Down keep the goal column across short lines and tabs; PgDn moves a page; Shift+arrows select; cut/copy/paste through the fake clipboard; Ctrl+Z/Ctrl+Y; read-only refuses edits; gutter width grows at line 1000; horizontal scroll when the cursor passes the right margin; click and gutter click positions; double-click word; bracket match on `f(a[1], {b})` at each bracket, unmatched one no box; Ctrl+F emits UI_CODE_FIND; find/find_again/replace/replace_all (count, one undo); UI_CODE_CURSOR on moves only from the user.
Board: `uitest` `test_code`. By hand (COVERAGE "Checks by hand"): uidemo's window: scroll a long file, drag-select past the edge, wheel, the look of gutter and bracket boxes.

## Open
- Bracket search limit 10,000 lines; the match box look; vertical bar always shown: Andre checks in uidemo.
- Max-width tracking for the horizontal bar recomputed on demand (measure on a 3,000-line file before optimizing).
