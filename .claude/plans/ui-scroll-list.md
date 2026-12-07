# Plan: tasks 9.2.6 and 9.2.7, scrollbar and list box

Two widgets of the widget library (`sdk/ui/`). The scrollbar is a widget of
its own and the list box's (and later the text area's, 9.2.11) child.
**Needs 9.2.1 built** (`.claude/plans/ui-core.md` until developed, then its
commit message and `.claude/modules/apps/ui.md`); the list box also uses
9.2.2's conventions (`UI_CHANGED`/`UI_ACTIVATE`, `ui_emit`'s return value,
size-0 fit, `ui_utf8.c`; `ui-label-button.md`). Read DECISIONS "Widget
library (9.2)", "Widget library core (9.2.1)", "Basic widgets (9.2.2-9.2.5)"
and "Scrollbar, list box, drop-down, popup menu (9.2.6-9.2.9)" first. Do
9.2.6, commit, then 9.2.7, commit.

## Decisions taken (Andre, 2026-12-07)

1. **Scrollbar model:** min / max / page / value, like Win32's SCROLLINFO.
   `value` runs from `min` to `max - page`; the thumb's length is
   `page / (max - min)` of the trough.
2. **Scrollbar input:** arrow buttons at both ends (one step, auto-repeat),
   a press in the trough moves one page (auto-repeat), dragging the thumb.
   **Not focusable:** the widget that owns it handles the keys.
3. **`UI_CHANGED` on every value change by the user**, each step of a drag
   included (content follows live). Program calls are silent.
4. **List rows:** one line of UTF-8 text plus an `intptr_t` value per row;
   the list keeps copies of the strings.
5. **Multi-selection is "extended"**: click selects one row, Ctrl+click
   toggles, Shift+click selects a range; Shift+arrows extend, Ctrl+Space
   toggles the focused row.
6. **Keys:** Enter emits `UI_ACTIVATE` (bubbles to the default button when
   no callback is set, like the field); the wheel scrolls 3 rows without
   touching the selection. No type-ahead.

## Core addition

```c
void ui_widget_invalidate_rect(ui_widget *w, int x, int y, int width, int height);  // widget coords
```
Marks only that part dirty (merged into the widget's bounding rectangle,
as 9.2.1 does). `PAINT`'s rectangle tells the proc what to draw; the list
paints only the rows it touches. Cut to the widget; empty: nothing.

## Scrollbar (9.2.6), `ui_scroll.c`

```c
#define UI_SCROLL_SIZE 16                      // the bar's thickness
ui_widget *ui_scroll_new(ui_widget *parent, int x, int y, int w, int h, bool vertical);
int ui_scroll_set(ui_widget *w, int min, int max, int page, int value);  // silent
int ui_scroll_set_value(ui_widget *w, int value);                        // silent, clamped
int ui_scroll_value(ui_widget *w);
int ui_scroll_set_step(ui_widget *w, int step);                          // arrow step; default 1
// UI_CHANGED, arg NULL: the user changed the value (read it with ui_scroll_value)
```
- Size 0 in the thickness (w for vertical, h for horizontal) =
  `UI_SCROLL_SIZE`; 0 in the length: `EINVAL`, logged.
- `ui_scroll_set`: `max < min`, `page < 0` or `step < 1`: `EINVAL`, logged.
  `value` is clamped to `[min, max(min, max - page)]` (silent: the program
  asked). New scrollbar: 0, 100, 10, 0. Wrong kind of widget: `EINVAL`
  (like `ui_check_get`).
- **Look** (Win95-like): arrow buttons are squares (thickness x thickness)
  with a raised bevel and a triangle in TEXT (drawn with lines; sunken and
  moved 1,1 while held); the trough is a plain BEVEL_LIGHT fill (no
  dither pattern); the thumb is a raised bevel on FACE, at least
  8 px long. Thumb position: `(value - min) / (max - min - page)` of the
  free trough length.
- **Nothing to scroll** (`max - min <= page`) or disabled: no thumb, arrows
  in TEXT_DISABLED, input ignored.
