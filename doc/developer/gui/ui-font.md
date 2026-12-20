# ui_font.h

Font names for the widget library. A **font name** is `"0"` to `"4"` (the card's built-in fonts)
or the absolute path of an `.fvf` file ([FVF fonts](../formats.md#fvf-fonts)). `ui_font_load`
turns a name into the slot that [`ui_widget_set_font`](ui.md) takes. The header is part of the
widget library (`#include "ui_font.h"`).

```c fragment
#define UI_FONT_NAME_MAX 128
int ui_font_load(const char *name);
int ui_font_cell(int slot, int *cell_w, int *cell_h);
int ui_font_display_name(const char *name, char *out, size_t n);
int ui_font_list(char (*names)[UI_FONT_NAME_MAX], int max);
```

- `ui_font_load` returns the slot: the number for `"0"`-`"4"`, or a card font slot (8-15) for a
  file. The first call for a path reads the file, checks its header and uploads it to a slot
  from the window manager's pool; later calls for the same path return the same slot. The slot
  is kept until `ui_exit`, and uploaded again after `UI_LOST` (a graphics mode switch empties the
  card's font slots), before the program's own `UI_LOST` handler runs. It returns -1 and sets
  `errno`: `ENOENT` or `EACCES` (the file), `EINVAL` (not an FVF file, a zero cell size, a name
  that is neither `"0"`-`"4"` nor an absolute path, or `ui_init` not called), `ENOSPC` (a program
  keeps at most 8 files, and the card has 8 font slots shared by all programs) and `ENOMEM` (the
  card has no room). A caller should fall back to font 0 and log the name and the error; the
  library logs it too.
- `ui_font_cell` gives the cell size of a built-in or loaded slot: 0, or -1 and `EINVAL` for
  any other. `ui_text_width` and `ui_font_height` use it, so widgets measure loaded fonts like
  the built-in ones.
- `ui_font_display_name` writes a short name for lists: `Fortuna 7x14` for `"0"`, `Terminus 10x20`
  for `/sys/fonts/terminus-10x20.fvf` (the base name without `.fvf`, a capital, and the size
  read from the file when the name does not end with it). The result is cut to fit `n` bytes.
- `ui_font_list` fills `names` (at most `max`) with the names a font chooser shows: the five
  built-in fonts, then `/sys/fonts/*.fvf` and `/sd/fonts/*.fvf`, each folder sorted by name. It
  returns how many.

Fonts of your own go to `/sd/fonts`; a program passes the path as a name. The Lua `ui` module's
`font` property takes such a path too ([lua-ui](../lua/lua-ui.md)).
