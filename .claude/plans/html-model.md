# Plan: 17.3b-d2, HTML pages in the document view

Four subtasks, one commit each, in order. Needs 17.3a (`plans/html-rename.md`): names
below are the renamed ones (`sdk/ui/view/`, `ui_view_model`, `UI_VIEW_*`).

## Goal
`ui_view_set_html` shows an HTML page in the document view with the same selection, find,
copy, links and images as Markdown, and reads well: data tables as grids, layout tables
linearized, alignment kept, `<script>`/`<style>` skipped. Forms come in 17.3e-f
(`plans/html-forms.md`).

## Decisions
document.md (was markdown.md) "HTML widget (17.3)". What the code needs beyond it:
- Starting code, from git (removed in 48b938a; take each file as it was at `48b938a^`):
  `sdk/ui/md/html_tok.{c,h}` + `sdk/ui/test/test_ui_html_tok.c` (14.3d, 758852d),
  `sdk/ui/md/html_doc.c` + `sdk/ui/test/test_ui_html_doc.c` (14.3e, 3341ecf). Read their
  commit messages: their decisions stand except where this plan differs. Leave out the
  form-field code (`ui_md_field`, `ui_md_form`, `UI_MD_FIELD`, C_FIELD): 17.3e brings it back.
- Interface (`ui_view.h`), as 14.3e had it under `ui_md_`:
  - `int ui_view_set_html(ui_widget *w, const char *html, size_t len, const char *charset);`
    charset `"utf-8"`, `"iso-8859-1"`, `"windows-1252"` (and `"us-ascii"` as UTF-8);
    NULL: a `<meta>` charset in the first 1024 bytes, else UTF-8; an unknown one reads as
    UTF-8. 0, or -1 and errno (EINVAL, ENOMEM; the old page stays).
  - `const char *ui_view_title(ui_widget *w);` the `<title>`, "" without one or for Markdown.
  - `bool ui_view_charset_known(ui_widget *w);` false when the charset could not be decoded.
- Differences from 14.3e: headings' anchor is their `id` only (no slug); any element's `id`
  and `<a name>` are anchors; tables follow the heuristic below; alignment is kept;
  `display:none`/`hidden` drop an element; `iframe`/`embed`/`object` become a link `[frame]`
  to `src`; `<noscript>` content shows; `<dt>` is bold, `<dd>` one list level in.
- Charset, entities, whitespace, tiny images, lists: as 14.3d/e.

## 17.3b: model and layout additions (Markdown-visible, no HTML yet). Effort M.
1. Block alignment: `uint8_t align` in `ui_view_block` (0 left, 1 center, 2 right), applied
   per line in `finish_line` (`view_layout.c`) as table cells already are. Markdown sets 0.
2. Anchors: `ui_view_anchor { char *name; int block; uint32_t off; }` list in the model
   (owned names, document order). Markdown headings add their slug there; the headings list
   stays for outlines (`ui_view_heading*`). `ui_view_scroll_to_anchor` searches the anchor list
   (first match) and scrolls to the line of `off` (`ui__view_y_of`). Behavior for Markdown is
   unchanged; say so in the test.
3. Tables: `bool head` (row 0 is a header row; Markdown: true, the layout bolds it only when
   set) and `uint8_t *span` per cell (colspan; 1 normally; a cell covered by a span on its
   left has span 0 and no runs). Layout: a spanning cell is as wide as its columns plus the
   gaps between them, the grid draws no inner line through it; column widths come from cells
   with span 1, then a spanning cell wider than its columns widens the last of them. Selection
   copy skips span-0 cells (no extra tab). Markdown sets every span to 1.
4. Host tests (`test_ui_view_layout.c`, `test_ui_view_select.c`): a centered and a right block
   on 2 lines; an anchor in the middle of a block scrolls to its line; a 3-column table with
   a 2-span cell (widths, grid, copy); `head` false gives no bold row.
5. doc: `doc/developer/gui/ui-view.md` only if Markdown behavior shows a change (it should not).

## 17.3c: the tokenizer. Effort S.
1. Bring back `html_tok.{c,h}` as `sdk/ui/view/html_tok.{c,h}` and its test as
   `sdk/ui/test/test_ui_html_tok.c` (`test/host.mk` block; 14.3d used UBSan only, as ASan
   does not start on this host). Add the file to the `ACE_UI_VIEW` sources.
2. One change: the tokenizer's state stays in its struct and `feed` takes any split (already
   true: keep the test that feeds byte by byte), so streaming can come later.
3. Run its tests; the firmware builds. No board run (host-only).