- **Mouse** (left button): arrow press: one step, then after 400 ms one
  step every 50 ms while held and the pointer is on that arrow (constants
  `UI_REPEAT_DELAY_MS`, `UI_REPEAT_MS` in the library; a `ui_timer`).
  Trough press: one page toward the pointer, repeated the same way until
  the thumb reaches the pointer. Thumb press: drag; the value follows the
  pointer along the bar (offset from where the thumb was grabbed), clamped.
  Release or a lost capture stops it all (cancel the timer). Each change:
  invalidate, then `UI_CHANGED`.
- **Wheel** on the bar: 3 steps (handled, doesn't bubble).
- Timer cancelled on destroy, disable, hide.

## List box (9.2.7), `ui_list.c` (row store in `ui_items.c`)

```c
#define UI_LIST_MULTI 0x01
ui_widget *ui_list_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
int ui_list_add(ui_widget *w, const char *utf8, intptr_t data);              // index, or -1
int ui_list_insert(ui_widget *w, int index, const char *utf8, intptr_t data); // index = count: append
int ui_list_remove(ui_widget *w, int index);
int ui_list_clear(ui_widget *w);
int ui_list_count(ui_widget *w);
const char *ui_list_text(ui_widget *w, int index);   // NULL + EINVAL out of range
intptr_t ui_list_data(ui_widget *w, int index);      // 0 + EINVAL out of range
int ui_list_set_text(ui_widget *w, int index, const char *utf8);
int ui_list_set_data(ui_widget *w, int index, intptr_t data);
int  ui_list_selected(ui_widget *w);                 // the first selected row, -1: none
bool ui_list_is_selected(ui_widget *w, int index);
int  ui_list_select(ui_widget *w, int index, bool on);  // silent; single mode: on clears the others
int  ui_list_select_none(ui_widget *w);              // silent
int  ui_list_current(ui_widget *w);                  // the focused row (keyboard cursor), -1: empty
int  ui_list_show(ui_widget *w, int index);          // scroll so the row is visible
// UI_CHANGED, arg NULL: the user changed the selection
// UI_ACTIVATE, arg NULL: Enter (ui_emit returns 0: Enter bubbles)
```
- Row store (`ui_items.c`, pure, host-tested): a growable array of
  `{ char *text; intptr_t data; bool selected; }`. The drop-down (9.2.8)
  uses it too. Invalid UTF-8: `EINVAL`, logged; `\n` in a row is shown as
  is (no split). Bad index: `EINVAL`, logged.
- Removing rows shifts the selection with them; removing the current row
  moves the current row to the next (or the last). The program's calls
  never emit.
- **Layout:** row height = font height + 2; 2 px inside a sunken bevel;
  text at 2 px padding, cut by the clip (no horizontal scroll). A vertical
  `ui_scroll` child at the right edge, shown only when the rows don't fit
  (a resize, add or remove shows or hides it); its page = visible rows, its
  value = the top row. The list follows its `UI_CHANGED` (through `ui_on`
  on the child, inside the list).
- **Look:** FIELD background, FIELD_TEXT text; selected rows HIGHLIGHT with
  HIGHLIGHT_TEXT. When focused: dotted focus rectangle (`ui_draw_focus`)
  around the current row (drawn even on an empty list: around the first
  row's place). Disabled: FACE background, TEXT_DISABLED, selection drawn
  in TEXT_DISABLED on FACE, not focusable.
- **Fit:** w 0 = 20 cells + 4 + `UI_SCROLL_SIZE`; h 0 = 8 rows + 4.
- **Focusable.** Clicks focus it.
- **Single mode:** click / arrows / PgUp / PgDn / Home / End move the
  current row and select it; `UI_CHANGED` when the selected row changed.
- **Multi mode (extended):** click: only that row selected, it becomes the
  anchor and current; Ctrl+click: toggles it, anchor = it; Shift+click:
  rows from anchor to it selected, the others cleared; Ctrl+Shift+click:
  the range added to the selection. Arrows (and PgUp/PgDn/Home/End): like a
  click on the new row; Shift+them: like Shift+click; Ctrl+them: move the
  current row only; Space: like a click on the current row (if not
  selected); Ctrl+Space: toggle it. `UI_CHANGED` once per action that
  changed the set.
- Drag (left button held): moves the current row with the pointer (single:
  selection follows; multi: like Shift+click from the anchor); above or
  below the list it scrolls one row per motion event.
- PgUp/PgDn move by visible rows - 1. Moves keep the current row visible
  (scroll only as much as needed).
- Wheel: 3 rows (`ui_scroll_set_value` on the child, then repaint).
- Enter / keypad Enter: `ui_emit(w, UI_ACTIVATE)`; 0 returned: bubble.
  Tab, Esc and the rest bubble.
- **Repaint:** a selection change invalidates only the rows that changed
  (`ui_widget_invalidate_rect`); scrolling repaints the visible rows (the
  card has no scroll in GUI mode).

## Programs

- `uidemo`: a standalone horizontal scrollbar (a label shows its value), a
  single list of 30 rows (activate prints the row), a multi list, a
  disabled list.
- `uitest`: a mode creating a scrollbar and both lists, adding 200 rows,
  scrolling (`ui_list_show`), flushing against the real WM (no WM error
  after `wm_sync`).

## Tests (host, `sdk/ui/test/`)

- `ui_widget_invalidate_rect`: only that widget, rectangle cut to it,
  `PAINT` gets it.
- Scrollbar: `ui_scroll_set` clamps the value, refuses bad ranges and step;
  silent calls; arrow click = one step and `UI_CHANGED` once; held arrow
  repeats after 400 ms then every 50 ms (drive timers through
  `ui_next_timeout`/the fake clock), stops on release and when the pointer
  leaves the arrow; trough click = one page, repeat stops at the thumb;
  drag moves the value with the grab offset, clamped at both ends; no
  `UI_CHANGED` when the value didn't move (at the end); nothing to scroll:
  no thumb, presses ignored; thumb length and position for a few ranges
  (and the 8 px minimum); horizontal the same; wheel 3 steps; disabled
  ignores input; destroy while repeating cancels the timer.
- `ui_items.c`: add, insert at 0 / middle / end, remove (selection shifts),
  clear, set text/data, bad index, invalid UTF-8.
- List single: click selects and emits once; click on the selected row: no
  `UI_CHANGED`; arrows, PgUp/PgDn, Home/End move and scroll as needed; at
  the ends nothing; Enter with and without `UI_ACTIVATE` (default button);
  wheel scrolls, selection kept; empty list: keys do nothing, focus drawn.
- List multi: click, Ctrl+click, Shift+click ranges both ways,
  Ctrl+Shift+click adds, Shift+arrows extend from the anchor, Ctrl+arrows
  move the current row only, Space, Ctrl+Space; one `UI_CHANGED` per
  action; drag selects a range.
- Scrollbar child: hidden while the rows fit, shown after enough adds,
  hidden again after removes; its page and value follow resize and
  `ui_list_show`; dragging it scrolls the list.
- Repaint: a selection move invalidates two rows' rectangles only.
- Disabled: no focus, no input, disabled colors.

Board: `ui.t` runs the new uitest mode.

## Steps

1. `ui_widget_invalidate_rect`, host tests.
2. Scrollbar, host tests, `uidemo`, uitest mode; commit 9.2.6.
3. `ui_items.c`, list box, host tests, `uidemo`, uitest mode; board run of
   `ui.t`; commit 9.2.7.
4. Docs: `.claude/modules/apps/ui.md` (both widgets, the row store),
   COVERAGE.md.

## Open (record in OPEN_QUESTIONS if still open after building)

- Repeat timings (400/50 ms), 8 px minimum thumb, row height font + 2:
  library constants; Andre checks the feel on the board.
- No horizontal scroll in the list, no type-ahead, no owner-drawn rows,
  no double-click (9.2.15 adds it, as `UI_ACTIVATE`).
- No right-click selection yet: 9.2.9's plan adds it.
