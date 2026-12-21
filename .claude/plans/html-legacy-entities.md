# Plan 18.12.2: HTML entities without the semicolon (`&nbsp`)

## Goal
Pages such as http://textfiles.com write `&nbsp` with no `;`, and the web browser shows it as
written. Decode the HTML5 "legacy" named references without `;`, as browsers do.

## Decisions
document.md "Legacy entities without ';' (18.12.2)".

## Facts (checked)
- `sdk/ui/view/html_tok.c:108` `parse_ref`: a named reference needs `;` (`:125`). Numeric ones
  already accept a missing `;` (`:117`).
- Names known: `latin1_names` (U+00A0-U+00FF, `:32`) and `named` (`:49`).
- `ui__html_decode_entities` (`:134`) is used for text (`:184`) and attribute values (`:248`).
- Host test: `sdk/ui/test/test_ui_html_tok.c`.

## Steps
1. The legacy set (HTML5 spec, "named character references" without `;`): the 96 Latin-1 names
   plus `amp`, `lt`, `gt`, `quot`, `AMP`, `LT`, `GT`, `QUOT`, `COPY`, `REG`. Keep the set as
   data: a `legacy` flag (or a separate small list for the upper-case ones), not special cases
   in code. The upper-case forms are decoded only in the legacy form and with `;`. Add them to
   the table.
2. `parse_ref`: when the reference has no `;` after the name, try the longest legacy name that
   is a prefix of the letters that follow (`&notit;` -> `¬it;`, `&nbspx` -> NBSP + `x`). With
   `;`, behavior stays as it is now.
3. Attributes: give `ui__html_decode_entities` an `in_attr` flag (the two callers pass it). In
   an attribute, a legacy match without `;` that is followed by an alphanumeric or `=` is left
   as written, so `href="?a=1&copy=2"` stays intact (HTML5 spec rule).
4. Change the declaration in the internal header that declares `ui__html_decode_entities`
   (grep it). Find any other callers (`grep -rn ui__html_decode_entities sdk programs`).

## Tests
Host, `test_ui_html_tok.c`:
- Text: `a&nbspb` -> `a` NBSP `b`; `&amp` at the end of text -> `&`; `&copy2026` -> `©2026`;
  `&notit;` -> `¬it;`; `&nbsp;` unchanged behavior; `&hellip` (not legacy) stays as written;
  `&` alone and `&;` stay.
- Attribute: `?a=1&copy=2` stays; `?a=1&copy;=2` decodes; `x&amp y` -> `x& y`;
  `&ampx` in an attribute stays.
- Upper case: `&COPY` -> `©`; `&Copy` stays.
- Board: none needed (pure tokenizer). By hand: http://textfiles.com in `web` (Andre).

## Docs
`doc/developer/gui/ui-view.md` (or the page describing the HTML subset): entities without `;`
for the legacy names.
