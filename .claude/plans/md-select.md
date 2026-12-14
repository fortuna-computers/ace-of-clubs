# 9.2.18d1 Markdown view: selection model (pure C)

## Goal
The pure part of selection and copy for the Markdown view: a point maps to a position in the document, a word around a position, which part of each fragment is selected, and the plain text of a selection. There's no widget work in this task (9.2.18d2, `md-select-view.md`, wires it in). Host-tested.

## Decisions
- See `modules/apps/markdown.md` "Selection and copy (9.2.18d)" (copy format, word rule, table order, highlight rules).
- **A position** is a byte offset into `doc.text` (0..`text_len`), always on a code point boundary. A selection is `[a, b)` with `a <= b`; callers order the anchor and the moving end.
- Blocks' texts abut in `doc.text` (no separator bytes), so the end of block N and the start of block N+1 are the same offset. Every function that crosses blocks works from `doc.blocks` and the runs, not from the bytes.

## Interface (private, `sdk/ui/md/md_internal.h`, new section "the selection (md_select.c)")
```c
// The position nearest to (x, y), in page coordinates (the layout's, before scrolling).
// Above the first line: 0; below the last: text_len. On a line: the code point
// boundary nearest x in the fragment under x, else the line's start (left of it)
// or end (right of it); between two fragments of a line (table columns): the
// nearer one's edge. A y in a gap between lines: the start of the next line.
// A generated fragment (bullet, number, "[", "]") snaps to the text beside it
// (the next text fragment's start for prefixes and "[", the previous one's end for "]").
uint32_t ui__md_pos_at(const ui_md_layout *l, const ui_md_doc *d, int x, int y);

// The word around pos, inside pos's block (or table cell): the run of one class
// (word: letters, digits, '_', any non-ASCII; blank; other) holding the code
// point at pos, else the one before it; an empty block gives [pos, pos).
void ui__md_word_at(const ui_md_doc *d, uint32_t pos, uint32_t *from, uint32_t *to);

// Fragment i's selected bytes for the selection [a, b): true and *from/*to
// (0..frag.len, from < to) when some of it is selected. A generated fragment
// is wholly selected when the text character beside it is (the following
// one for prefixes and "[", the preceding one for "]").
bool ui__md_frag_sel(const ui_md_layout *l, int i, uint32_t a, uint32_t b,
                     uint32_t *from, uint32_t *to);

// The selection [a, b) as plain text, as the decision says; malloc'd and
// NUL-terminated, *len its length without the NUL. NULL and errno ENOMEM. a == b gives "".
char *ui__md_sel_text(const ui_md_doc *d, uint32_t a, uint32_t b, size_t *len);
```
`ui__md_pos_at` needs `ui_md_frag.off/len` in bytes and one cell per code point (as `md_layout.c` lays them out: `flow()` gives one cell per code point). Use the `ui__utf8_*`-style stepping that `md_layout.c` already uses. Don't link `ui_utf8.c` into the host test unless `md_layout.c` already does.

## Steps
1. Read `sdk/ui/md/md_internal.h`, `md_doc.c` (how runs, `UI_MD_BREAK`, list markers and table cells go in) and `md_layout.c`'s `flow()`/`finish_line()` (how frags carry `off`, `gen` and `link`).
2. Add `sdk/ui/md/md_select.c` with the four functions, plus a one-line entry at the top of `md_internal.h` (each file's job).
3. Plain text rules for `ui__md_sel_text`, walking blocks in order:
   - Take each block (or table cell) whose text meets `[a, b)`: its runs' bytes clipped to the selection. A run with `UI_MD_BREAK` that starts inside `(a, b)` adds `\n` before its text. An `UI_MD_ALT` run adds `[` when its start is covered and `]` when its end is.
   - Between two emitted blocks, add `\n` when the second is a tight list item (`tight` and `list > 0`). Otherwise add a blank line (`\n\n`).
   - A block with `marker` whose first text offset lies in `[a, b)` (or that is empty and inside the selection) gets its prefix: `- ` (bullet), `N. ` (`number`), `[ ] `/`[x] ` (task), after `2 * (list - 1)` spaces. A continuation block inside a list item gets the indent but no marker. Quotes get nothing. Headings are plain text. `UI_MD_RULE` emits nothing and no separator.
   - Code blocks keep their `\n`s.
   - Tables: for the rows the selection meets, cells joined by `\t` and rows ended by `\n` (the last row has no `\n`), and only the cells it meets.
   - Trailing: no newline at the end.
4. Host test `sdk/ui/test/test_ui_md_select.c`, added to `kernel/Makefile`'s host test recipe next to `test_ui_md_layout` (same sources plus `md_select.c`). Build the doc and layout as `test_ui_md_layout.c` does (fixed 7x14 cell, a known width).
5. `modules/apps/markdown.md` Code map: add `md_select.c` and its test (in this commit).
6. `make test` passes; commit `9.2.18d1: ...`, delete this plan, and set the `TASKS.md` row to d1 ✅.

## Tests (host)
- `pos_at`: a point inside a word gives the nearest boundary (left half of a cell → its start, right half → its end). A point left of a line gives the line start, right of it the line end. Above the page gives 0, below the page `text_len`, a gap between blocks the next line's start. A wrapped paragraph's second line gives offsets after the first line's. A UTF-8 text (`é`, `•`) always lands on code point boundaries. A bullet's cell gives the item's first text offset. In a 2-column table, a point in column 2 gives an offset in cell 2's text.
- `word_at`: `foo bar` at `b` gives `bar`. At a space it gives the blank run. At the end of a block it gives the last word, and it doesn't merge with the next block's first word (`end` + `Next` abut in `doc.text`). `snake_case` is one word, `a.b` three runs, and non-ASCII counts as word.
- `frag_sel`: a selection inside one fragment gives the right byte range. A selection crossing a bold/plain boundary gives two fragments partly selected. A wrapped link selected through the wrap covers both fragments. A bullet is selected only when its item's first character is. The alt `]` is selected with the alt's last character.
- `sel_text`:
  - whole doc `# Title\n\npara one\n\n- a\n- b\n\n1. x\n2. y` gives `Title\n\npara one\n\n- a\n- b\n\n1. x\n2. y`
  - a nested list gives 2-space indents, and a task list gives `[ ] `/`[x] `
  - partial: from the middle of item a to the middle of b gives `rest-of-a\n- start-of-b` (no marker for a)
  - a hard break gives `\n`, and a code block keeps its lines
  - a quote has no `>`, and a rule contributes nothing
  - a table `| h1 | h2 |\n|---|---|\n| a | b |` gives `h1\th2\na\tb`
  - `**bold** and [link](u)` gives `bold and link`, and `![alt](i.png)` gives `[alt]`
  - `a == b` gives `""` with len 0
  - an allocation failure gives NULL and ENOMEM, if `ui__md_realloc`-style injection is cheap; otherwise skip this one

## Docs
None for this task (private). 9.2.18d2 updates `doc/developer/gui/ui-md.md`.

## Open
OPEN_QUESTIONS "Markdown view (9.2.18 ...)": positions in generated text snap, no triple-click.
