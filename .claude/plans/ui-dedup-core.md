# 16.26d `sdk/ui` core: merge the duplicated internals (no public change)

Decision: DECISIONS "Shared helpers (16.26)". Review `.claude/reviews/16.10-full-code-review.md`
§5.8. Independent of 16.26a-c. Pure refactor: `ui.h` and every program stay as they are, and
the host tests (`make test`) plus `ui.t`/`uilua.t` on the board must pass unchanged.

## What to merge (checked)
1. **Text editing, field and area** (`sdk/ui/ui_field.c`, 620 lines; `sdk/ui/ui_area.c`, 1009):
   `blink_tick`/`blink_sync` (area :236, :253; field :~102), `is_printable` (area :645),
   `out_of_memory` (area :74), `cell_w` (area :81), paste, the context menu and
   `mouse_double` (area :720) have identical twins in the field. Move them to a private
   `sdk/ui/ui_textedit.[ch]` (prefix `ui__te_`, the library's private-call convention: check
   `ui_internal.h` for the exact prefix). Each function takes the widget plus the few fields it
   needs (a small `ui__te_caret` struct with the blink timer id and visible flag, embedded in
   both widgets' state), not the widget's whole private struct.
2. **Press state machine, button and toggle** (`ui_button.c`, 139 lines; `ui_toggle.c`, 104):
   `looks_pressed`, `set_state`, `over`, and the mouse/Space handling in the procs. Move to
   `ui__press` (state struct `{ bool mouse, captured, space; }` + `ui__press_msg(w, &p, msg,
   arg, on_click)` returning whether it handled the message) in `ui_press.[ch]` or in
   `ui_internal.h` + `ui_widget.c` if under ~60 lines. Keep the "focus change cancels a Space
   press" rule (`ui_button.c:124`).
3. **Scrolling, list and tree** (`ui_list.c` `set_top` :108, `ensure_visible` :121, the
   scrollbar sync; `ui_tree.c` :167, :179): one row-scroller helper over `(top, rows, visible,
   scrollbar widget)`; each widget keeps its own row model.
4. **`HID_*` constants** defined in ~10 files (`grep -ln "define HID_" sdk/ui`): one copy in
   `sdk/ui/ui_internal.h` (or the public header that should own them if programs use them too:
   check `grep -rn HID_ programs/`; if programs define their own, leave those).
- Also fix while there, as the review lists them in §5.6 (cheap, same lines): the blink timers
  return early when `w->dying` (field, area). Mention it in the commit.

## Steps
1. One commit, in this order, `make test` after each step (fast with the stamps): 4, 2, 3, 1.
2. `.claude/modules/apps/ui.md` Code map: the new private files.
3. `make board-test BOARD_TEST_ARGS="ui uilua notepad files"`, then the full battery.

## Tests
- No new behavior, so no new tests beyond what the move needs: if a helper gets a public-ish
  seam (the row scroller), add host checks for its edges in `sdk/ui/test/test_ui_list.c`
  (top clamped at 0 and at rows - visible, ensure_visible above/below/inside).
- Existing host tests: `test_ui_field.c`, `test_ui_area.c`, `test_ui_list.c`,
  `test_ui_tree.c`, `test_ui_widgets.c` (button/toggle) pass unchanged.

## Docs
- None in `doc/` (no behavior change). `.claude/modules/apps/ui.md` Code map only.

## Open
- None.
