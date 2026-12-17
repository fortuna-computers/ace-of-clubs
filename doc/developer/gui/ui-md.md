# ui_md.h

The Markdown view: a read-only, scrollable page made from Markdown text (the
GitHub dialect: headings, lists, task lists, quotes, code blocks, tables, links,
bold, italic and strikethrough), or from an HTML page (`ui_md_set_html`, see
[HTML](#html)). Images show as their alt text in brackets; in Markdown, raw HTML
is plain text. The viewer, the Help app and the web browser use it.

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
previous one; in an HTML page with [form fields](#forms) Tab and Shift+Tab walk the
links and the enabled fields in document order, a field taking the real keyboard focus;
past the last stop (or before the first) the focus leaves the widget. Enter on a focused link follows it.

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
int ui_md_set_html(ui_widget *w, const char *html, size_t len, const char *charset);
const char *ui_md_title(ui_widget *w);
bool ui_md_charset_known(ui_widget *w);
int ui_md_heading_count(ui_widget *w);
int ui_md_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor);
int ui_md_scroll_to_anchor(ui_widget *w, const char *anchor);
int ui_md_scroll(ui_widget *w);
int ui_md_set_scroll(ui_widget *w, int y);
```

- `ui_md_new` makes a view at `x`, `y` in `parent`, `w` x `h` pixels (0: a default
  size, 60 x 20 cells). `flags` must be 0 for now. `NULL` and `errno` on failure
  (logged).
- `ui_md_set_text` copies `md` (`len` bytes; it need not end in NUL), parses and
  lays it out, and scrolls to the top. 0, or -1 with `errno` (`ENOMEM`); the
  old page stays when it fails.
- `ui_md_set_html` does the same for an HTML page (see [HTML](#html)). `charset` is
  `"utf-8"`, `"iso-8859-1"` or `"windows-1252"` (any case; `"latin1"` and `"cp1252"`
  too); `NULL` reads a `<meta charset>` or `<meta http-equiv content="...charset=...">`
  in the first 1024 bytes, else UTF-8. A charset it cannot decode is read as
  UTF-8. 0, or -1 with `errno` (`EINVAL` for `NULL` with a length, `ENOMEM`); the
  old page stays when it fails.
- `ui_md_title` is the `<title>` of the last `ui_md_set_html` page, whitespace
  collapsed ("" without one, and for a Markdown page). It stays valid until the next
  `ui_md_set_text` or `ui_md_set_html`. `ui_md_charset_known` is false when the
  last HTML page's charset could not be decoded (true for Markdown).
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

Every function takes a widget made by `ui_md_new`; any other widget gives -1
with `EINVAL`. When the widget is resized or its font changes, the page is laid
out again and the block that was at the top stays there.

## HTML

`ui_md_set_html` fills the same page model Markdown does, so layout, scrolling, link
focus, selection and `UI_LINK` work the same. The parser is forgiving, with no
validation: a missing end tag, a stray end tag and a wrong nesting never fail.

| Element | Shown as |
|---|---|
| `h1`-`h6` | headings; the anchor is the `id` as given, else GitHub's slug |
| `p`, `div`, `section`, `article`, `header`, `footer`, `nav`, `aside`, `main`, `figure`, `address`, `center`, `details`, `form`, ... | a block break |
| `br` | a line break (in `pre`: a newline) |
| `hr` | a rule |
| `pre` | a code block; a newline right after `<pre>` is dropped |
| `blockquote` | a quote, nested quotes deeper |
| `ul`, `ol` (`start`), `li` | lists with bullets or numbers; a `<li>` closes the open one |
| `dl`, `dt`, `dd` | the term in bold, the description indented one list level |
| `table`, `tr`, `td`, `th` | a table; the first row is the header; `align` of the first row's cells sets the column |
| `a href` | a link (the target as written, spaces trimmed); `<a>` without `href` is plain text |
| `b`, `strong` / `i`, `em`, `cite`, `var` / `code`, `tt`, `kbd`, `samp` / `s`, `del`, `strike` | bold / italic / code / strikethrough |
| `img` | its `alt` as dim `[alt]`, a link to its `src` (no `alt`: the file's name; a `data:` source has no link; an image 0 or 1 px wide or high with no `alt` is dropped) |
| `iframe src` | the link `[frame]` |
| `title` | not in the page: `ui_md_title` |
| `script`, `style` | dropped |
| `form`, `input`, `select`, `textarea`, `button` | form fields (see below) |
| `noscript`, `head` and any other element | their text is shown, the tag ignored |

Details: whitespace collapses outside `pre`, and a no-break space is a plain space;
CSS, scripts and frames' contents are not rendered. Form fields are laid out as a
box in the line (the line grows to it; `select` options and a `textarea`'s and
`button`'s content are not page text) and shown as widgets, see [Forms](#forms).
Inside a table cell a block element only
breaks the line (list items there start with `•` or `N.`); a table inside a cell
is flattened to its text; text in a table outside any cell is dropped; a table
with no cells shows nothing. A `<li>` outside a list is a paragraph. Character
references (`&amp;`, `&#8364;`, `&eacute;`, ...) are decoded. At most 32 767 links
are kept; the rest of the text is shown plain.

## Forms

Each field of an HTML page that has a box in the text is a real widget inside the
view, at its place in the page; it scrolls with the page and is clipped to the view.
A field in `pre`, or in a table outside a cell, has no box and no widget (it still
counts as written when the form is submitted). The widgets are made again by every
`ui_md_set_html` or `ui_md_set_text`; the old ones are destroyed.

| HTML | Widget |
|---|---|
| `input` text (and any unknown `type`), `size`, `maxlength`, `value` | text field (`maxlength` is in characters, counted as 4 bytes each at most) |
| `input type=password` | text field showing `*` |
| `textarea` (`rows`, `cols`) | text area; Tab types a tab, Ctrl+Tab moves the focus |
| `input type=checkbox` | check box (`checked`); `value` is sent, default `on` |
| `input type=radio` | radio; the radios of one `name` in one `form` (or outside any form) are one group, a radio with no name is alone; the last `checked` one wins |
| `select` with `option` (`selected`, `value`; `optgroup` flattened) | drop-down; the last `selected` option, else the first, is chosen |
| `input type=submit`, `button` | push button; with `name` and `value` they are sent when pressed |
| `input type=reset` | push button; restores the form's fields to the HTML's values |
| `input type=button` | push button that does nothing |
| `input type=file` | a disabled button "(not supported)" |
| `input type=hidden` | no widget; sent with its `value` |
| `disabled` | the widget is disabled and the field is not sent |

**Submit.** A submit button, or Enter in a text or password field, sends `UI_FORM`
with a `const ui_md_submit *`. Enter counts the form's first enabled submit button as
pressed (a form with none submits anyway). A field outside a form, and a form with
`enctype="multipart/form-data"`, send nothing: the multipart form's submit buttons
show "(not supported)" disabled, and Enter logs an error.

```c fragment
typedef struct {
    const char *action;   // as written; "" when the form has none: the page's own URL
    const char *method;   // "GET" or "POST"
    const char *data;     // application/x-www-form-urlencoded
    size_t data_len;
} ui_md_submit;
```

`data` holds `name=value` pairs joined by `&`, for the controls that are
successful, in document order: text, password, hidden and text area values (a line
break as `%0D%0A`), checked boxes and radios, the selected option's value, and the
pressed submit button. Names and values keep letters, digits and `*-._`, a space
becomes `+` and every other byte `%XX`. The strings are valid during the callback only.
The widget does not send anything: the program resolves `action` against the page's
URL (`url_resolve` in `http/url.h`), appends `data` to it for GET, or sends it as the
body for POST. A callback may load the next page into the same view
(`ui_md_set_html`).

## Events

| Event | When (`arg`) |
|---|---|
| `UI_LINK` | a link was followed (`const char *`, the target as written) |
| `UI_FORM` | a form was submitted (`const ui_md_submit *`, see [Forms](#forms)) |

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
