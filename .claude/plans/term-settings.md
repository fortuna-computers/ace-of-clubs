# Plan: 9.3c3 Terminal Settings dialog in `term`

## Goal
Edit > Settings... in `term`: a modal dialog editing the `[term]` keys, applied to this
window and saved. Effort M. After 9.3c1, 9.3c2 and 9.2.20 (font dialog).

## Decisions
`modules/apps/ui.md`, Decisions, "Terminal settings (9.3c)". Code needs:
- Menu: `MENU_SETTINGS` at the end of Edit after a separator (`programs/term/term.c:314`).
- Dialog (`ui_dialog_new`, owner = the window): Scheme drop-down (the four schemes +
  "Custom" when the colors match none); Font: name label + "Change..." (`ui_font_dialog_run`);
  Foreground, Background, Cursor: `ui_color_dropdown_new` + `ui_swatch_new`; radios Block /
  Underline / Bar; check box Blink; Scrollback field. OK (default) / Cancel.
- OK: scrollback not 0..100000 -> message box naming the field, dialog stays. Else apply
  to this window (`ui_widget_set_font`, `ui_term_set_colors`, `ui_term_set_cursor`,
  `ui_term_set_scrollback`) and `ace_config_set("term", ...)` each key; a set failing ->
  one message box with the error (the window keeps the new settings).
- Font change keeps rows x cols: the window's client size becomes `ui_term_pixels(rows,
  cols)`. The library can't resize a window today (`ui_widget_move` refuses windows,
  `sdk/ui/ui_widget.c:336`); `wm_window_configure` exists (`sdk/wm/wm_client.h:137`).
  **Ask Andre** before adding a library call (e.g. `ui_window_resize`): it is an interface.

## Steps
1. `programs/term/term_settings.[ch]`: pure part (schemes table, scheme-from-colors,
   key parse/format, validation), host-tested (`programs/term/test/test_term_settings.c`,
   add to `kernel/Makefile` host tests).
2. The dialog in `term_settings_ui.c` (or `term.c` if small); scheme pick fills the three
   colors; editing a color updates the scheme to match or "Custom".
3. Apply + save as above; read the current values from the widget's state held in `app`.
4. `make test`; board `BOARD_TEST_ARGS="term"`; add to COVERAGE "Checks by hand": the dialog.
5. Docs: `doc/user/apps/gui/term.md` (Edit > Settings..., schemes, keys); screenshot later.
