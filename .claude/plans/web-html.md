# 14.3d-g: HTML and inline form fields in `ui_md` (for the web browser)

## Goal
`ui_md` shows a subset of HTML, with inline form fields, beside its Markdown path. Our own
forgiving tokenizer fills the same document model md4c fills, so layout, scrolling, link focus
and selection are reused. Decisions: web.md "Web browser (14.3)" (the HTML subset and the form
controls are listed there). Module file: `.claude/modules/apps/markdown.md` (each subtask adds
its files to the Code map).

## Facts from the code
- The model is `ui_md_doc` (`sdk/ui/md/md_internal.h`): a flat list of blocks (PARA, HEADING,
  CODEBLOCK, RULE, TABLE; quote and list depth, list markers) holding styled runs into one text
  buffer, plus links, tables and headings. `md_doc.c` fills it from md4c's callbacks;
  `md_layout.c` lays it out (fragments, decorations, link boxes in Tab order);
  `md_select.c` does selection; `ui_md.c` is the widget (`ui_md_set_text` at `:791`, `UI_LINK`
  emitted at `:359` with the target as written).
- Behavior page: `doc/developer/gui/ui-md.md`. The widget does no navigation: the program
  resolves links (the browser uses `url_resolve` from `sdk/http/url.h`, 14.3a).
- Standard widgets for the fields exist (`sdk/ui/ui.h`): `ui_field_new` (`ui_field_set_password`,
  `ui_field_set_max_length`), `ui_area_new`, `ui_check_new`, `ui_radio_new`, `ui_dropdown_new`,
  `ui_button_new`. `UI_ACTIVATE` is Enter in a field.
- Adding to the widget library: "Adding a widget" in `modules/apps/ui.md` (host tests on the
  fake backend, `uitest`, `uidemo`). `ACE_UI_MD` already brings `sdk/ui/md/*.c` (glob: touch
  `kernel/main/rom.cmake` after adding a file).

## 14.3d: HTML tokenizer (S-M, Sonnet)
1. `sdk/ui/md/html_tok.[ch]`, pure (named `ui__html_*`, private): a streaming tokenizer fed
   any split of the input. Tokens: start tag (lower-cased name, attributes with decoded values,
   self-closing flag), end tag, text (entities decoded), comment (dropped), doctype (dropped).
   The contents of `script` and `style` are skipped up to their end tag; `textarea` and `title`
   are raw text (entities decoded, no tags). Forgiving: `<` not followed by a name is text,
   unquoted and valueless attributes, a missing `>` at the end of input ends the tag.
2. Entities: numeric (decimal and hex, invalid ones to U+FFFD) and a table of the common named
   ones (at least `amp lt gt quot apos nbsp copy reg trade hellip mdash ndash lsquo rsquo
   ldquo rdquo laquo raquo bull middot deg times divide euro pound yen cent sect para`, plus
   Latin-1 letters `agrave`..`yuml`). An unknown name stays as written.
3. Charset: an input decoder for UTF-8 (bad bytes to U+FFFD), ISO-8859-1 and Windows-1252,
   chosen by the caller; text and attribute values come out as UTF-8.
4. Host test `sdk/ui/test/test_ui_html_tok.c`: every token kind, attributes in all three quote
   styles, input split at every byte (same tokens), script with `</scr` inside a string, the
   entities, a bare `<`, `&` with no `;`, a 1252 quote (0x93) to U+201C, bad UTF-8.

