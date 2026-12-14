# Plan 10.3a: `ui_hex_set_base` (offset column starts at a base)

## Goal

Let a program say what the first byte's offset is, so `ui_hex`'s offset column
shows real addresses (I2C register numbers in 10.3b; later `hexedit` could show
file positions of a window into a file). Widget library only (`sdk/ui`).

## Decisions

See `modules/apps/i2cgui.md` "I2C GUI register editing (10.3) planned". What
the code needs:

```c
// The offset the first byte shows in the offset column (default 0). Only the
// column changes: cursor, selection and every ui_hex_* position stay 0-based.
// Kept by ui_hex_set_data. -1 and EINVAL for another widget.
int ui_hex_set_base(ui_widget *w, size_t base);
```

- In `ui.h` next to `ui_hex_set_max_length` (`sdk/ui/ui.h:562`).
- A `size_t base` field in `hexv` (`sdk/ui/ui_hex.c:39`); `paint_row`
  (`ui_hex.c:183`) passes `h->base + off` to `ui__hex_row_text`
  (`ui_hex.c:61`), whose format stays `%08lX:` (it already takes `off`).
- Any base allowed (not a multiple of 16 too: rows read 0x13, 0x23, ...); the
  column shows the low 32 bits (`unsigned long` on the board). No getter.
- Setting the base repaints the widget, emits nothing, and doesn't move the
  cursor, the view or the selection.
- If 9.16a2 has landed and copies (Ctrl+C) include offsets anywhere, they use
  base + offset too; today copy has no offsets (`doc/developer/gui/ui-widgets.md`
  "Hex view").

## Steps

1. `ui.h` declaration and comment; `ui_hex.c` field, setter (kind check as the
   other `ui_hex_*` setters), paint.
2. Host test in `sdk/ui/test/test_ui_hex.c`: the row text for base 0x10 + row 1
   is `00000020:`; base 0x13 gives `00000013:` / `00000023:`; `set_data`
   keeps the base; EINVAL on a label; cursor/selection unchanged by
   `set_base` (`ui_hex_selection`).
3. `programs/tests/uitest` `test_hex()` (`uitest.c:720`): set a base on the
   real WM and check the call succeeds and a `ui_hex_selection` is unchanged
   (painting is checked by hand).
4. Docs: `doc/developer/gui/ui-widgets.md` "Hex view": the signature in the
   block and one sentence. No Lua binding exists for `ui_hex`, nothing there.
5. `TASKS.md`: mark 10.3a done; delete this plan.

## Tests

As in steps 2 and 3; `make test`, then `BOARD_TEST_ARGS="ui"`.

## Open

None.
