# Widget reference

The widgets of the widget library ([`ui.h`](ui.md)), with their functions and
events. The [index](widgets.md) lists them at a glance. In every constructor, `x`
and `y` are in the parent's coordinates, and a width or height of 0 means "fit
the content" unless said otherwise. Constructors return `NULL` and other calls
-1, with `errno`.

## Label

```c fragment
ui_widget *ui_label_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
int ui_label_set_align(ui_widget *w, int align);   // UI_ALIGN_LEFT, _CENTER, _RIGHT
```

Static text: lines split on `\n`, no word wrap, text past the width is clipped.
Not focusable; mouse and keys pass to the parent. Drawn in the text color, or the
disabled color when the label is disabled. Change the text with
`ui_widget_set_text`.

## Button

```c fragment
ui_widget *ui_button_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
```

A push button. `UI_CLICKED` when pressed and released over it with the left
button, with Space, with Enter while focused, or when it is the window's default
(Enter) or cancel (Esc) widget.

## Check box and radio button

```c fragment
ui_widget *ui_check_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
int ui_check_set(ui_widget *w, bool on);
bool ui_check_get(ui_widget *w);

ui_widget *ui_radio_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
int ui_radio_set(ui_widget *w);
bool ui_radio_get(ui_widget *w);
ui_widget *ui_radio_selected(ui_widget *parent);
```

A **check box** has two states; `UI_CHANGED` when the user toggles it (mouse or
Space). `ui_check_set` is silent.

