# Code editor widget (`sdk/ui/ui_code.h`, `sdk/ui/code/`)

A widget of the widget library ([ui.md](ui.md)) for source code: the base of the IDE (9.5) and the text editor app. Tasks 9.2.19a1-d (TASKS.md). Programs opt in with `ACE_UI_CODE`, like the terminal (`ACE_UI_TERM`). Settled choices: "Code editor (9.2.19)" below.

## Code map

Filled by 9.2.19a1 and each later task of the series (file -> one-line purpose).

- `sdk/ui/ui_code.h`: public header; for now only `ui_code_pos {line, col}` (the widget API comes with a2).
- `sdk/ui/code/code_buf.h`, `code_buf.c` (a1): the pure text buffer: lines, clamp and moves, `code_buf_replace` (one primitive for every edit, `splice()`), undo/redo history (steps of `{a, removed, inserted}` records, typing/delete run merging, groups, 256 KB cap, save point), plain-text find and replace-all, change hook. Private to the widget.
- `sdk/ui/test/test_code_buf.c`: host tests of the buffer (links only `code_buf.c` + `ui_utf8.c`).
- Build: `ACE_UI_CODE` in `sdk/ace.mk` and `sdk/ace-program.cmake` (no program uses it yet).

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
