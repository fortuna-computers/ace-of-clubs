# Plan: task 9.2.11, text area

A plain multi-line text widget of the widget library (`sdk/ui/`), for forms,
notes and logs. The full editor is 9.8; clipboard is 9.2.13; double-click is
9.2.15 (none of these here). **Needs 9.2.5 (text field) and 9.2.6
(scrollbar), both built.** Read first: DECISIONS "Widget library (9.2)",
"Widget library core (9.2.1)", "Basic widgets (9.2.2-9.2.5)", "Scrollbar,
list box, drop-down, popup menu (9.2.6-9.2.9)", "Text area (9.2.11)"; then
`sdk/ui/ui.h` (text field and scrollbar sections), `sdk/ui/ui_field.c` (the
model to copy: keys, blink timer, cells), `sdk/ui/ui_edit.c` (the buffer),
`sdk/ui/ui_list.c` (a ui_scroll child shown only when needed).

## Decisions taken (Andre, 2026-12-07)

1. **Wrapping is a flag.** Word wrap by default (vertical scrollbar only);
   `UI_AREA_NOWRAP`: lines run past the edge, with a horizontal scrollbar too.
2. **Logs: read-only, append and a cap.** `ui_area_set_readonly`;
   `ui_area_append` adds at the end and follows it when the view was at the
   bottom; past the byte limit it drops whole lines at the start.
3. **Enter inserts `\n`; Ctrl+Enter emits `UI_ACTIVATE`** (with no callback it
   goes on to the window's default widget, as the field's Enter does). In
   read-only mode a plain Enter does the same as Ctrl+Enter.
4. **Tab inserts `\t`; Ctrl+Tab (Ctrl+Shift+Tab) moves the focus.** A `\t` is
   drawn as spaces to the next multiple of 8 cells. In read-only mode Tab
   moves the focus like in any other widget.
5. **Default limit 16 KB** (16384 bytes of UTF-8; 0: none).
6. **`ui_widget_set_text` puts the cursor at 0 and the view at the top.**
7. **Up/Down and Home/End follow the rows on screen** (wrapped rows), keeping
   the column Up/Down came from; Ctrl+Home/End go to the text's ends.

Chosen while planning (Claude, small): one code point = one cell (font 0 is
fixed width, as in the field); `\r` is dropped from all text that comes in
(set, append, typing), so `\r\n` becomes `\n`; scrollbars show only when
needed; read-only keeps the blinking cursor and the selection (keyboard and
mouse move them; copying comes in 9.2.13); read-only background is FACE
instead of FIELD; no undo; no focus rectangle (the cursor shows the focus,
as in the field).

## API (`sdk/ui/ui.h`, new section "Text area (task 9.2.11)")

