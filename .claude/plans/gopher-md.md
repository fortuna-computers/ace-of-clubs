# 17.1b: Gopher pages as Markdown (smoke check, then the converter)

## Goal
The pure part of the GUI browser: turn a Gopher answer (menu or text) into Markdown that the Markdown view (`sdk/ui/ui_md.h`) shows with the right columns and links. It starts with a smoke check on the board, because the whole display rests on non-breaking spaces keeping columns in `ui_md`.

Needs 17.1a (`sdk/gopher/`).

## Decisions
- `.claude/modules/apps/gopher.md`, entry "Gopher GUI (17.1)", items "Pages through `ui_md`" and Latin-1.
- Files: `programs/wm/gopherwin/gopher_md.[ch]` (pure) and `programs/wm/gopherwin/test/test_gopher_md.c`. The program itself is 17.1d; this task only adds the folder with the converter and its test (no `rom.cmake` entry yet).
- API (exact):
  ```c
  // gopherwin: a Gopher page as Markdown for the Markdown view. Pure.
  // raw as UTF-8: a malloc'd copy with every byte >= 0x80 read as Latin-1
  // when raw is not valid UTF-8 (*out_len set); NULL and errno 0 when raw is
  // valid UTF-8 already (use raw as is); NULL and ENOMEM.
  char *gmd_utf8(const char *raw, size_t len, size_t *out_len);
  // A parsed menu (GOPHER_PARSE_MENU) / text (GOPHER_PARSE_TEXT) as Markdown:
  // malloc'd, NUL-terminated, *len set. NULL and ENOMEM.
  char *gmd_menu(const gopher_page_t *p, size_t *len);
  char *gmd_text(const gopher_page_t *p, size_t *len);
  ```
- Menu layout, one line of Markdown per menu line, all in one paragraph, every line but the last ending in a backslash hard break (`\` then `\n`):
  - a selectable item (`gopher_selectable`): its label from `gopher_type_label` (`[DIR]`, `[TXT]`, ... `[ x ]`), escaped, a space, then `[DISPLAY](<URL>)` with URL from `gopher_line_url` + `gopher_url_format`. `h` items with a `URL:` selector keep their gopher URL as the target (the app decides, 17.1e).
  - an info line (`i`): six U+00A0 (the label's width plus the space), then the text.
  - any other line (error `3`, CSO `2`, unknown types, not selectable): label, space, text, no link.
- Text inside a line: every ASCII punctuation character is backslash-escaped (CommonMark allows it for all of them), so nothing turns into a heading, list, quote, fence, emphasis, link or setext rule, even mid-paragraph. A space at the start of a line or after another space becomes U+00A0; a single space between words stays a space (so long lines still wrap at words). An empty info line is one U+00A0.
- Link destinations go between `<` and `>`, so `gopher_url_format` must percent-encode `<` and `>`. Today its `put_encoded` (`programs/sh/gopher/gopher_url.c:116`, in `sdk/gopher/` after 17.1a) encodes only bytes `<= ' '`, 0x7f and `%`: add `<` and `>` there, with a check in `sdk/gopher/test/test_gopher_lib.c` (the parser already decodes any `%XX`). Also check whether `ui_md` hands link targets over with backslash escapes still in them (`sdk/ui/md/md_doc.c`, "targets as written"): the destination holds no backslashes after this, so either way works, but say which in the test's comment.
- Text pages: the parsed lines (tabs already expanded to 8 columns, dot-stuffing undone, control bytes dropped by `GOPHER_PARSE_TEXT`, `sdk/gopher/gopher_menu.c` `put_clean`) inside one fenced code block whose fence is one backtick longer than the longest backtick run in the text (at least three). Code blocks keep spaces and wrap at the view's width (`sdk/ui/md/md_layout.c`, `code_block`).
- A truncated page (`p->truncated`) gets a last paragraph `*(cut at 1 MB)*`; a menu or text with no lines gives `*(empty page)*`.
- Latin-1 is decided per page: `gmd_utf8` runs on the raw answer before `gopher_page_parse`.

## Steps
1. **Smoke check, then stop.** On the board with the WM: write a `.md` file with two lines of ASCII art (columns that only line up if runs of spaces survive), using U+00A0 for the runs, in a paragraph with backslash hard breaks; one line of escaped punctuation (`\#`, `\-`, `\*`, `\[`); one Latin-1-converted line (`café`). Open it with `mdview`, take `kernel/tools/screenshot.py smoke.png`, and look: do the columns line up, is U+00A0 drawn as a blank (not a missing-glyph box), do the escapes show as plain characters? Report to Andre with the screenshot and wait. If U+00A0 fails, the fallback in the decision is info lines as inline code spans (spaces kept, `sdk/ui/md/md_layout.c:253`); Andre picks.
2. `gopher_md.[ch]` as above.
3. Host test `test_gopher_md.c`, entry in `test/host.mk` (`-I ../programs/wm/gopherwin -I ../sdk/gopher`, sources `gopher_md.c` + `sdk/gopher/gopher_menu.c gopher_url.c`). It also runs the output through md4c's model (`sdk/ui/md/md_doc.c`, `ui__md_parse`, as `sdk/ui/test/test_ui_md_doc.c` does) to check the result, not just the bytes.

## Tests (host)
- A menu of `[DIR]`, `[TXT]`, search, binary, `h`, telnet items: one link each, target = the item's URL, label text before it; link count = selectable count.
- Info lines: ASCII art with runs of spaces keeps every character (U+00A0 for runs, single spaces kept); leading spaces kept; an empty info line keeps the line count.
- Display text with `# - + 1. > * _ [ ] ( ) ` ` ! < | ~ \` at the start and in the middle: md4c's model has one paragraph, no headings, lists, quotes, code or emphasis, and the plain text equals the original (spaces aside).
- A line `---` or `===` after another line: still one paragraph (no setext heading).
- A selector with space, `<`, `>`, `(`, `)`: the link target round-trips through `gopher_url_parse`.
- Error line (type 3), unknown type `Z`, CSO: label and text, no link.
- Text page containing ```` ``` ```` and ```` ```` ````: the fence is longer; the code block's text equals the input.
- Empty menu, empty text, truncated page: the notes above.
- `gmd_utf8`: valid UTF-8 (ASCII, `café` as UTF-8) gives NULL/errno 0; `caf\xe9` gives `café`; a lone `\xc3` at the end is not valid, so Latin-1 (`Ã`).

## Docs
None for users yet (the program comes in 17.1d). Add `gopher_md.[ch]` and its test to the Code map in `.claude/modules/apps/gopher.md`.

## Open
- If the smoke check picks the fallback, record which in the decision entry ("Pages through `ui_md`").