## 17.3d1: HTML into the model (no tables yet). Effort M.
1. `sdk/ui/view/view_html.c` from 14.3e's `html_doc.c`: `ui__view_parse_html(model, html, len,
   charset, &title, &known)` plus the differences listed under Decisions. Tables are left as
   14.3e had them until 17.3d2.
2. Elements: `p div h1-h6 br hr pre code blockquote ul ol li dl dt dd a img b strong i em u s
   strike del center title head script style template noscript iframe embed object`, plus
   14.3e's implied closes. `style` attribute: only `display:none` (spaces and case ignored,
   anywhere in the value) and `text-align:center|right|left`; `align=` on `p div h1-h6`.
3. `ui_view.c`: `ui_view_set_html`, `ui_view_title`, `ui_view_charset_known`; images through the
   existing `UI_IMAGE` path (`src` as written).
4. mdview opens `.html`/`.htm` (by extension, case ignored) with `ui_view_set_html` and
   `ui_view_images_from_files` on the file's folder; its title bar shows `ui_view_title` when
   not empty. uidemo gets an "html" window (a short built-in page); uitest a check.
5. Sample pages for Andre's hand checks (original text, nothing copied from a real site),
   in `programs/tests/html/` (add `tests/html` to `rom_subdirs` in `kernel/main/rom.cmake`),
   reaching `/sys/tests/html/`:
   - `index.html`: links to the other pages, a title, headings with ids and an in-page
     `#anchor` link list at the top;
   - `text.html`: paragraphs, bold/italic, lists nested 3 deep, a definition list, `<pre>`,
     a quote, `<hr>`, centered and right-aligned paragraphs, entities (`&eacute; &mdash;
     &#8364;`), a `display:none` paragraph that must not show, a `<script>` that must not show;
   - `images.html`: `../img.png`, `../img.gif`, `../img.jpg`, `../img.bmp` as block images, a
     small one inline in a sentence, one inside a link, a missing file (shows `[alt]`), and
     `../wide.png` (wider than the window);
   - Latin-1 page `latin1.html` with a `<meta charset=iso-8859-1>` and accented words.
   17.3d2 adds `tables.html` and `mail.html`, 17.3f `forms.html`.
6. doc: `doc/developer/gui/ui-view.md` gets an HTML section (the elements, charsets, what is
   ignored), `doc/user/apps/gui/` mdview page (opens HTML).
7. Host tests: 14.3e's `test_ui_html_doc.c` (every element, implied closes, charsets, 1 MB
   page, allocation failures) adjusted to the differences, plus: `display:none` and
   `hidden` drop the subtree; `id` anchors on a `span` and `<a name>`; `<noscript>` shows;
   `<iframe src=x>` gives a `[frame]` link; alignment from `align=`, `<center>` and `style`.

## 17.3d2: HTML tables. Effort M.
1. In `view_html.c`, buffer each table (its rows, cells, each cell's tokens' effects) until
   `</table>`, then decide: **linearize** when any cell holds a `table p div ul ol dl h1-h6
   blockquote pre form`, or the table has one row or one column; else **grid**. Nested
   tables are always inside a linearized one (the outer one held a table), so the heuristic
   runs again on each inner table.
2. Grid: `colspan` (capped at the column count left), `head` when row 0 is all `<th>`;
   `rowspan` counts as 1 (OPEN_QUESTIONS "HTML tables (17.3d2)"); `<br>` in a cell is a hard
   break if the layout supports breaks in cells (check `view_layout.c`), else a space;
   `<caption>` becomes a centered paragraph above; images in cells show `[alt]` (today's rule).
3. Linearize: each non-empty cell's content becomes ordinary blocks, full width, in source
   order (row by row); empty cells and empty rows make nothing; no separators.
4. Samples: `tables.html` (a price table with a header and a 2-span cell, a table with
   `<br>` in cells, a two-column "sidebar" layout table, a 3-deep nested layout table) and
   `mail.html` (an e-mail newsletter layout: centered 600-px table, header image, two
   columns of text, a footer with small links).
5. Measure: a board test (or `htmltime` step in uitest) times `ui_view_set_html` on a
   generated 1 MB page (paragraphs, links, a few tables, a 300 KB `<script>`) and logs the ms;
   record the number in the commit message and document.md.
6. Host tests: each heuristic trigger (one row, one column, a `p` in a cell, a nested
   table), a grid with colspan and a `th` header, a nested 3-deep layout, an empty-cell
   table that makes nothing, `<caption>`.
7. doc: the table rule in `ui-view.md`'s HTML section.

## Tests (board, each subtask that touches a program)
`mdview` and `ui` `.t` files plus `help`/`gopher` (shared widget). Hand checks to add to
COVERAGE "Checks by hand": each `/sys/tests/html/*.html` in mdview looks right (17.3d1,
d2).

## Open
- `rowspan` counts as 1 (provisional, OPEN_QUESTIONS).
- Data-table cells holding blocks (lists, paragraphs) are linearized today; a later task
  may give cells blocks instead (the decision entry keeps the door open).
- Streaming (`begin`/`append`/`end`) is not planned.
