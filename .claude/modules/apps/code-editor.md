# Code editor widget (`sdk/ui/ui_code.h`, `sdk/ui/code/`)

A widget of the widget library ([ui.md](ui.md)) for source code: the base of the IDE (9.5) and the text editor app. Tasks 9.2.19a1-d (TASKS.md). Programs opt in with `ACE_UI_CODE`, like the terminal (`ACE_UI_TERM`). Settled choices: "Code editor (9.2.19)" below.

## Code map

Filled by 9.2.19a1 and each later task of the series (file -> one-line purpose).

- `sdk/ui/ui_code.h`: public header: `ui_code_pos`, the widget API (a2); events `UI_CODE_CURSOR/FIND/REPLACE` are at the end of `ui.h`'s enum. User doc: `doc/developer/gui/ui-code.md`.
- `sdk/ui/code/code_internal.h` (a2): the `code_view` state struct shared by the widget's files, the `code_snap`/`code__finish` pattern (snapshot before a change; after it: clamp, relayout, scroll to the cursor, brackets, invalidate what moved), bracket API.
- `sdk/ui/code/ui_code.c` (a2): geometry (gutter, cells and tabs: `code__cell_of`/`code__col_at`), lazy widest-line measure and the scroll bars (`code__relayout`), the buffer's change hook (row invalidation), blink, painting (`paint_gutter` draws the fold box through `code__paint_fold`), the proc and the program API including find/replace.
- `sdk/ui/code/code_view.c` (a2): what the user does: keys (moves, editing, Tab indent/outdent, undo, Ctrl+F/H, F3), typed characters, clipboard (`code__edit_cmd`, context menu), mouse (click, drag, double-click words, gutter lines). Every action ends in `user_done`, which emits `UI_CHANGED`/`UI_CODE_CURSOR`.
- `sdk/ui/code/code_brackets.c` (a2): pure nesting-aware bracket match from a position, with the skip callback 9.2.19b fills for strings/comments.
- `sdk/ui/code/code_syntax.h`, `code_syntax.c` (b): the scanner interface (`code_lang`, `code_span`), shared helpers (number scan, sorted word tables), the default class colors table, and the cache `code_syn`: one end state per line, lazy rescan from the first dirty line with early stop, spans of the painted line cached; fed by the buffer's change hook.
- `sdk/ui/code/code_lang_lua.c`, `code_lang_c.c`, `code_lang_md.c` (b): the three line scanners (pure).
- `sdk/ui/test/test_code_syntax.c` (b): scanner tables and the cache's rescan counts. Toggle comment (`code__toggle_comment`) is in `code_view.c`; painting by span (`draw_styled`) and the language API in `ui_code.c`.
- `sdk/ui/code/code_fold.h`, `code_fold.c` (d): the folded set (a sorted list of `{start, end}`; hidden lines are start+1..end), the regions it validates against, the line <-> row mapping (`row_of`, `line_of`, `rows`, `visible`; `top` in the widget is a row), and how a text change shifts or drops folds (`code_fold_changed`). Pure.
- `sdk/ui/code/code_regions.c` (d): `code_fold_scan`, the regions of a text per language, read from the highlighter's spans (keywords, operators and comments already classed): Lua depth stack, C brace depth, Markdown heading stack. Pure; whole text per call.
- `sdk/ui/code/code_fold_view.c` (d): the widget's side: lazy rescan (`code__fold_sync`, called from relayout and paint), row helpers, gutter box and ` ... ` marker painting, fold commands (keys, click) and `ui_code_fold*`. The cursor is moved out of a fold by `refresh`, and `code__finish` opens what hides it.
- `sdk/ui/test/test_code_fold.c` (d): host tests of regions per language, mapping and change adjustment; widget behavior is in `test_ui_code.c` (`test_fold`).
- `sdk/ui/test/test_ui_code.c` (a2): host tests of the widget on the fake backend.
- `sdk/ui/code/code_buf.h`, `code_buf.c` (a1): the pure text buffer: lines, clamp and moves, `code_buf_replace` (one primitive for every edit, `splice()`), undo/redo history (steps of `{a, removed, inserted}` records, typing/delete run merging, groups, 256 KB cap, save point), plain-text find and replace-all, change hook. Private to the widget.
- `sdk/ui/test/test_code_buf.c`: host tests of the buffer (links only `code_buf.c` + `ui_utf8.c`).
- Build: `ACE_UI_CODE` in `sdk/ace.mk` and `sdk/ace-program.cmake`; `uitest` (`test_code`) and `uidemo` (window `code`) use it (`kernel/main/rom.cmake`); `test/examples/check.py` builds examples that include `ui_code.h` with it.

