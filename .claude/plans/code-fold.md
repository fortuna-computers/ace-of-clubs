# Plan 9.2.19d: code editor folding

## Goal
Fold and unfold functions and multi-line comments in the `ui_code` widget, from b's syntax scanner, with [-]/[+] boxes in the gutter. Needs 9.2.19b done (and adds vi's `z` commands only if 9.2.19c3 is already in; otherwise c3 adds them).

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (Folding). Defaults sheet agreed with Andre:
- Lua: `function … end` (global, `local function`, methods `a.b:c`, anonymous functions spanning lines) and long comments `--[[ ]]`. C: function bodies (a `{` at brace depth 0 to its `}`) and multi-line `/* */`. Markdown: a heading's section, up to the next heading of the same or a higher level (or the end). At least 2 lines; folds nest.
- Look: [-]/[+] box (9x9, as the tree view's, `modules/apps/ui.md` "Tree view (9.2.17)") in the gutter on the fold's first line; a folded line shows its text and then a dim ` … ` (`TEXT_DISABLED`).
- Keys: Ctrl+Shift+[ folds, Ctrl+Shift+] unfolds at the cursor (the innermost region containing the cursor's line); click on a box toggles. vi: `zc zo za zM zR`.
- The cursor never lands inside a fold: Up/Down step over it; find, goto, undo/redo and any edit that reaches hidden lines open the folds around them first. An edit that breaks a region's start or end line drops that fold. Folds aren't saved.

API (`ui_code.h`):
```c
int ui_code_fold(ui_widget *w, int line, bool folded);   // the region starting at line; ENOENT if none
int ui_code_fold_all(ui_widget *w, bool folded);
bool ui_code_folded(ui_widget *w, int line);
```

## Design
- Regions come from the scanner: extend `code_lang` (b) with a fold hook: per line, the scanner reports block events (`open FUNC`, `close`, `open COMMENT`, `close COMMENT`, Markdown `heading level n`). Lua needs a block-depth counter in the state (every `function do then repeat` opens, `end until` close, so `function … end` is found by depth), packed into the line-end state (cap depth at e.g. 63; deeper: no folds below). C: brace depth in the state.
- A region list (start line, end line, kind) rebuilt lazily for the dirty range when the scan cache changes; folds are a set of start lines, kept valid through `code_buf_on_change` (shift lines; drop a fold whose start or end line changed or whose region vanished).
- View mapping: visible rows ≠ buffer lines. Add one mapping layer (`code_fold.c`): `row_to_line`, `line_to_row`, `visible_count` over a sorted list of folded ranges (a few dozen at most: linear walks are fine). Every place a2 used "row = line - top" goes through it; the vertical scrollbar counts rows.

## Steps
1. Scanner block events for Lua, C, Markdown (`code_lang_*.c`), region building in `code_syntax.c`; host tests first.
2. `sdk/ui/code/code_fold.c`: folded set, mapping, adjust on change (pure, host-tested).
3. Widget: gutter boxes (a2 left gutter drawing in one function), ` … ` marker, keys, mouse on the box, Up/Down/PgUp/PgDn/scroll through the mapping, open-on-reach for find/goto/undo/edit/`ui_code_set_cursor`/`ui_code_select`.
4. vi `z` commands if c3 is in (map in the vi key table, `code_vi.c`).
5. uidemo: the code window gets "Fold all / Unfold all" menu items. Code map.

## Tests
Host: region detection per language: nested Lua functions, `local f = function() … end`, a function on one line (no fold), `if … end` inside a function (not a region, but depth right), `repeat … until` inside; long comment with `--[==[`; C function with braces inside strings/comments, a struct initializer at depth 0 (counts as a region: accept, note it), K&R `{` on its own line; Markdown `#`/`##`/`#` sections, a heading inside a fenced block ignored. Mapping: fold, row↔line both ways, nested fold inside a folded one, unfold outer keeps inner folded. Edits: typing on a fold's first line keeps it if the region still starts there; deleting its `end` drops it; inserting lines above shifts it; undo into a folded range opens it; find match inside opens it. Keys: Up/Down skip, Ctrl+Shift+[ / ].
By hand: box look and the ` … ` marker in uidemo.

## Open
- C structs/initializers at depth 0 fold like functions (no way to tell without parsing); Lua blocks other than functions don't fold (Andre's pick: functions + comments only).
