# 16.28e: scrolling by moving pixels in the other scrolled widgets

## Goal
The IDE's editor, lists, trees and the hex view scroll like Help after 16.28d: pixels moved on the card, only the new strip painted.

## Decisions
ui.md "GUI flicker (16.28)", part (3); the helper `ui__scroll_area` from 16.28d (`ui_internal.h`).

## Steps
0. 16.28d must be done. Read its commit message for the helper's final shape.
1. `ui_code` (`sdk/ui/code/ui_code.c`, `code_view.c`): vertical scrolls (top line changes) through the helper on the text area; the gutter scrolls with it (same rectangle) or is repainted if it changes width.
2. `ui_list` (`ui_list.c`) and `ui_tree` (`ui_tree.c`): scroll of the rows area by whole rows.
3. `ui_hex` (`ui_hex.c`): scroll of the rows area.
4. Tests (fake backend), one per widget: a one-row scroll emits one scroll command and paints one row. Existing tests pass. Board: `ui.t`, `ide.t` if present.
5. Docs: none beyond 16.28d's sentence. Delete this plan in the commit.