```c
// A multi-line text area: the text field's keys and mouse, over rows.
// Word wrap (a long word breaks at the edge) unless UI_AREA_NOWRAP; a
// vertical scrollbar (and with NOWRAP a horizontal one) shows only when
// needed. '\t' is drawn to the next multiple of 8 cells; '\r' is dropped
// from text that comes in. Keys: arrows (Ctrl+Left/Right by word), Up/Down
// and Home/End by row on screen, PgUp/PgDn, Ctrl+Home/End, Shift extends,
// Ctrl+A, Backspace/Delete (Ctrl: a word), Enter inserts '\n', Tab inserts
// '\t', Ctrl+Tab and Ctrl+Shift+Tab move the focus. Ctrl+Enter emits
// UI_ACTIVATE (arg NULL); with no callback it goes on to the window's
// default widget. UI_CHANGED (arg NULL) after each edit by the user; the
// program's calls never emit. ui_widget_set_text puts the cursor at 0 and
// the view at the top. A width of 0 fits 40 cells and the scrollbar, a
// height of 0 fits 6 rows.
#define UI_AREA_NOWRAP 0x01
ui_widget *ui_area_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
// Read-only: no typing; Tab moves the focus and Enter acts as Ctrl+Enter.
// The program can still set and append.
int ui_area_set_readonly(ui_widget *w, bool on);
// The limit in bytes of UTF-8 (default 16384; 0: none). Lowering it cuts
// the end at a whole code point; ui_widget_set_text beyond it: EINVAL;
// typing beyond it is refused (nothing changes, no UI_CHANGED).
int ui_area_set_max_length(ui_widget *w, size_t bytes);
// Add utf8 at the end. Past the limit, whole lines go from the start (an
// append longer than the limit alone keeps its tail, from a line start if
// one fits). The cursor and selection keep their text (moved to 0 if
// theirs went). If the last row was visible, the view goes to the end.
// EINVAL for invalid UTF-8; ENOMEM.
int ui_area_append(ui_widget *w, const char *utf8);
// As ui_field_select / ui_field_selection; select scrolls to show the cursor.
int ui_area_select(ui_widget *w, size_t start, size_t end);
int ui_area_selection(ui_widget *w, size_t *start, size_t *end);
```
Calls on another kind of widget: `EINVAL`, logged (as the field's).

## Rows: `sdk/ui/ui_rows.c` (pure, host-tested; declared in `ui_internal.h`)

The layout of a string into rows, with no widgets and no drawing:
```c
typedef struct {
    size_t *start;   // byte offset of each row's first code point (malloc'd)
    int n, cap;      // rows (at least 1: "" is one empty row)
    int widest;      // cells of the widest row (for NOWRAP's horizontal bar)
} ui_rows;
int ui__rows_layout(ui_rows *r, const char *s, int cells, bool wrap);   // 0 or ENOMEM
void ui__rows_free(ui_rows *r);
int ui__rows_find(const ui_rows *r, size_t byte, bool row_end);   // the row of a byte
int ui__rows_col(const ui_rows *r, const char *s, int row, size_t byte);  // cells, tabs expanded
size_t ui__rows_byte(const ui_rows *r, const char *s, int row, int col);  // nearest boundary, clamped to the row's end
size_t ui__rows_end(const ui_rows *r, const char *s, int row);   // before its '\n' or its break
```
Rules:
- A `\n` ends a row; the text after the last `\n` is a row even when empty.
- Wrap (cells >= 1): a row takes code points while they fit in `cells`.
  When the next one doesn't fit, break after the last space or tab in the
  row (that space stays at the row's end and may stick out past the edge:
  it isn't drawn); with none, break before the code point that doesn't fit
  (a long word is cut at the edge). A row always takes at least one code
  point. Tabs count from the row's start.
- NOWRAP: one row per line; tabs count from the line's start.
- **Row-end affinity.** At a wrap break, the byte where row k+1 starts is
  also the end of row k. `row_end` true picks row k (the cursor drawn after
  the last cell of row k). The widget keeps a `bool at_row_end` set by End
  and by Up/Down landing on a row's end, cleared by every other move or
  edit. `ui__rows_end` of a wrapped row is the next row's start.
- Layout is done again on every change of text or width (whole text; 16 KB
  is small: measure before optimizing).

## Buffer additions: `sdk/ui/ui_edit.c` (pure, host-tested)

```c
// Add s at the end without touching the cursor or the selection. Past max,
// whole lines go from the start (see ui_area_append); cur and anchor move
// back by what went (0 when theirs went). 0, or ENOMEM.
int ui__edit_append(ui_edit *e, const char *s);
```
`\r` dropping is a small helper in `ui_area.c` (a copy without `\r`) used by
set (`UI_MSG_SET_TEXT`), append and CHAR. Word moves use `ui_edit`'s rule
(`\n` and `\t` are not word characters, so Ctrl+arrows stop at line ends).

## Widget: `sdk/ui/ui_area.c`

State: `ui_edit ed` (borrowing `w->text` as the field does: `sync_in` /
`sync_out`), `ui_rows rows`, `bool wrap, readonly, at_row_end`, `int top`
(first visible row), `int left` (first visible cell, NOWRAP), `int goal`
(column for Up/Down, -1: none), the blink timer as in the field, `vbar` and
`hbar` (ui_scroll children, hidden until needed), drag state.

- **Geometry.** Border 2 (sunken bevel), padding 3 as the field. Visible rows
  = inner height / font height; visible cells = inner width / cell width,
  at least 1. Relayout: lay out at the full width; if rows don't fit, show
  `vbar` and lay out again at the narrower width; with NOWRAP, show `hbar`
  if `widest` > visible cells (which may in turn need `vbar`: check twice).
  When both show, the corner square is FACE. Ranges: vbar (0, n, visible,
  top), hbar (0, widest + 1, visible cells, left). Their UI_CHANGED sets
  `top`/`left` and invalidates.
- **Keeping the cursor in view.** After each key and each program call that
  moves it: rows scroll so the cursor's row is visible; with NOWRAP, `left`
  moves so its cell is visible (the field's margin rule).
- **Keys** (KEY_DOWN, Shift extends, as the field): Left/Right, Ctrl+word;
  Up/Down: row ± 1 at `goal` (set from the current column when -1); PgUp/PgDn:
  ± (visible rows - 1) rows at `goal`, and `top` moves by the same; Home/End:
  the row's start / `ui__rows_end` (End sets `at_row_end`); Ctrl+Home/End;
  Ctrl+A; Backspace/Delete (+Ctrl); Enter / KP Enter (no mods) inserts `\n`;
  Tab (no mods) inserts `\t`; Ctrl+Tab: `ui__focus_next(window, +1)`,
  Ctrl+Shift+Tab: -1; Ctrl+Enter: `ui_emit(UI_ACTIVATE)`, and when it returns
  0 send `UI_MSG_DEFAULT_KEY` to the window's default widget: add a small
  internal `ui__window_default_key(ui_widget *w, ui_key *k)` in
  `ui_window.c` (the `default_key` it has, reachable from any widget of the
  window) rather than faking a key. Esc and other keys: return 0 (bubble).
  Read-only: no inserting or deleting, Tab returns 0, Enter acts as Ctrl+Enter;
  moves and Ctrl+A work. CHAR: printable code points as in the field (no
  `\r`); refused past the limit with no UI_CHANGED.
- **Mouse.** Press: focus, cursor to the nearest boundary of the clicked row
  and cell (below the last row: the end; Shift extends); capture and drag
  to select; dragging above or below the text area scrolls one row per
  move event (as the list does). Wheel: 3 rows, cursor untouched.
- **Paint.** Bevel; background FIELD (FACE when read-only or disabled); for
  each visible row, the cells from `left`: normal runs FIELD_TEXT, selected
  runs on HIGHLIGHT with HIGHLIGHT_TEXT (TEXT_DISABLED when disabled); tabs
  drawn as spaces (draw by runs, like `draw_cells` in the field); the
  cursor (1 px wide, as the field) when focused and in its blink half.
  Invalidate the whole widget on a change (optimize only after measuring).
- **Messages:** CREATE (scrollbars, layout), DESTROY (free rows, the timer),
  SET_TEXT (drop `\r`, refuse past the limit with EINVAL, cursor 0, top 0,
  left 0), RESIZE (relayout, keep the cursor's row in view), FIT (0 sizes as
  in the API), FOCUS_IN/OUT and window focus (blink sync as in the field),
  ENABLE, THEME (invalidate).

## Steps

1. `ui_rows.c` + `sdk/ui/test/test_ui_rows.c`; `ui__edit_append` + tests in
   `test_ui_field.c` (or a new `test_ui_edit.c` if it reads better).
2. `ui__window_default_key` in `ui_window.c`.
3. `ui_area.c`, the API in `ui.h`, `sdk/ui/test/test_ui_area.c` (fake backend).
   Add the new tests to the list in `kernel/Makefile` (`for t in test_ui ...`,
   line ~265). Sources are picked up by the SDK's wildcard (`ace.mk`).
4. `uitest` (`test_areas`), `uidemo` (a notes area and a read-only log fed
   by a 1 s timer), the `ui.t` header comment.
5. Host `make test`, then `BOARD_TEST_ARGS="ui" make board-test`; a look by
   hand with `uidemo` is for Andre (STATUS "Ask Andre to try").
6. Docs (DEVELOP's part): the `ui.h` comments; the gui.md Code map lines for
   `ui_rows.c`, `ui_area.c` if the map lists `sdk/ui/` files.

## Tests

Host, `test_ui_rows.c`: "" is one row; "a\n" is two rows; wrap at the last
space; a word longer than the width is cut; a line of exactly `cells` cells
is one row (no empty row after it); trailing spaces stick out and don't
make a row; a tab expands to 8 and wraps when it doesn't fit; multi-byte
UTF-8 is one cell each; width 1; NOWRAP: one row per line and `widest`;
`find` with and without row-end affinity at a break; `col`/`byte` round
trip, a column inside a tab goes to its nearer side, a column past the end
clamps to the row's end.

Host, `ui__edit_append`: no limit; under the limit; over it drops whole
lines from the start; one append longer than the limit keeps its tail from
a line start (or a code point start when no `\n` fits); cur/anchor move back
and go to 0 when their text went.

Host, `test_ui_area.c` (fake backend): typing and UI_CHANGED once per edit;
Enter inserts `\n`; Tab inserts `\t`; Ctrl+Tab and Ctrl+Shift+Tab move the
focus; Ctrl+Enter emits UI_ACTIVATE, and with no callback the default
button gets clicked; read-only: chars, Backspace, Enter-insert and Tab-insert
ignored, Tab moves the focus, Enter acts as Ctrl+Enter, arrows move; Up/Down
keep the goal column through a shorter row; Home/End on a wrapped row (End
draws at the row's end, not the next row's start); PgDn, Ctrl+End; the
vertical bar appears when the rows don't fit and the wrap width shrinks for
it; NOWRAP shows the horizontal bar for a wide line and scrolls to the
cursor; scrollbar drags move the view; set_text: cursor 0, view top, `\r\n`
-> `\n`, past the limit EINVAL; typing past the limit: no change, no
UI_CHANGED; lowering the limit cuts; append follows the end when at the
bottom and not when scrolled up, with no UI_CHANGED; a click puts the
cursor at the nearest boundary (and at the end below the last row); a drag
selects; the wheel scrolls 3 rows and keeps the cursor; resize relayouts;
calls on a button: EINVAL; destroy frees (no leak under the fake backend's
checks, if it has them).

Board, `uitest`: an area with text drawn against the real WM (no batch
refused); `ui_area_set_max_length(w, 1024)` then 200 appends of a numbered
line: the text is at most 1024 bytes, starts at a line start, and ends with
the last line; NOWRAP area drawn. `ui.t` still expects `0 failed`.

## Size

About 600 lines in `ui_area.c`, 150 in `ui_rows.c`, 40 in `ui_edit.c`,
400 of host tests, 60 in uitest/uidemo: one task.

## Stays open (record in OPEN_QUESTIONS when built)

- A flag to swap Tab and Ctrl+Tab (focus vs insert) for forms: not built.
- Whole-widget repaint per key and whole-text relayout per change: fine at
  16 KB; measure on the board if a log with a high limit feels slow.
- Selection over a line's end shows nothing for the `\n` (Notepad style).
- No undo (9.8), no copy/paste (9.2.13), no double-click word select (9.2.15).
