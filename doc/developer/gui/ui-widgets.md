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
cut, copy, paste and select all.

## Text area

```c fragment
#define UI_AREA_NOWRAP 0x01
ui_widget *ui_area_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
int ui_area_set_readonly(ui_widget *w, bool on);
int ui_area_set_max_length(ui_widget *w, size_t bytes);
int ui_area_append(ui_widget *w, const char *utf8);
int ui_area_select(ui_widget *w, size_t start, size_t end);
int ui_area_selection(ui_widget *w, size_t *start, size_t *end);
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
```

A list of one-line rows, each with its UTF-8 text (copied) and an `intptr_t`
value, and a vertical scroll bar shown only when needed. Keys: Up, Down, PgUp,
PgDn, Home and End move the current row and select it; Enter, or a
double-click on a row without Shift or Ctrl, emits `UI_ACTIVATE`; the wheel scrolls three rows. With `UI_LIST_MULTI` the selection
is extended: a click selects one row, Ctrl+click toggles, Shift+click selects a
range; Shift+arrows extend, Ctrl+arrows move the current row only, Space selects
and Ctrl+Space toggles. `UI_CHANGED` once per user action. A width of 0 fits
20 cells and the scroll bar, a height of 0 fits 8 rows.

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

## Terminal

The terminal widget is described in [ui_term.h](ui-term.md).
