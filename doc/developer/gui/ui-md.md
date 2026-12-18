# ui_md.h

The Markdown view: a read-only, scrollable page made from Markdown text (the
GitHub dialect: headings, lists, task lists, quotes, code blocks, tables, links,
bold, italic and strikethrough). Images show as their alt text in brackets, raw
HTML as plain text. The viewer and the Help app use it.

It is compiled apart from the other widgets: build with `$(ACE_UI_MD)` (make) or
`${ACE_UI_MD}` (CMake), which bring md4c (the parser, unchanged) and the widget
library, so programs without a Markdown view do not carry md4c.

The look comes from the theme: the page is on the `FIELD` color with a sunken
bevel, links are `HIGHLIGHT` and underlined, code has a `FACE` background, H4 to
H6 and alt text are dim. The font is the widget's (`ui_widget_set_font`, the
built-in fonts only). Bold is drawn twice, one pixel apart; italic is drawn with
the top half of each glyph one pixel to the right.

**Keys** (with the focus). Up and Down scroll a line, PgUp, PgDn and Space a
page, Home and End go to the ends. The mouse wheel scrolls three lines, and the
scroll bar, shown only when the page is taller than the view, works as usual.
Tab moves a focus box to the next link (scrolling it into view), Shift+Tab to the
previous one; past the last link (or before the first) the focus leaves the
widget. Enter on a focused link follows it.

**Selection.** Dragging with the left button selects text across styles, wrapped
lines, blocks and table cells (in document order, so a table goes row by row). A
press on a link that moves 4 px or more selects instead of following the link; a
release without moving still follows it, and a still click elsewhere clears the
selection. A double click selects a word and the drag then extends by words;
Shift+click extends the selection from its anchor; dragging past the top or
bottom edge scrolls every 50 ms. Selected text is drawn in `UI_COLOR_HIGHLIGHT_TEXT`
on `UI_COLOR_HIGHLIGHT`. Ctrl+C or Ctrl+Insert copy, Ctrl+A selects all, and a
right click opens the built-in menu (Copy, Select All; Cut and Paste greyed); a
`UI_CONTEXT` callback replaces it. `ui_widget_edit` takes `UI_EDIT_COPY` (1; 0
with nothing selected; -1 with `errno` `EFBIG` when the text is over 65536
bytes, nothing is copied) and `UI_EDIT_SELECT_ALL` (1); Cut and Paste give 0.
The copy is the plain text as shown, not the Markdown source: a blank line
between blocks (a newline between tight list items and table rows), headings
without `#`, no `> ` for quotes, rules skipped, list markers `- `, `N. `,
`[ ] `/`[x] ` (only when the selection includes the item's start) indented two
spaces per extra level, hard breaks as newlines, table cells joined by tabs,
image text as `[alt]`. The selection survives scrolling, resizing and a font
change; `ui_md_set_text` clears it.

**Links.** The widget does no navigation. A click on a link (press and release on
the same link) or Enter on the focused one sends `UI_LINK`, with the target as
written in the text. `#anchor` links are sent too: the program decides whether to
jump in the page (`ui_md_scroll_to_anchor`), open a file or do nothing, and keeps
any Back history with `ui_md_scroll` and `ui_md_set_scroll`.

## Functions

```c fragment
ui_widget *ui_md_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
int ui_md_set_text(ui_widget *w, const char *md, size_t len);
int ui_md_heading_count(ui_widget *w);
int ui_md_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor);
int ui_md_scroll_to_anchor(ui_widget *w, const char *anchor);
int ui_md_scroll(ui_widget *w);
int ui_md_set_scroll(ui_widget *w, int y);
int ui_md_find(ui_widget *w, const char *what, unsigned flags);
```

- `ui_md_new` makes a view at `x`, `y` in `parent`, `w` x `h` pixels (0: a default
  size, 60 x 20 cells). `flags` must be 0 for now. `NULL` and `errno` on failure
  (logged).
- `ui_md_set_text` copies `md` (`len` bytes; it need not end in NUL), parses and
  lays it out, and scrolls to the top. 0, or -1 with `errno` (`ENOMEM`); the
  old page stays when it fails.
- `ui_md_heading_count` is the number of headings, the table of contents.
- `ui_md_heading` gives heading `i` (0 to count - 1; else -1 with `EINVAL`): its
  `level` (1 to 6), its plain `text` and its `anchor`, GitHub's slug
  (`hello-world`, and `intro-1` for a second "Intro"). Any out pointer may be
  `NULL`. The strings stay valid until the next `ui_md_set_text` or until the
  widget is destroyed.
- `ui_md_scroll_to_anchor` scrolls so the heading with that anchor is at the top
  (as far as the page allows). 0, or -1 with `ENOENT` when there is no such
  heading (nothing changes).
- `ui_md_scroll` is the scroll position in pixels (0: the top);
  `ui_md_set_scroll` sets it, clamped to the page.
- `ui_md_find` looks for `what` in the text as shown (the same text Copy gives)
  and selects the match. It starts after the selection (before it with
  `UI_FIND_UP`), or, with no selection, at the first character on the view's top
  line (the last on its bottom line with `UI_FIND_UP`). `flags` are the Find
  dialog's: `UI_FIND_CASE` (else ASCII letters fold; other letters never do),
  `UI_FIND_WORD` (no word character just before or after), `UI_FIND_UP`,
  `UI_FIND_WRAP` (go on once from the other end). A match may span styles and a
  soft line break (which counts as one space); it never spans a hard break, a
  block or a table cell. List markers, task boxes and the brackets around image
  alt text are not searched. Found: the match is selected, scrolled in when its
  line is not fully in view (about a third from the top), and 1 is returned. Not
  found, or no text yet: 0 and nothing changes. -1 with `EINVAL` for `what`
  `NULL` or empty, or unknown `flags`. The widget has no Find UI: pass the
  `ui_find_req` of `ui_find_dialog` straight through.

```c
ui_find_req req = { .flags = UI_FIND_WRAP };
if (ui_find_dialog_run(win, false, &req, NULL, NULL) == UI_ID_OK)
    if (ui_md_find(view, req.what, req.flags) == 0)
        ui_message_box_run(win, "Find", "Not found.", UI_MB_OK);
```

Every function takes a widget made by `ui_md_new`; any other widget gives -1
with `EINVAL`. When the widget is resized or its font changes, the page is laid
out again and the block that was at the top stays there.

## Events

| Event | When (`arg`) |
|---|---|
| `UI_LINK` | a link was followed (`const char *`, the target as written) |

## Example

```c
#include <stdio.h>
#include <string.h>
#include <ui.h>
#include <ui_md.h>

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const char *target = arg;
    if (target[0] == '#')
        ui_md_scroll_to_anchor(w, target + 1);
    else
        printf("link: %s\n", target);
}

int main(void)
{
    static const char page[] = "# Hello\n\nSome **bold** text and a "
        "[link](https://example.com).\n\n## Bottom\n\n[Up](#hello)\n";
    if (ui_init() < 0)
        return 1;
    ui_window *win = ui_window_new("Markdown", 300, 200, 0);
    ui_widget *md = ui_md_new(win, 10, 10, 280, 180, 0);
    if (win == NULL || md == NULL)
        return 1;
    ui_md_set_text(md, page, sizeof page - 1);
    ui_on(md, UI_LINK, on_link, NULL);
    int r = ui_run();
    ui_exit();
    return r < 0;
}
```
