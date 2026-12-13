# Plan 9.2.19a1: code editor buffer (pure)

## Goal
The pure text model of the code editor widget: lines, positions, edits, undo/redo with a save point, plain-text find and replace. No drawing, no WM. Host-tested only. The widget (9.2.19a2, `code-widget.md`) sits on it.

## Decisions
`modules/apps/code-editor.md`, entry "Code editor (9.2.19)" (Buffer). What the code needs beyond it:
- Files: `sdk/ui/code/code_buf.c`, `sdk/ui/code/code_buf.h` (private to the widget; `code_` prefix, not `ui_`). `ui_code_pos` is declared in `sdk/ui/ui_code.h` (public header, created here with only that type and a comment saying the widget comes in a2), which `code_buf.h` includes.
- Opt-in like the terminal: add `ACE_UI_CODE` in `sdk/ace.mk` and `sdk/ace-program.cmake` (`sdk/ui/code/*.c` + `ACE_UI`; model: `ACE_UI_TERM`, `sdk/ace-program.cmake:71`, `sdk/ace.mk:60`), and `sdk/ui/code/*.h` in ace.mk's `ACE_DEPS` header list next to `ui/term/*.h`. No program uses it yet.

## API (code_buf.h)
```c
typedef struct code_buf code_buf;
code_buf *code_buf_new(void);
void code_buf_free(code_buf *b);
// Replace everything; '\r' dropped; invalid UTF-8 → U+FFFD (count in *replaced);
// clears undo, unmodified. ENOMEM leaves the old text.
int code_buf_set(code_buf *b, const char *s, size_t len, size_t *replaced);
char *code_buf_text(const code_buf *b, size_t *len);     // malloc'd, '\n' joined
int code_buf_lines(const code_buf *b);                   // >= 1
const char *code_buf_line(const code_buf *b, int n, size_t *len);
ui_code_pos code_buf_clamp(const code_buf *b, ui_code_pos p);  // also to a code point start
int code_buf_cmp(ui_code_pos a, ui_code_pos b);
// Moves (pure position math): by code point, by word (9.2.15 classes), line start/end, first non-blank.
ui_code_pos code_buf_next(const code_buf *b, ui_code_pos p);
ui_code_pos code_buf_prev(const code_buf *b, ui_code_pos p);
ui_code_pos code_buf_word_next(const code_buf *b, ui_code_pos p);
ui_code_pos code_buf_word_prev(const code_buf *b, ui_code_pos p);
void code_buf_word_at(const code_buf *b, ui_code_pos p, ui_code_pos *from, ui_code_pos *to);
// Edits. kind groups typing: CODE_EDIT_TYPE (merges into the open run),
// CODE_EDIT_DELETE (merges into an open delete run), CODE_EDIT_BLOCK (own step).
// Replaces [a, b) with s; returns the position after the inserted text in *end.
int code_buf_replace(code_buf *b, ui_code_pos a, ui_code_pos bpos, const char *s,
                     int kind, ui_code_pos *end);
void code_buf_break_run(code_buf *b);   // the widget calls it on a cursor jump
// Groups several edits into one undo step (indent of N lines, replace all).
void code_buf_group_begin(code_buf *b);
void code_buf_group_end(code_buf *b);
// Undo/redo: return 1 done, 0 nothing to do; *sel_a/*sel_b: where to put the selection.
int code_buf_undo(code_buf *b, ui_code_pos *sel_a, ui_code_pos *sel_b);
int code_buf_redo(code_buf *b, ui_code_pos *sel_a, ui_code_pos *sel_b);
bool code_buf_can_undo(const code_buf *b);
bool code_buf_can_redo(const code_buf *b);
bool code_buf_modified(const code_buf *b);
void code_buf_set_saved(code_buf *b, bool saved);  // false: modified with no save point
// Find from p (forward: at or after; backward: before), wraps. 1 found, 0 not.
#define CODE_FIND_BACKWARD 0x01
#define CODE_FIND_ICASE    0x02
#define CODE_FIND_WORD     0x04
int code_buf_find(const code_buf *b, const char *needle, ui_code_pos p, unsigned flags,
                  ui_code_pos *from, ui_code_pos *to, bool *wrapped);
int code_buf_replace_all(code_buf *b, const char *needle, const char *repl, unsigned flags);
// Line-number hook for later tasks: called after each change with the first
// changed line and the line delta (b's state cache and d's folds use it).
void code_buf_on_change(code_buf *b, void (*fn)(void *u, int line, int old_n, int new_n), void *u);
```
The flag values of `CODE_FIND_*` must equal the public `UI_CODE_BACKWARD/ICASE/WORD` a2 adds.

