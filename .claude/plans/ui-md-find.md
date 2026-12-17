# 17.1c: Find in the Markdown view (`ui_md_find`)

## Goal
A search function on the Markdown view widget, so programs can offer Find in page with the standard Find dialog. Gopher (17.1e) is the first user; mdview and Help may follow (not in this task).

Independent of 17.1a/b (UI layer only).

## Decisions
- `.claude/modules/apps/markdown.md`, "Find in the Markdown view (17.1c)".
- Exact interface, in `sdk/ui/ui_md.h` after `ui_md_set_scroll`:
  ```c
  // Look for what in the text as shown (the same text Copy gives), starting
  // after the selection (before it with UI_FIND_UP), or at the top of the view
  // with no selection. flags: UI_FIND_CASE, UI_FIND_WORD, UI_FIND_UP,
  // UI_FIND_WRAP. Found: the match is selected and scrolled into view, 1.
  // Not found: 0, nothing changes. -1 and errno (EINVAL: what empty or NULL,
  // or other flags).
  int ui_md_find(ui_widget *w, const char *what, unsigned flags);
  ```
  The flags are the Find dialog's (`sdk/ui/ui.h:1038-1041`), so a `ui_find_req` passes straight through. (`ui_code_find` has its own `UI_CODE_*` set; this widget has no older set to match.)
- What counts as the text: the document's decoded text (`ui_md_doc.text`, `sdk/ui/md/md_internal.h`), walked block by block and run by run in document order. A match may cross style runs inside a block, and a soft line break counts as one space; it never crosses a hard break, a block boundary or a table cell (the Find field is one line). Generated text (list markers, `[ ]` of task lists, `[alt]` brackets) is not searched.
- Matching as `ui_code`'s: plain text, `UI_FIND_CASE` off folds ASCII letters only; `UI_FIND_WORD` needs no word character just before and after (the word classes of `md_select.c`'s `char_class`, used by double-click).
- Start point: with a selection, forward from its end, backward from its start; without one, forward from the first character on the view's top line (backward: the last on its bottom line). With `UI_FIND_WRAP` the search goes on once from the other end.
- Scroll: when the match's line is not fully in view, scroll so it sits about a third from the top (clamped). Uses the layout's fragments (`ui_md_frag.off/len/y`).

## Steps
1. A pure helper in `sdk/ui/md/md_select.c` (declared in `md_internal.h`):
   `int ui__md_find(const ui_md_doc *d, uint32_t from, const char *what, unsigned flags, uint32_t *s, uint32_t *e);` (1 found, 0 not), plus a helper for the y of a document offset in the layout if none exists (`ui__md_y_of`, in `md_layout.c`).
2. `ui_md_find` in `sdk/ui/md/ui_md.c`: validate, pick the start, call the helper, `set_sel`, scroll, repaint.
3. Host tests: in `sdk/ui/test/test_ui_md_select.c` for the helper; in `sdk/ui/test/test_ui_md.c` (fake backend) for the widget: the selection and the scroll after a find.
4. Docs: `doc/developer/gui/ui-md.md` gets `ui_md_find` (behavior, flags, errors, a short example with `ui_find_dialog_run`); `doc/developer/gui/ui.md` only if it lists the widget's functions. Code map in `.claude/modules/apps/markdown.md`: add the new functions to `md_select.c`'s and `ui_md.c`'s lines.

## Tests (host)
- Found in a paragraph, in a heading, in a code block, in a table cell, in a list item (marker not matched: searching `1.` in an ordered list finds nothing unless the text has it).
- Across bold/plain runs (`**ab**cd`, search `bc`): found. Across a soft break (`one\ntwo`, search `one two`): found. Across blocks or a hard break: not found.
- Case: `Hello` vs `hello` with and without `UI_FIND_CASE`; non-ASCII letters are not folded.
- Word: `cat` in `concatenate` not found with `UI_FIND_WORD`, found without; at the start and end of a block.
- Direction and wrap: three matches; forward from the selection steps 1→2→3, then 0 without wrap, 1 again with wrap; backward the reverse; a single match with wrap finds itself.
- No selection: starts at the view's top (scroll the view past the first match; forward finds the second).
- Not found: returns 0, selection and scroll unchanged. Empty `what`, NULL, unknown flag bits: -1 EINVAL. No text set yet: 0.
- Scroll: a match below the view scrolls it in; a match already visible doesn't scroll.

## Open
Nothing.
