# 16.38a: `ui_list` icons, columns and header (SDK)

Goal: a list box can show an icon before each row and split its rows into
columns under a header row. Used by the File Manager in 16.38b
(`plans/files-list-columns.md`).

**Do after 16.28e** (`plans/flicker-scroll-widgets.md`): it changes how
`ui_list` scrolls (pixels moved on the card). If 16.28e is done, the moved
area must be the rows area only, below the header. If 16.28e is not done yet,
stop and tell Andre.

## Decisions

ui.md DECISIONS "List icons and columns (16.38)". What the code needs beyond it:

```c
// sdk/ui/ui.h, in the list box section
typedef struct {
    const char *title;   // copied
    int width;           // pixels; 0: takes what the fixed columns leave (at most one such column)
    int align;           // UI_ALIGN_LEFT, UI_ALIGN_CENTER, UI_ALIGN_RIGHT
} ui_list_column;

int ui_list_set_icon_size(ui_widget *w, int icon_w, int icon_h);   // both 0, or both 1-64
int ui_list_set_icon(ui_widget *w, int index, int slot);           // -1: none, else 0-1023
int ui_list_set_columns(ui_widget *w, const ui_list_column *cols, int n);   // n 0: no columns
```

- Return 0, or -1 with errno, through `ui__fail` (names the call and the
  input) like the tree's setters (`ui_tree.c:767-790`).
- `EINVAL`: not a list box (a drop-down or its popup, `l->popup` or the shared
  store), sizes out of range, slot out of range, row out of range, `n` < 0 or
  > 16 (`UI_LIST_MAX_COLUMNS`), more than one width-0 column, a negative width,
  a bad align, a NULL title. `ENOMEM` when copying titles fails (nothing changed).
- The icon lives in `ui_item` (`ui_internal.h:515-519`): add `int icon`, -1
  for new rows (in `ui_items.c`'s insert). Removing a row removes its icon.
- The icon is drawn at the row's left after `PAD`, centered vertically
  (`ui_draw_image`, as `ui_tree.c:348-349`), then the text 3 px after it
  (the tree's `icon_room`). With columns, the icon is in the first column and
  takes its room from that column.
- `row_h` (`ui_list.c:37`) becomes max(font + 2, icon_h + 2).
- Header: one row of height `row_h`, at the top inside the border, drawn as a
  raised bevel per column with the title aligned like the column, cut to fit.
  `visible_rows`, `row_at`, `ui_list_row_at`, the drop outline, focus rectangle
  and the scroll bar all start below it (the scroll bar spans the rows only).
  Mouse presses on the header do nothing (no select, no drag).
- Column x positions: fixed widths summed; the width-0 column gets
  `text_w - sum` (at least 0; columns past the right edge are clipped). With no
  width-0 column the last column ends where its width says, the rest is blank.
  Each cell is cut with `ui__draw_cut` (`ui_list.c:170`) to its width minus
  2 * `PAD`, then aligned. Cells come from the row's text split on `\t`, no
  copy kept (split while painting).
- `UI_MSG_FIT` (`ui_list.c:423`): height 0 fits 8 rows plus the header row when
  there are columns; width 0 stays `FIT_CELLS` unless columns are set, then the
  sum of the fixed widths + 20 cells for a width-0 column + border and bar.
- Setting icons size or columns relayouts and repaints the whole widget.

## Steps

1. `ui_internal.h` / `ui_items.c`: the `icon` field, -1 on insert.
2. `ui_list.c`: the three calls, row height, header, cells, icons, geometry
   below the header (keep the 16.28e scroll moving only the rows area).
3. `ui.h`: the struct, the prototypes, `UI_LIST_MAX_COLUMNS`, one comment line each.
4. Host tests in `sdk/ui/test/test_ui_list.c` (below).
5. `doc/developer/gui/ui-widgets.md` "List box": the three calls, the struct,
   the header and the `\t` rule, the errors; a short example. If the page has
   checked example blocks, keep `make examples-test` passing.
6. `.claude/modules/apps/ui.md` Code map: one line if a file is added (none expected).
7. `uidemo`'s list window (`programs/tests/uidemo/uidemo.c`): optional, add a
   second list with icons and three columns only if it costs a few lines.
8. `make test`, `make` (firmware builds), commit, delete this plan, update the
   TASKS.md row.

## Tests (host, fake backend)

- Default list: no header, row height font + 2, rows drawn as before (an
  existing paint test still passes unchanged), `\t` in text drawn as is.
- Icon size 16x16 with a font of 8 px: row height 18; 0x0 back: font + 2.
- Errors: size 0x5, 65x1, -1; slot -2, 1024; row out of range; on a drop-down
  (`ui_dropdown_new`): `EINVAL` each, state unchanged.
- `ui_list_set_icon` then insert a row before it: the icon moves with its row;
  remove the row: the next row's icon is its own.
- An icon is drawn at the expected x/y for a visible row with a slot, none for -1.
- Columns {Name 0 left, Size 70 right, Modified 110 left} in a 300 px wide list:
  header titles at the computed x; a row "a\t12 B\t2026-12-15 10:04" draws each
  cell in its column; "12 B" right-aligned; a row "only" draws one cell, the
  rest blank; "a\tb\tc\td" ignores "d"; a long name is cut inside its column.
- Two width-0 columns, 17 columns, a bad align, a NULL title: `EINVAL`.
- `ui_list_set_columns(w, NULL, 0)`: header gone, rows back at the top.
- `ui_list_row_at` on the header: -1; on the first row below it: the top row.
- A click on the header selects nothing and emits no `UI_CHANGED`.
- Fit: height 0 with columns = border + 9 rows; without = border + 8 rows.
- Visible rows count the header out; `ui_list_show` of the last row scrolls so
  it is visible below the header; the scroll bar starts below the header.
- `ui_list_text` returns the full text with its tabs.

## Docs

- Changes `doc/developer/gui/ui-widgets.md` (List box).

## Open

- Nothing provisional.