## 14.3e: HTML into the document model (M, Opus)
1. `sdk/ui/md/html_doc.c`: the tokens into `ui_md_doc`, as `md_doc.c` does for md4c. Elements
   (web.md's list): block elements open a block; `h1`-`h6` HEADING (with anchors from `id`
   kept as given, else GitHub's slug); `pre` CODEBLOCK; `hr` RULE; `ul`/`ol`/`li` with depth
   and markers (`ol start`); `dl` (`dt` bold, `dd` indented one list level); `blockquote`
   quote depth; `table`/`tr`/`td`/`th` TABLE (the first row with `th` is the header, else an
   empty header row is not invented: row 0 is the first row); `a href` link runs; `b strong`,
   `i em`, `code tt kbd samp`, `s del strike` styles; `br` BREAK; `img` alt text as a link to
   its `src` (`UI_MD_ALT` + `UI_MD_LINK`; empty alt: the file name); `iframe src` as a link
   "[frame]"; `noscript` shown; `title` text kept apart (not in the page); `head`, `select`'s
   options (until 14.3f) and unknown elements: their text is shown, the tags ignored.
2. Whitespace collapses outside `pre`; implied closes: a block start closes an open `p`;
   `li` closes the previous `li`, `td`/`th` the previous cell, `tr` the previous row; an end
   tag with no open match is ignored; the end of input closes everything.
3. `<meta charset>` and `<meta http-equiv content="...charset=">` switch the decoder if they
   come in the first 1024 bytes and the caller passed no charset.
4. API in `sdk/ui/ui_md.h`:
   ```c
   // Like ui_md_set_text, for HTML: charset is "utf-8", "iso-8859-1", "windows-1252" or NULL
   // (from <meta>, else UTF-8); an unknown one is read as UTF-8 and ui_md_charset_known says so.
   int ui_md_set_html(ui_widget *w, const char *html, size_t len, const char *charset);
   const char *ui_md_title(ui_widget *w);   // <title> after ui_md_set_html, "" without one
   bool ui_md_charset_known(ui_widget *w);
   ```
5. Host test `sdk/ui/test/test_ui_html_doc.c`: each element above into the expected blocks and
   runs, the implied closes, whitespace, a table without `th`, a link inside a list inside a
   quote, `img` without alt, `<meta charset=windows-1252>`, an empty document, a 1 MB document
   (time and no leak). Board: a `test_md_html()` in `uitest` (`ui.t`), and an "HTML" page in `uidemo`.
6. Docs: `doc/developer/gui/ui-md.md` (HTML section: the elements, the charsets, the title).

## 14.3f: form fields in the model and layout (M, Opus)
1. Model (`md_internal.h`): `ui_md_form` (action as written, method GET/POST, enctype; a
   multipart one is kept and marked unsupported) and `ui_md_field` (kind: TEXT, PASSWORD,
   HIDDEN, CHECK, RADIO, SELECT, TEXTAREA, SUBMIT, RESET, BUTTON, UNSUPPORTED (file inputs, any
   other type is TEXT); form index or -1; name; value; checked; size; maxlength; rows/cols;
   options for SELECT (label, value, selected; `optgroup` flattened); disabled). A field sits
   in the text flow as a run with a new style bit `UI_MD_FIELD` (len 0, its field index in the
   run, like `link`). `form` elements nest in any block; fields outside a form get index -1
   and do nothing on submit; `<button>` text is its label; `<label>` is plain text.
2. `html_doc.c` builds them (`input`, `select`/`option`, `textarea`, `button`, `form`).
3. Layout: a field run becomes a box of fixed size in the line (text/password: `size` cells,
   default 20, capped to the width; textarea: `cols` x `rows`, default 40 x 4; select: the
   widest option + the arrow; check/radio: one cell box; buttons: label + padding; hidden:
   nothing). Line height grows to the tallest box on the line. New `ui_md_layout` array
   `fields` (`ui_md_fbox`: x, y, w, h, field) in document order, and the Tab order becomes
   links and fields merged in document order.
4. Host test additions in `test_ui_html_doc.c` and `test_ui_md_layout.c`: each control's
   field record, select with a default, radios sharing a name, fields outside a form, the box
   sizes, a line holding a field and text, the merged Tab order.

## 14.3g: form fields in the widget (M, Opus)
1. `ui_md.c` creates one child widget per visible field box (the controls listed in 1 of
   14.3f; UNSUPPORTED is a greyed button "(not supported)") at the box's page position minus
   the scroll, and moves them when the page scrolls or is laid out again (`ui__scroll_area`
   moves pixels; the children must be moved, then painted). Children of an earlier page are
   destroyed by `ui_md_set_html`/`ui_md_set_text`. Radios of one name in one form are
   exclusive. Values start from the HTML.
2. Focus: Tab and Shift+Tab walk links and fields in document order (a field takes the real
   focus; leaving the last item leaves the widget, as now). A field scrolled into view on focus.
3. Submit: a submit button, or Enter in a text/password field (the form's first submit button
   counts as pressed; no submit button: submit anyway), sends a new event `UI_FORM` (at the end
   of `ui.h`'s enum) with `const ui_md_submit *`: the form's action as written (empty: the
   page's own URL, the program decides), the method, and the encoded data
   (`application/x-www-form-urlencoded`: successful controls in document order, the pressed
   button's name=value, unchecked boxes left out, spaces as `+`). RESET restores the values.
   A multipart form sends nothing and the button shows "(not supported)".
4. API: `ui_md_submit` in `ui_md.h` (`action`, `method` "GET"/"POST", `data`, `data_len`).
5. Tests: `sdk/ui/test/test_ui_md.c` (fake backend): fields created at the right positions,
   moved by a scroll, Tab order with links, typing then submitting gives the expected encoded
   data (`a=1&b=x+y&c=%C3%A9`), radios, select, reset, Enter in a text field, a page replaced
   (old children gone, no leak). Board: `uitest` adds a form check. `uidemo` "HTML" page gets a
   form. COVERAGE "Checks by hand": the fields' look, scrolling with fields, typing.
6. Docs: `doc/developer/gui/ui-md.md` (forms, `UI_FORM`, `ui_md_submit`), `doc/developer/gui/ui.md` event list.

## Done
14.3g deletes this plan file and marks 14.3d-g done in `TASKS.md`.

## Open
- If moving child widgets while scrolling flickers or is slow on the board, 14.3g reports it
  and stops; the fallback (fields drawn by `ui_md` itself) is Andre's call.