**Radio buttons** sharing a parent form one group: at most one is selected, the
group is one Tab stop and the arrow keys move the selection. A new radio is not
selected. `UI_CHANGED` on the radio the user selected. `ui_radio_set` selects
one and clears the rest of its group, silently. `ui_radio_selected` gives the
selected radio among a parent's children (`NULL`, with `errno` 0, when none).
To have several groups, put each in its own [group box](#group-box).

## Text field

```c fragment
ui_widget *ui_field_new(ui_widget *parent, int x, int y, int w, int h);
int ui_field_set_password(ui_widget *w, bool on);
int ui_field_set_max_length(ui_widget *w, size_t bytes);
int ui_field_select(ui_widget *w, size_t start, size_t end);
int ui_field_selection(ui_widget *w, size_t *start, size_t *end);
```

A single-line text field with a cursor (blinking), a selection (Shift+arrows,
mouse drag, Ctrl+A) and Ctrl+arrows by word. A double-click selects the word
under the pointer (or the run of blanks or punctuation; in a password field,
all the text), and a drag that follows extends the selection by whole words.
The text is UTF-8 (set with
`ui_widget_set_text`, which puts the cursor at the end; read with
`ui_widget_text`). `UI_CHANGED` after each edit by the user; `UI_ACTIVATE` on
Enter: with a callback set, Enter stops there, otherwise it goes on to the
window's default widget. A width of 0 fits 20 cells.

`ui_field_set_password` shows one `*` per character (and refuses cut and copy).
`ui_field_set_max_length` limits the text in bytes (default 255; 0: none).
`ui_field_select` selects bytes `start` to `end`; `ui_field_selection` reads the
selection (`start == end` when none). The field has a built-in context menu with
undo, cut, copy, paste and select all. Ctrl+Z, Alt+Backspace and Ctrl+Y undo
and redo (see [Undo](ui.md#undo)).

## Text area

```c fragment
#define UI_AREA_NOWRAP 0x01
ui_widget *ui_area_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
int ui_area_set_readonly(ui_widget *w, bool on);
int ui_area_set_theme(ui_widget *w, const ui_text_theme *t);
int ui_area_set_max_length(ui_widget *w, size_t bytes);
int ui_area_append(ui_widget *w, const char *utf8);
int ui_area_select(ui_widget *w, size_t start, size_t end);
int ui_area_selection(ui_widget *w, size_t *start, size_t *end);
int ui_area_replace(ui_widget *w, size_t start, size_t end, const char *utf8);
int ui_area_set_wrap(ui_widget *w, bool on);
```

A multi-line text area: the text field's keys and mouse (double-click
included; a line break is never part of the word), over rows. Words wrap
(a long word breaks at the edge) unless `UI_AREA_NOWRAP`; a vertical scroll bar
(and, with no wrap, a horizontal one) shows only when needed. Keys: arrows,
Home and End by row, PgUp and PgDn, Ctrl+Home and Ctrl+End, Shift extends,
Enter inserts a newline, Tab inserts a tab (Ctrl+Tab moves the focus),
Ctrl+Enter emits `UI_ACTIVATE`. `UI_CHANGED` after each edit by the user.
`ui_area_set_max_length` sets the limit in bytes (default 16384).
`ui_area_append` adds text at the end (past the limit, whole lines go from the
start), and scrolls to the end if the last row was visible; handy as a log.
`ui_area_set_readonly` stops typing.

`ui_area_set_theme` draws the area with a [text theme](ui-theme.md): `bg` behind the text, `fg`
for the text and the caret, `sel_bg` and `sel_fg` for the selection, `font` (loaded with
`ui_font_load`; a failure logs and uses font 0), `margin` as the space between the edge and the
text (plus the 2 px bevel) and `spacing` as extra pixels under every row. The other keys (links,
headings, bold, italic) do not apply to plain text. A disabled area keeps its disabled colors.
`NULL` goes back to the system colors. 0, or -1 with `EINVAL` (not a text area).

`ui_area_replace` replaces bytes `start` to `end` with `utf8` (both clamped to
the text and moved back to a code point start; `start > end` is `EINVAL`) as one
undo step, puts the cursor after the new text and scrolls to it. It is silent
(no `UI_CHANGED`). Errors: `EINVAL` (invalid UTF-8), `EFBIG` (the result would
pass the length limit; nothing changes), `ENOMEM`. `ui_area_set_wrap` turns word
wrap on or off after creation (what `UI_AREA_NOWRAP` sets); the text, the cursor
and the selection stay, and the view follows the cursor. `UI_AREA_CURSOR` (arg
`NULL`) comes after a key or the mouse changed the cursor or the selection,
typing and undo included, once per action; the program's own calls never emit it.
Read the place with `ui_area_selection`. Undo and redo: see [Undo](ui.md#undo).

## Hex view

```c fragment
ui_widget *ui_hex_new(ui_widget *parent, int x, int y, int w, int h);
int ui_hex_set_data(ui_widget *w, const void *bytes, size_t n);
const uint8_t *ui_hex_data(ui_widget *w, size_t *n);
int ui_hex_set_max_length(ui_widget *w, size_t bytes);
int ui_hex_set_base(ui_widget *w, size_t base);
int ui_hex_select(ui_widget *w, size_t start, size_t end);
int ui_hex_selection(ui_widget *w, size_t *start, size_t *end);
int ui_hex_set_insert(ui_widget *w, bool on);
bool ui_hex_insert(ui_widget *w);
int ui_hex_set_readonly(ui_widget *w, bool on);
int ui_hex_replace(ui_widget *w, size_t start, size_t end, const void *bytes, size_t n);
```

A byte buffer as rows of 16: the offset, the bytes in hex (two groups of 8) and
the ASCII column between bars (printable characters as they are, others as `.`).
The widget keeps its own copy of the data (`ui_hex_set_data`, which resets the
cursor, the view, the selection and the undo history; `ui_hex_data` borrows it
back). It is also an editor, described below.

There is one cursor, a position from 0 to the length (the length is the empty
cell after the last byte), in the hex pane or the ASCII pane. Tab switches the
pane; the other pane outlines the cursor's byte. Keys: arrows, PgUp and PgDn,
Home and End (within the row), Ctrl+Home and Ctrl+End (the whole data), Shift
extends the selection, Ctrl+A selects all, Ctrl+C or Ctrl+Ins copies,
Ctrl+Tab and Ctrl+Shift+Tab move the focus. A click puts the cursor in the
clicked pane, a drag selects (the bytes at both ends included), the wheel
scrolls 3 rows, and the right button opens a Copy and Select All menu (a
`UI_CONTEXT` callback replaces it). Copy from the hex pane puts `7F 45 4C` on
the clipboard; from the ASCII pane, the characters of the ASCII column.
`ui_widget_edit` takes every `ui_edit_cmd`; `ui_widget_can_edit` tells which
apply (for an Edit menu's greying).

**Editing.** The widget has two modes. In overwrite mode (the default) typing
replaces the byte at the cursor and the cursor moves on; at the end of the data
it appends. In insert mode typing inserts. The Ins key toggles the mode (and
emits `UI_HEX_CURSOR`, so a program can follow it); `ui_hex_set_insert` and
`ui_hex_insert` set and read it.

- Hex pane: two digits (`0-9`, `a-f`, `A-F`; other characters are ignored)
  make a byte. The first sets the high nibble and the cursor shows the low
  one; the second completes the byte and moves on. In insert mode the first
  digit inserts a byte with that high nibble and 0 below (`D` gives `D0`). A
  move clears the half-typed state and keeps the byte as it is.
- ASCII pane: a printable character (0x20-0x7E) writes or inserts its byte.
- Backspace and Delete delete in insert mode (the selection whole, else the
  byte before or at the cursor). In overwrite mode Backspace moves left (back
  to the high nibble first) and Delete does nothing.
- Cut (Ctrl+X, Shift+Del) works in insert mode with a selection; in overwrite
  mode it returns 0.
- Paste (Ctrl+V, Shift+Ins): the hex pane parses digit pairs with blanks or
  line breaks between them, and anything else (or an odd digit count) is
  refused: `ui_widget_edit` returns 0 and nothing changes. The ASCII pane takes
  the text's bytes. Insert mode replaces the selection or inserts at the
  cursor, cut to the length limit; overwrite mode writes from the selection's
  start (or the cursor) and stops at the end of the data.
- Undo (Ctrl+Z, Alt+Backspace) and Redo (Ctrl+Y): a run of typing is one
  step; a cursor move, a pane or mode switch, or typing after a delete starts
  the next; paste, cut and deleting a selection are a step each. The history
  keeps up to 32 KB of bytes (the oldest steps go first, the newest stays), a
  new edit drops the redo side and `ui_hex_set_data` clears both.
- Every user edit emits one `UI_CHANGED` (arg NULL); `ui_hex_set_data` and
  `ui_hex_replace` do not.

`ui_hex_set_readonly(w, true)` stops typing, delete, cut, paste and undo; the
cursor, the selection and Copy still work. `ui_hex_replace(w, start, end,
bytes, n)` replaces the bytes `start..end` (any order, clamped) with `n` bytes
(`bytes` may be `NULL` when `n` is 0) in any mode, as one undo step; the cursor
goes after the new bytes and nothing is selected. It returns -1 with `EINVAL`
(not a hex view, or `NULL` bytes with `n > 0`), `EFBIG` (the result would pass
the limit; the data is unchanged) or `ENOMEM`.

`UI_HEX_CURSOR` (arg NULL) comes when the user moves the cursor or the
selection, or switches pane; the program's own calls never emit. `ui_hex_select`
clamps both ends to the length and puts the cursor at `end`; `ui_hex_selection`
returns the anchor and the cursor as set, not ordered (equal: no selection).
`ui_hex_set_max_length` sets a limit in bytes (default 0: none); data over it is
refused with `EFBIG`, and a limit below the current length with `EINVAL`. The
`ui_hex_set_base` sets the offset the first byte shows in the offset column (default 0, any value; the column shows its low 32 bits); only the column changes, and positions in every `ui_hex_*` call stay 0-based. The
cursor and the selection show only while the widget has the focus. A width of 0
fits a row (79 cells) and the scroll bar, a height of 0 fits 8 rows; a narrower
widget clips the right part. The scroll bar shows when the rows don't fit; the
end position counts, so 128 bytes are 9 rows.

## Scroll bar

```c fragment
#define UI_SCROLL_SIZE 16
ui_widget *ui_scroll_new(ui_widget *parent, int x, int y, int w, int h, bool vertical);
int ui_scroll_set(ui_widget *w, int min, int max, int page, int value);
int ui_scroll_set_value(ui_widget *w, int value);
int ui_scroll_value(ui_widget *w);
int ui_scroll_set_step(ui_widget *w, int step);
```

Arrow buttons, a trough and a thumb, with the Win32 model: `min`, `max`, `page`
and `value`; the value runs from `min` to `max - page` and the thumb's length
is `page / (max - min)` of the trough. Mouse only, not focusable (the widget
that owns it handles the keys). `UI_CHANGED` on every change by the user.
A thickness of 0 is `UI_SCROLL_SIZE`; the length must not be 0.

## List box

```c fragment
#define UI_LIST_MULTI 0x01
ui_widget *ui_list_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
int ui_list_add(ui_widget *w, const char *utf8, intptr_t data);
int ui_list_insert(ui_widget *w, int index, const char *utf8, intptr_t data);
int ui_list_remove(ui_widget *w, int index);
int ui_list_clear(ui_widget *w);
int ui_list_count(ui_widget *w);
const char *ui_list_text(ui_widget *w, int index);
intptr_t ui_list_data(ui_widget *w, int index);
int ui_list_set_text(ui_widget *w, int index, const char *utf8);
int ui_list_set_data(ui_widget *w, int index, intptr_t data);
int ui_list_selected(ui_widget *w);
bool ui_list_is_selected(ui_widget *w, int index);
int ui_list_select(ui_widget *w, int index, bool on);
int ui_list_select_none(ui_widget *w);
int ui_list_current(ui_widget *w);
int ui_list_show(ui_widget *w, int index);
int ui_list_row_at(ui_widget *w, int x, int y);        // the row at x, y (widget coordinates), -1: none
int ui_list_set_drop_row(ui_widget *w, int index);     // outline a row as drop target, -1: none

#define UI_LIST_MAX_COLUMNS 16
typedef struct { const char *title; int width; int align; } ui_list_column;
int ui_list_set_icon_size(ui_widget *w, int icon_w, int icon_h);   // both 0 (none) or both 1-64
int ui_list_set_icon(ui_widget *w, int index, int slot);           // -1: none, else 0-1023
int ui_list_set_columns(ui_widget *w, const ui_list_column *cols, int n);   // n = 0: none
int ui_list_set_sort(ui_widget *w, int col, bool descending);   // the header's arrow; col -1: none
```

A list of one-line rows, each with its UTF-8 text (copied) and an `intptr_t`
value, and a vertical scroll bar shown only when needed. Keys: Up, Down, PgUp,
PgDn, Home and End move the current row and select it; Enter, or a
double-click on a row without Shift or Ctrl, emits `UI_ACTIVATE` (with no
callback set, it goes on to the window's default widget); the wheel scrolls
three rows. With `UI_LIST_MULTI` the selection
is extended: a click selects one row, Ctrl+click toggles, Shift+click selects a
range; Shift+arrows extend, Ctrl+arrows move the current row only, Space selects
and Ctrl+Space toggles. `UI_CHANGED` once per user action. A width of 0 fits
20 cells and the scroll bar, a height of 0 fits 8 rows.

As a [drag and drop](ui.md#drag-and-drop) target (it is not a source):
`ui_tree_node_at` gives the node whose row is at x, y (widget coordinates; the
whole row width counts, boxes and indentation included; `NULL` with errno 0
past the last row, on the border or the scroll bar; nodes hidden in a closed
branch never match). `ui_tree_set_drop_node` draws a 1 px outline in the
selection color around the node's icon and text, apart from the selection;
`NULL` clears it, a node of another tree is `EINVAL`. The outline goes away
when the node is removed or an ancestor is closed or removed. While a drag
hovers a closed node that can open for 1 s it opens (`UI_EXPAND` first, as for
the user), and the tree scrolls one row per 100 ms near its top or bottom edge.

`ui_list_row_at` gives the row under a point (-1 below the last row, on the
border or on the scroll bar). `ui_list_set_drop_row` draws a 1 px outline in the
selection color around a row, apart from the selection; `-1`, `ui_list_clear`
and removing that row clear it (`EINVAL` for a row out of range or a widget that
isn't a list box). Both are for drag and drop: see
[Drag and drop](ui.md#drag-and-drop). With a `UI_DRAG_BEGIN` callback, a plain
press on a selected row no longer selects it at once: it waits for the release
(then the row alone is selected) or for the drag.

**Icons.** `ui_list_set_icon_size` sets one size for every row (both 0 for no
icons); `ui_list_set_icon` gives a row an image slot (-1: none), drawn before
the text and centered in the row. The program owns the slots and uploads them
again on `UI_LOST`, as for `ui_draw_image`; the list never owns one. A row
without an icon keeps the space, so the text lines up. Rows grow to the icon's
height plus 2 when it is taller than the font. The icon stays with its row
through `ui_list_insert` and `ui_list_remove`.

**File icons.** `<ui_fileicons.h>` (part of `ACE_UI`) draws the file manager's 16x16
icons in code and uploads them to card image slots the library owns:
`ui_fileicons_upload()` (call it first, and again on `UI_LOST`; 0, or -1 and `errno`), then
`ui_fileicon_drive()`, `_folder()`, `_file()`, `_exec()`, `_home()` and `_ram()` give the
slots to pass to `ui_list_set_icon` or `ui_tree_set_icon` (-1 until the upload worked).
Files by type: `ui_fileicon_type(kind)` gives the slot of one of `UI_FILE_TEXT`, `_BINARY`,
`_IMAGE`, `_DOCUMENT`, `_AUDIO`, `_STORY`, `_ROM` or `_PROGRAM` (-1 for a bad kind), and
`ui_file_kind_of(name, exec)` picks the kind from the name with `open_with()` (so the
program must link `ACE_UTIL_OPEN`; an unknown name is `UI_FILE_TEXT`, an executable
`UI_FILE_PROGRAM`). The pictures are placeholders.

**Columns.** With `ui_list_set_columns` the list shows a header row (raised,
one row high) above the rows: it stays while the rows scroll, the scroll bar
starts below it, and a click on a cell selects nothing (`ui_list_row_at` gives -1
on it) but sends `UI_LIST_HEADER` (see **Sorting** below). A row's text is split on `\t` into the columns' cells: a
missing cell is empty, an extra one is ignored, one that doesn't fit is cut.
`width` is in pixels; a column with width 0 takes what the others leave (at
most one such column); `align` is `UI_ALIGN_LEFT`, `UI_ALIGN_CENTER` or
`UI_ALIGN_RIGHT` (a cut cell is drawn from the left). The icon goes in the
first column. The titles are copied; `n` = 0 removes the columns. `ui_list_text`
returns the whole text with its tabs. A height of 0 fits 8 rows plus the header.

**Sorting.** The list never sorts itself: only the program knows how to compare
(sizes as numbers, folders first). A press and release on the same header cell
(the cell shows pressed in between) sends `UI_LIST_HEADER`, with the column
index as `(void *)(intptr_t)col`. The program orders its rows, refills the
list and calls `ui_list_set_sort(w, col, descending)`, which draws a small arrow
in that column's header (down when descending, up when ascending; at the right
of the cell, at the left for a right-aligned column); `col` -1 shows none.
It returns 0, or -1 with `EINVAL` for a list without columns or a column out of
range. Setting the columns again removes an arrow whose column is gone. The
`uidemo` window "Sortable list" is an example.

Each of the three calls returns 0, or -1 with `EINVAL` for a widget that isn't
a list box (a drop-down included) or a value out of range (a size of 0x5 or
65x1, a slot or row out of range, more than 16 columns, a NULL or invalid
title, a negative width, a bad `align`, two columns of width 0), or `ENOMEM`;
nothing changes on an error.

## Drop-down

```c fragment
ui_widget *ui_dropdown_new(ui_widget *parent, int x, int y, int w, int h);
int ui_dropdown_set_rows(ui_widget *w, int rows);   // 1-32, default 8
int ui_dropdown_open(ui_widget *w, bool open);
bool ui_dropdown_is_open(ui_widget *w);
```

A box showing the chosen item and an arrow; it opens a list in a popup window to
pick from (no typing). Closed and focused, Up, Down, Home and End pick another
item; Alt+Down, F4 and Space open it. The items and the selection are the
`ui_list_*` calls (add, insert, remove, clear, count, text, data, set_text,
set_data, selected, select...; no multi-selection). `UI_CHANGED` when the user
picks another item. `ui_widget_set_text` is refused: the text shown is the
selected item's.

## Color drop-down and swatch

```c fragment
ui_widget *ui_color_dropdown_new(ui_widget *parent, int x, int y, int w, bool allow_none);
int ui_color_dropdown_color(ui_widget *dd);
int ui_color_dropdown_select(ui_widget *dd, int color);
ui_widget *ui_swatch_new(ui_widget *parent, int x, int y, int w, int h);
int ui_swatch_set(ui_widget *s, int color);
```

A drop-down of the 16 palette colors, items "N Name" ("0 Black" ... "15 White"),
with "none" first when `allow_none`; it opens 8 rows, and every `ui_list_*` and
`ui_dropdown_*` call works on it. A width of 0 fits. `ui_color_dropdown_color`
returns the selected color 0-15, -1 for "none" and -2 for nothing selected (also
for a widget that is not a color drop-down, with `EINVAL`).
`ui_color_dropdown_select` picks a color silently (`UI_CHANGED` is for the
user's picks); -1 selects "none" (`EINVAL` when the drop-down has no such item)
and -2 selects nothing.

A swatch is a beveled box filled with a palette color: `ui_swatch_set` takes
0-15, -1 for "none" (the face color, crossed out) or -2 for empty (the default);
anything else is `EINVAL`.

## Tree view

```c fragment
typedef struct ui_tree_node ui_tree_node;
ui_widget *ui_tree_new(ui_widget *parent, int x, int y, int w, int h);
ui_tree_node *ui_tree_add(ui_widget *t, ui_tree_node *parent, const char *utf8, intptr_t data);
ui_tree_node *ui_tree_insert(ui_widget *t, ui_tree_node *parent, int index,
                             const char *utf8, intptr_t data);
int ui_tree_remove(ui_widget *t, ui_tree_node *n);
int ui_tree_remove_children(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_parent(ui_widget *t, ui_tree_node *n);
int ui_tree_child_count(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_child(ui_widget *t, ui_tree_node *n, int index);
const char *ui_tree_text(ui_widget *t, ui_tree_node *n);
intptr_t ui_tree_data(ui_widget *t, ui_tree_node *n);
int ui_tree_set_text(ui_widget *t, ui_tree_node *n, const char *utf8);
int ui_tree_set_data(ui_widget *t, ui_tree_node *n, intptr_t data);
int ui_tree_set_expandable(ui_widget *t, ui_tree_node *n, bool on);
int ui_tree_set_icon_size(ui_widget *t, int icon_w, int icon_h);
int ui_tree_set_icon(ui_widget *t, ui_tree_node *n, int slot);
int ui_tree_expand(ui_widget *t, ui_tree_node *n, bool open);
bool ui_tree_is_expanded(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_selected(ui_widget *t);
int ui_tree_select(ui_widget *t, ui_tree_node *n);
int ui_tree_show(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_node_at(ui_widget *t, int x, int y);   // the node at x, y, NULL: none
int ui_tree_set_drop_node(ui_widget *t, ui_tree_node *n);    // outline a node as drop target, NULL: none
```

A tree of one-line nodes, each with its UTF-8 text (copied) and an `intptr_t`
value, drawn as rows indented 16 pixels per level, with dotted lines joining each
node to its parent (also at the top level), a [+]/[-] box in front of a node that
has children or is *expandable*, and a vertical scroll bar shown only when needed. Rows wider than the widget are cut. One node at most is
selected. A node is named by its pointer, valid until it or an ancestor is
removed; every call takes the tree first, and a `parent` or node of `NULL`
means the top level where the prototype allows it. A node of another tree is
refused (`EINVAL`, logged).

Keys: Up, Down, PgUp, PgDn, Home and End move the selection over the visible
rows; Right opens a closed node, then goes to its first child; Left closes an
open node, else goes to its parent; keypad + and - open and close; Enter emits
`UI_ACTIVATE` (with no callback it goes on to the window's default button).
Mouse: a press on a box opens or closes its node; a press on a row selects it;
a double-click on a row opens or closes it (when it has a box) and emits
`UI_ACTIVATE`; the wheel scrolls three rows; a right press selects the row
before the context menu.

Icons: `ui_tree_set_icon_size(t, w, h)` sets one size for the whole tree (both 0,
the default: no icons; else 1 to 64), then `ui_tree_set_icon(t, n, slot)` gives a
node a card image slot (-1: none, else 0 to 1023; `EINVAL` otherwise). The
program allocates and uploads the images, and uploads them again on `UI_LOST`;
the tree never owns a slot. The icon is drawn before the text, centered in the
row; a node without one keeps the space, so the texts line up. Rows are as high
as the icon plus 2 pixels when that is more than the font plus 2.

Children can be loaded lazily: mark a node with `ui_tree_set_expandable` and
add its children in the `UI_EXPAND` callback (`arg`: the node), which runs
before a node with no children opens. With still none after it, the node
becomes a leaf (no box, not opened). `UI_COLLAPSE` (`arg`: the node) follows
the user closing a node; the children stay, and the callback may remove them
(the node stays expandable, so the next opening asks again). `UI_CHANGED` when
the user changes the selection, also when closing a node that held it (the
node is then selected). The program's calls are silent, except that
`ui_tree_expand(t, n, true)` and `ui_tree_show` emit `UI_EXPAND` for a node they
open that has no children yet. Callbacks may change the tree, even remove the
node at hand.

Removing the selected node, or one above it, selects its next sibling, else the
previous one, else its parent, else nothing, silently; `ui_tree_remove_children`
moves a selection among the children to the node (`NULL` clears the tree).
`ui_tree_select` of a node inside a closed one selects it without showing it;
`ui_tree_show` opens its ancestors and scrolls to it. A width of 0 fits 20
cells and the scroll bar, a height of 0 fits 8 rows.

## Group box

```c fragment
ui_widget *ui_group_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
```

An etched frame with a caption (the first line of the text; `NULL` or "": none).
It is a real parent: children are placed from its top-left corner (below the
caption row), clipped to it, hidden and disabled with it, and radio buttons
inside it form one group. The width and height are required.

## Image

```c fragment
ui_widget *ui_image_new(ui_widget *parent, int x, int y, int w, int h, int slot,
                        int img_w, int img_h);
int ui_image_set(ui_widget *w, int slot, int img_w, int img_h);
int ui_image_set_frame(ui_widget *w, bool on);
```

Shows a card image slot that the program allocated and uploaded itself
(`wm_image_alloc`, `wm_upload`; upload again on `UI_LOST`). The widget never
uploads or frees it. The image is drawn centered, clipped, with no scaling; the
image's size is needed to center it. Slot -1 is empty. `ui_image_set_frame`
adds a sunken frame.

## Progress bar

```c fragment
ui_widget *ui_progress_new(ui_widget *parent, int x, int y, int w, int h);
int ui_progress_set_range(ui_widget *w, int min, int max);
int ui_progress_set(ui_widget *w, int value);
int ui_progress_value(ui_widget *w);
int ui_progress_set_text(ui_widget *w, bool on);
int ui_progress_set_busy(ui_widget *w, bool on);
```

A horizontal bar with a range (default 0 to 100) and a value. `ui_progress_set_text`
shows "42%" over it. `ui_progress_set_busy` makes a block bounce back and forth
(an indeterminate wait; a 50 ms timer runs meanwhile). No events, not
focusable. The width and height are required.

## Slider

```c fragment
ui_widget *ui_slider_new(ui_widget *parent, int x, int y, int w, int h);
int ui_slider_set_range(ui_widget *w, int min, int max);
int ui_slider_set(ui_widget *w, int value);
int ui_slider_value(ui_widget *w);
int ui_slider_set_step(ui_widget *w, int step);
```

A horizontal slider: a sunken track and a raised thumb. The range is 0 to 100 by
default, the value starts at the minimum and the step is 1. The width and height
are required (EINVAL for 0); a height of about 24 looks right.

It is focusable. A click on the track moves the thumb there and a drag follows the
pointer; the wheel moves one step (up is more). Keys: Left and Right one step, PgDn and
PgUp a tenth of the range (at least one step), Home and End the ends. Other keys
(letters, Tab, Esc, Up, Down, and any key with Ctrl or Alt) are not consumed: they
bubble to the parent. `UI_CHANGED` (argument NULL) is sent on every change made by
the user, once per drag step that changes the value; `ui_slider_set`,
`ui_slider_set_range` and `ui_slider_set_step` are silent. Values from the mouse
are rounded to the nearest step from the minimum.

`ui_slider_set_range` needs min below max (else EINVAL, nothing changes) and clamps
the value; `ui_slider_set` clamps and does not repaint for the same value;
`ui_slider_set_step` needs 1 or more (EINVAL). `ui_slider_value` returns -1 with
EINVAL for another kind of widget. The slider has no label: put a `ui_label` next to
it and update it from `UI_CHANGED`. `uidemo slider` shows three.

## Tab strip

```c fragment
ui_widget *ui_tabs_new(ui_widget *parent, int x, int y, int w);
int ui_tabs_height(int font);
int ui_tabs_add(ui_widget *t, const char *utf8, intptr_t data);
int ui_tabs_insert(ui_widget *t, int index, const char *utf8, intptr_t data);
int ui_tabs_remove(ui_widget *t, int index);
int ui_tabs_count(ui_widget *t);
int ui_tabs_selected(ui_widget *t);
int ui_tabs_select(ui_widget *t, int index);
int ui_tabs_find(ui_widget *t, intptr_t data);
const char *ui_tabs_text(ui_widget *t, int index);
intptr_t ui_tabs_data(ui_widget *t, int index);
int ui_tabs_set_text(ui_widget *t, int index, const char *utf8);
int ui_tabs_set_modified(ui_widget *t, int index, bool on);
int ui_tabs_set_closable(ui_widget *t, int index, bool on);
```

A row of tabs, each with a text and an `intptr_t` of your own. The strip only draws
and reports: your program shows and hides its own page widgets when the selection
changes, and switches tabs from its own keys with `ui_tabs_select`. It is not
focusable. The height comes from the font (`ui_tabs_height(0)`, 20 px for the
default font); a width of 0 means the parent's width.

- A tab is 6 to 24 cells wide, so long texts are cut. `ui_tabs_set_modified` draws a
  dot before the text; `ui_tabs_set_closable` adds a small × box (off by default).
- Adding does not select, except the first tab of an empty strip. Inserting before
  the selected tab keeps the selection on its tab. Removing the selected tab selects
  the next one, else the previous. All calls from the program are silent (no events).
- When the tabs do not fit, two arrow buttons appear at the right end; the mouse
  wheel scrolls too. `ui_tabs_select` scrolls the tab into view.
- `UI_CHANGED` (arg NULL) comes when the user clicks a tab other than the selected
  one. `UI_TAB_CLOSE` (arg `int *`: the tab's index) comes on a click on the × box or
  a middle click on a closable tab; the strip does not remove the tab, your callback
  decides and calls `ui_tabs_remove`.
- A bad index gives -1 (NULL, or 0 for `ui_tabs_data`) and `EINVAL`.

## Terminal

The terminal widget is described in [ui_term.h](ui-term.md).

## Document view

The document view (Markdown and HTML) is described in [ui_view.h](ui-view.md).

## Code editor

The code editor is described in [ui_code.h](ui-code.md).

## Split

```c fragment
typedef enum { UI_SPLIT_LEFT_RIGHT, UI_SPLIT_TOP_BOTTOM } ui_split_dir;
ui_widget *ui_split_new(ui_widget *parent, int x, int y, int w, int h, ui_split_dir dir);
ui_widget *ui_split_pane(ui_widget *s, int pane);
int ui_split_set_fixed(ui_widget *s, int pane);
int ui_split_set_size(ui_widget *s, int px);
int ui_split_size(ui_widget *s);
int ui_split_set_min(ui_widget *s, int min0, int min1);
int ui_split_show(ui_widget *s, int pane, bool on);
```

Divides its area into two panes with a 4-pixel bar between them that the user drags
with the mouse. The panes are plain container widgets (`ui_split_pane`: 0 is the left
or top one, 1 the right or bottom one); put your widgets in them, placed from the
pane's top-left corner. A split can be a pane's child, so splits nest. Both panes
start at half. There is no keyboard way to move the bar.

- `ui_split_set_fixed(s, pane)` chooses the pane that keeps its size when the split is
  resized (default 0); the other one takes the rest. The new fixed pane keeps the size it
  has at that moment.
- `ui_split_set_size` sets the fixed pane's size in pixels (width for a left/right
  split, height for a top/bottom one); `ui_split_size` returns it after clamping. Each
  pane has a minimum (`ui_split_set_min`, default 16 and 16 pixels) and the size is
  clamped to keep both. When the split is too small for both minimums, the other pane
  keeps its minimum and the fixed one gets the rest, down to 0.
- `ui_split_show(s, pane, false)` hides a pane (and its children): the other one fills
  the split and there is no bar. Showing it again restores the size. Hiding both gives -1
  and `EINVAL`.
- A pane number other than 0 or 1 gives -1 (NULL for `ui_split_pane`) and `EINVAL`.

Events:

- `UI_SPLIT_LAYOUT` (arg NULL): the panes' sizes changed, whatever the cause (a drag, the
  split moved or resized, `ui_split_set_size`, `ui_split_set_min`, `ui_split_show`). Read
  the new sizes with `ui_widget_rect(ui_split_pane(s, n), ...)` and place the panes'
  children. It is not sent at creation: do the first layout yourself.
- `UI_CHANGED` (arg NULL): once when a drag ends with a new size, to save it. The
  program's own calls never send it.

```c fragment
static void on_layout(ui_widget *s, int event, void *arg, void *user)
{
    int w, h;
    ui_widget_rect(ui_split_pane(s, 1), NULL, NULL, &w, &h);
    ui_widget_move(editor, 0, 0, w, h);        // fill the right pane
}
...
ui_widget *s = ui_split_new(win, 0, 0, 400, 300, UI_SPLIT_LEFT_RIGHT);
ui_on(s, UI_SPLIT_LAYOUT, on_layout, NULL);
ui_split_set_size(s, 120);                     // fires UI_SPLIT_LAYOUT
```
