# 16.26e `sdk/ui` code, md and term views: merge the duplicated helpers (no public change)

Decision: DECISIONS "Shared helpers (16.26)". Review `.claude/reviews/16.10-full-code-review.md`
§6.9. Independent of 16.26a-d (if 16.26d is in, use its conventions). Pure refactor: public
headers (`ui_code.h`, `ui_md.h`, `ui_term.h`) unchanged.

## What to merge (checked)
1. **UTF-8 encode in the terminal**: `put_utf8` (`sdk/ui/term/ui_term.c:512`, static) is the
   same as the private `ui_term__utf8` used by `ui_term_sb.c:162,180`. Delete `put_utf8`, call
   `ui_term__utf8`.
2. **Range text in the code editor**, three copies of "the text of [a, b) as a malloc'd
   string": `range_text` in `sdk/ui/code/code_view.c:95` (with `out_len`), `code_vi.c:154`
   (no length), and the one the review places at `code_buf.c:459` (the line numbers moved:
   `grep -n "range\|\[a, b)" sdk/ui/code/code_buf.c`). Keep one, in the buffer layer, as a
   private `code_buf_range(const code_buf *b, ui_code_pos a, ui_code_pos b, size_t *len)`
   declared in `code_buf.h` (`len` may be NULL); the view and vi call it.
3. **Widget-to-view lookup**: `view_of` (`code_fold_view.c:146`) and `code_of` (`ui_code.c:820`)
   do the same check-and-cast. One private `code__view_of(w, fn)` in the code editor's internal
   header (check its name: `sdk/ui/code/code_internal.h` or similar).
4. **Code-point helpers in the Markdown view**: `cp_len`/`cp_count` in `md_layout.c:85,92` and
   `md_select.c:14,21`, and a `cp_count` with a different signature in `ui_md.c:250`. Use the
   library's `ui__utf8_next`/`ui__utf8_count` (`sdk/ui/ui_utf8.c:47,55`) where they fit; where
   a length bound is needed (`left`, `len` arguments), add `ui__utf8_count_n(const char *s,
   size_t len)` to `ui_utf8.c` and use it in all three files.
- Also the review's §6.8, same files and cheap: `code_vi_textobj.c:169-173` duplicate branches;
  merge them. Mention it in the commit.

## Steps
1. One commit: 1, 3, 2, 4, `make test` after each.
2. `.claude/modules/apps/code-editor.md` (Code map: `code_buf_range`), `ui.md` (Code map:
   `ui__utf8_count_n` if added).
3. `make board-test BOARD_TEST_ARGS="term vterm mdview help ide"`, then the full battery.

## Tests
- Host: if `ui__utf8_count_n` is added, checks in the ui utf8 host test (`grep -ln utf8
  sdk/ui/test`): empty, ASCII, a 2-, 3- and 4-byte sequence, a bound that cuts a sequence in
  half (counts it as one, as `cp_count` did: read the old code to keep its rule).
  `code_buf_range` gets checks in `test_ui_code.c`: empty range, one line, across lines, to the
  end of the buffer, `len` NULL.
- Existing: `test_ui_code.c`, `test_ui_md.c`, `test_ui_term.c` unchanged.

## Docs
- None in `doc/`. `.claude/modules/apps/` Code maps only.

## Open
- None.