## Decisions

- **2026-12-13, Code editor (9.2.19).** A new opt-in widget, not an extension of the text area (whose whole-text relayout and 16 KB cap don't fit code): `sdk/ui/ui_code.h`, sources in `sdk/ui/code/`, `ACE_UI_CODE`; reuses the scrollbar, clipboard helpers and UTF-8 code. Built as: a1 buffer (pure), a2 widget, b highlighting, d folding, c1-c4 vi mode.
  - **Buffer.** An array of lines; positions `ui_code_pos {line, col}`, 0-based, col in bytes, out-of-range positions clamped. No size limit (ENOMEM only). Invalid UTF-8 on load is replaced by U+FFFD (`ui_code_replaced` counts them so the app can warn); `\r` is dropped (CRLF files are saved as LF). Undo: word-sized runs (typing groups until a blank after a word, a cursor jump, or a switch between typing and deleting; paste, cut, indent, replace-all: one step each), history capped at 256 KB of text (oldest go; the newest step is always kept), save point inside the history (undo back to it clears "modified"); loading clears it. Find: plain text (backward, ASCII case folding, whole word), wraps.
  - **Widget.** Tab inserts a real tab or N spaces (`ui_code_set_tabs(w, width, spaces)`, default 4 spaces); auto-indent copies the line above's leading whitespace; no wrap; line-number gutter; bracket matching; the font is the widget's (`ui_widget_set_font`; a font picker is the library dialog 9.2.20). Events: `UI_CHANGED` (user edits), `UI_CODE_CURSOR` (user moves). Find and replace outside vi go through the app: Ctrl+F/Ctrl+H emit `UI_CODE_FIND`/`UI_CODE_REPLACE`, the app shows its dialog and calls `ui_code_find`/`_replace`/`_replace_all`.
  - **Highlighting.** Our own line-state scanner (no library: tree-sitter is too big, Scintilla's lexers need its C++ document): one state cached per line end, rescans until states match. Languages are built-in C tables (Lua, C, Markdown), picked by name; extension mapping is the app's. Colors: fixed palette defaults in the widget, `ui_code_set_class_color` overrides (no theme roles, no WM change). Ctrl+/ toggles line comments.
  - **Folding.** By syntax, functions and comments only: Lua `function … end` and long comments, C function bodies and `/* */`, Markdown heading sections. [-]/[+] in the gutter.
  - **vi mode.** `ui_code_set_vi`; core motions/operators/visual/replace mode `R`, plus `.` repeat, text objects, `f t F T ; , %`, search `/ ? n N * #` and `:s`/`:%s` with regex. The app draws the mode and command line (`UI_CODE_VI_STATUS`); `:` commands other than `:<n>` and `:s` go to the app as `UI_CODE_COMMAND`. Regex: neatvi's `regex.c` (ISC, same as `/sys/vi`: ERE + `\<` `\>`, UTF-8 aware, small) vendored unchanged in `sdk/regex/` with renamed symbols; chosen over moving musl's regex out of sbase (bigger, wide-char based).
  - Why: a code view must stay fast on big files and be usable by a GUI vi user; policy (files, dialogs, status bar, ex commands) stays in apps. Andre's choices.
- **2026-12-13, Code editor options (9.5d) planned.** `ui_code_set_options(w, flags)` / `ui_code_options(w)` switch at run time what was fixed: line numbers (`UI_CODE_NO_LINE_NUMBERS`, until now a creation flag only), and new `UI_CODE_NO_AUTO_INDENT`, `UI_CODE_NO_BRACKETS`, `UI_CODE_NO_FOLDING`; all on by default (flags turn things off, as the existing one). Why: the IDE's Settings (9.5) apply editor options to open tabs without recreating the widget. Plan `code-options.md`.

## Open questions

See OPEN_QUESTIONS "Code editor (9.2.19)".
