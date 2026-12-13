# Plan: 9.3c2 Cursor settings for the terminal widget and `term`

## Goal
Configured cursor color, shape and blink: a widget call and three `[term]` keys read at
start. Config only (the dialog is 9.3c3). Effort S. After 9.3c1.

## Decisions
`modules/apps/ui.md`, Decisions, "Terminal settings (9.3c)". Code needs:

```c
enum { UI_TERM_CURSOR_BLOCK, UI_TERM_CURSOR_UNDERLINE, UI_TERM_CURSOR_BAR };
// Default cursor: color 0-15, shape UI_TERM_CURSOR_*, blink. Programs may still
// change shape and blink (DECSCUSR). 0, or -1 and EINVAL.
int ui_term_set_cursor(ui_widget *t, int color, int shape, bool blink);
```
Keys: `cursor_color` 0-15 (default 6), `cursor_shape` block|underline|bar (default block),
`cursor_blink` yes|no (default yes); bad value: warning on stderr, default (as `config_int`,
`programs/term/term.c:81`).

## Steps
1. `sdk/ui/term/ui_term.c`: a `cursor_color` field replacing `TERM_LIME` at the cursor
   (`pen_of` ~line 506 block under-cursor bg; `paint_row` 605-611 other shapes); shape/blink
   set into `cursor_shape`/`cursor_blink` (fields at line 42-43; init line 1000). Map to
   `VTERM_PROP_CURSORSHAPE_*`. Keep the block's text readable (fg = the default bg).
2. Try: remember the defaults and restore them when libvterm reports DECSCUSR 0 / RIS
   (`VTERM_PROP_CURSORSHAPE` in `on_settermprop`, line 379). If not cheap, record in
   OPEN_QUESTIONS (already provisional: "Terminal cursor after reset").
3. `programs/term/term.c`: read the keys, call `ui_term_set_cursor` after `ui_term_set_colors`.
4. Host tests in `sdk/ui/test/test_ui_term.c`: EINVAL ranges; the painted cursor uses the
   color for each shape; DECSCUSR still overrides.
5. `make test`; board `BOARD_TEST_ARGS="term"`.
6. Docs: `doc/developer/gui/ui-term.md` (the call), `doc/user/apps/gui/term.md` (keys),
   `doc/user/configuration.md` if it lists `[term]`.
