# Plan 9.2.19b: code editor syntax highlighting

## Goal
Highlighting in the `ui_code` widget for Lua, C and Markdown with our own line-state scanner, plus Ctrl+/ toggle comment and bracket matching that skips strings and comments. Needs 9.2.19a2 done.

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (Highlighting). What the code needs beyond it:
```c
// ui_code.h
typedef enum {
    UI_CODE_NORMAL, UI_CODE_KEYWORD, UI_CODE_BUILTIN, UI_CODE_STRING, UI_CODE_NUMBER,
    UI_CODE_COMMENT, UI_CODE_OPERATOR, UI_CODE_HEADING, UI_CODE_EMPHASIS, UI_CODE_CODE,
    UI_CODE_LINK, UI_CODE_CLASS_COUNT
} ui_code_class;
int ui_code_set_language(ui_widget *w, const char *name);   // "lua", "c", "markdown", NULL; else EINVAL
const char *ui_code_language(ui_widget *w);                 // NULL: none
int ui_code_set_class_color(ui_widget *w, ui_code_class cls, int color);  // card palette index
int ui_code_set_class_style(ui_widget *w, ui_code_class cls, bool bold);
int ui_code_toggle_comment(ui_widget *w);   // as Ctrl+/; 0 also when the language has none
```
Scanner interface (private, `sdk/ui/code/code_syntax.h`):
```c
typedef struct { uint16_t state; } code_state;    // 0 = start of file / plain
typedef struct { int col, len; uint8_t cls; } code_span;
typedef struct code_lang {
    const char *name;
    const char *line_comment;            // "-- ", "// ", NULL
    // Scan one line from state `in`; fill up to max spans (sorted, gaps = NORMAL);
    // return the state at the line's end.
    uint16_t (*scan)(const char *s, size_t len, uint16_t in, code_span *sp, int *n, int max);
} code_lang;
const code_lang *code_lang_find(const char *name);
```
The state is a small integer: Lua packs "in long comment/string" + the `=` level (cap 15); C "in block comment"; Markdown "in fenced block" + fence char/length. Keyword lists are sorted string tables (binary search).

## Steps
1. `sdk/ui/code/code_syntax.c` (cache, rescan), `code_lang_lua.c`, `code_lang_c.c`, `code_lang_md.c`: pure, no ui calls.
2. State cache: one `uint16_t` per line end in the widget, kept in step with the buffer through a1's `code_buf_on_change` hook (insert/remove entries, mark the first changed line dirty). Rescan lazily: before painting row r, make sure lines up to r are scanned (scan forward from the first dirty line; stop early once a line's new end state equals its cached one and it's past the edited range). Spans are computed per visible line at paint time, not stored.
3. Paint: draw each span in its class color (`FIELD` background, selection overrides). Bold: draw the span again 1 px right (the Markdown view's overstrike, see `modules/apps/ui.md` "Markdown view (9.2.18)"), clipped to the text area.
4. Default colors: pick card palette indices that read on the theme's `FIELD` (white by default): keyword blue, builtin dark cyan, string dark red, number magenta, comment green, operator/normal `FIELD_TEXT`, heading blue + bold, emphasis dark gray, code dark red, link blue; keyword bold. The palette's indices are in the card docs: grep `~/prj/fortuna-graphics-card/doc/protocol.md` for "palette" (the message box uses blue 1, red 8, yellow 14, white 15, black 0: `sdk/ui/ui_msgbox.c`). Store them in one table in `code_syntax.c`.
5. Lua rules: keywords (5.5: `and break do else elseif end false for function global goto if in local nil not or repeat return then true until while`), builtins (`_G _VERSION assert collectgarbage dofile error getmetatable ipairs load loadfile next pairs pcall print rawequal rawget rawlen rawset require select setmetatable tonumber tostring type xpcall coroutine debug io math os package string table utf8`), `--` comments, `--[==[ ]==]` and `[==[ ]==]` across lines, `'` `"` strings with escapes (`\z` continues to the next line: state), numbers (dec, hex, `0x1p4`, `1e-3`, `3.`), attributes `<const>`/`<close>` as keyword, operators.
6. C rules: C99 keywords + `bool true false NULL`, `#` lines as keyword (continued with `\`), `//`, `/* */` across lines, strings/chars with escapes, numbers with suffixes.
7. Markdown: `#`-headings (whole line), setext underline `===`/`---` lines as heading, `*x*`/`_x_`/`**x**` emphasis within a line, `` `code` ``, fenced ```` ``` ````/`~~~` blocks as CODE across lines (state), `[text](url)` and `<url>` as LINK, list markers `- * + 1.` and `>` as OPERATOR.
8. Bracket matching: a2's `code_brackets.c` skip callback asks the scanner whether a position is inside STRING/COMMENT/CODE (scan that line from its cached start state).
9. Toggle comment (Ctrl+/: HID 0x38 with Ctrl): lines = selected lines (a selection ending at col 0 excludes that line) or the cursor's; if every non-blank one starts (after indent) with `line_comment` (or its trimmed form `--`/`//`), remove it (and one following space); else insert `line_comment` at the minimum indent of the non-blank lines. One group (one undo step); selection kept over the same lines.
10. Code map in `modules/apps/code-editor.md`; uidemo's code window gets a language drop-down (none/Lua/C/Markdown) and sample text for each.

## Tests
Host, `sdk/ui/test/test_code_syntax.c` (scanner only, pure): per language, a table of `{line, in state} → spans, out state`. Corner cases: Lua `--[==[ x ]] y ]==]` closes only at `]==]`; `[[` inside a string isn't a long string; `"a\"b"` one string; `'it''s'` two strings; unclosed `"abc` ends at line end (state back to 0); `\z` continues; `0x1p4`, `1e`, `..` vs `1..2`; `local x <const> = 1`. C: `/* a */ b /* c` → state in comment; `"/*"` is a string; `'\''`; `#define X \` continued; `//` inside a string. Markdown: ```` ```lua ```` opens, ```` ``` ```` closes, `~~~` doesn't close a ``` fence; `**bold**`, `a*b` not emphasis start mid-word (keep it simple: `*` followed by non-blank); heading `# x`, `#x` (not a heading, CommonMark).
Host, `test_ui_code.c`: rescan stops early (count scanned lines through a test hook after an edit in the middle of a 1,000-line file without block comments: ≤ 2), opening `--[[` at the top rescans to the end; set_language EINVAL; toggle comment add/remove/mixed/blank lines/undo; bracket skip inside a string.
By hand: colors and bold look in uidemo (Andre).

## Open
- Default colors and keyword bold (Andre checks by eye). No nested highlighting in fenced Markdown code blocks. No theme roles for syntax colors.