## Steps
1. Header `sdk/ui/ui_code.h` with `typedef struct { int line, col; } ui_code_pos;` and a header comment; `ACE_UI_CODE` in both build files.
2. Storage: `char **line; size_t *len; int n, cap` (lines without `'\n'`, not NUL-ended required but keep a NUL for easy scanning). Edits splice in the affected lines only.
3. Load: one pass, splitting on `'\n'`, dropping `'\r'`, validating UTF-8 with `sdk/ui/ui_utf8.c`'s helpers (check `ui_internal.h` for their names) and writing `EF BF BD` for each maximal invalid subsequence (one per bad byte is fine; count them).
4. Word classes: the same as plan `ui-double-click.md` step 1 (`is_word` in `sdk/ui/ui_edit.c:103`: alnum, `_`, bytes >= 0x80; blank = space, tab; other). Don't link `ui_edit.c` into the buffer: copy the 3-line predicate (`ui_edit` works on one string).
5. Undo log: a list of steps; a step is a list of records `{pos, removed text, inserted text, cursor before/after}`. Run merging per the decision entry: a TYPE record merges with the open step if it continues at the previous record's end and doesn't start a new word after a blank (insert of a non-blank after a blank closes the run first); DELETE merges with an open DELETE run that continues at the same place (Backspace leftward or Delete at the same spot); any other kind, `break_run`, undo/redo or a group closes the run. Cap: sum of removed+inserted bytes over all steps ≤ 256 KB (`CODE_UNDO_CAP`); drop the oldest whole steps, never the newest. A new edit after undo drops the redo tail.
6. Save point: an index into the step list (or -1 = none / dropped by the cap). `modified` = current index ≠ save index. A merge into the saved step must first close the run (typing after a save starts a new step).
7. Find: per line, `memmem`-like with ASCII folding; WORD = match bounded by non-word classes; across the end wraps once to the start (`*wrapped = true`). Needles with `'\n'`: EINVAL (single-line search). Empty needle: EINVAL.
8. `replace_all`: one group, from the start, returns the count; 0 leaves undo untouched.
9. Module file `.claude/modules/apps/code-editor.md`: fill the Code map (`ui_code.h`, `code/code_buf.c/.h`); a one-line pointer to it in `modules/apps/ui.md`'s Code map.

## Tests (host, `sdk/ui/test/test_code_buf.c`, added to kernel/Makefile's test list; it links only `code_buf.c` + `ui_utf8.c`)
- Round trip: `""`, `"a"`, `"a\n"`, `"a\nb\n"`, `"\n\n"` → same text back; line counts 1, 1, 2, 3, 3.
- `"a\r\nb\r"` → `"a\nb"`; `"a\xffb"` → `"a\xEF\xBF\xBDb"`, replaced 1; a truncated 3-byte sequence at the end.
- Clamp: line 99 → last; col past end → end; col inside a code point → its start; negative → 0.
- Replace across lines (join, split), insert `"x\ny\n"` in the middle; `end` position right.
- Undo runs: type `foo bar` char by char → two steps (`foo`, ` bar`); Backspace ×3 → one step; type then delete → two; a `break_run` splits; paste (BLOCK) one step; group of 5 edits one step; undo restores selection; redo after a new edit is gone.
- Save point: type, save, type, undo → unmodified; undo again → modified; redo ×2 → modified; cap dropping the saved step → modified until saved again.
- Cap: 300 KB single insert kept alone; many small steps trimmed from the oldest; total ≤ cap after.
- Find: forward/backward, ICASE (`É` not folded), WORD (`foo` in `foobar` no, in `a.foo(` yes), wrap flag, not found, needle with `\n` EINVAL. Replace all: count, one undo restores all.
- Change hook: line/old/new counts for an in-line edit, a split, a join, a load.

## Open
- Positions past a line's end are clamped, not kept as virtual columns (vi's `$` goal column is the widget's job).
- U+FFFD per bad byte vs per maximal subsequence: pick per bad byte if simpler; note it in OPEN_QUESTIONS.
