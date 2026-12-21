# ui_view.h

The document view: a read-only, scrollable page made from Markdown text (the
GitHub dialect: headings, lists, task lists, quotes, code blocks, tables, links,
bold, italic and strikethrough) or from an HTML page (see HTML below), with images,
which the program supplies (see Images below); raw HTML in Markdown shows as plain
text. The viewer and the Help app use it.

It is apart from the other widgets: use the [shared library](../shared-libraries.md)
`uiview` (`/sys/lib/libuiview.so.1`, with md4c; it needs `ui` and `image`;
`USES uiview`), or build it in with `$(ACE_UI_VIEW)` (make) or `${ACE_UI_VIEW}`
(CMake), which bring md4c (the parser, unchanged), the image library and the
widget library, so programs without a document view do not carry md4c.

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

**Code blocks.** A fenced code block never wraps: each line of the source is one
line on the page, tabs go to the next stop (every 4 cells) and long lines run
past the box. A block whose longest line is wider than its box gets a small
horizontal bar (8 px high, track and thumb, no arrows) at the bottom of the box;
blocks that fit have no bar and look as before. Drag the thumb, click the track
to page by the box's width (less one cell), or hold Shift and turn the wheel over
the block (8 cells a notch). The plain wheel, and Shift+wheel anywhere else,
scroll the page. Each block keeps its own offset through resizes (clamped when
the box grows) and font changes; `ui_view_set_markdown` resets them all. Selecting
inside a scrolled block picks the character under the pointer, and Copy takes
whole lines, hidden parts included. `ui_view_find` scrolls the block sideways to
show a match in its hidden part. A selection drag past the block's side does not
scroll it, and there are no keys for sideways scrolling.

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
change; `ui_view_set_markdown` clears it.

**Links.** The widget does no navigation. A click on a link (press and release on
the same link; the left or the middle button) or Enter on the focused one sends
`UI_LINK` with a `ui_view_link`: `target` as written in the text, `mods` (`UI_MOD_*`
held at the release or at the Enter; Enter also follows with Shift or Ctrl held) and
`button` (`UI_BUTTON_LEFT` or `UI_BUTTON_MIDDLE`; left for Enter). It is valid during the
callback only. A middle press selects nothing. `#anchor` links are sent too: the program decides whether to
jump in the page (`ui_view_scroll_to_anchor`), open a file or do nothing, and keeps
any Back history with `ui_view_scroll` and `ui_view_set_scroll`.

**Images.** The widget does no I/O for images either. An image shows as its alt
text in dim brackets, `[alt]` (`[]` with no alt text), until the program gives
its picture. When an image first comes within one view height of the visible
part (after `ui_view_set_markdown`, a scroll or a resize), the widget sends
`UI_IMAGE` with a `ui_view_image_req`: the request's `index`, the `src` and `alt`
as written, and the box the picture may take, `max_w` x `max_h` (the view's text
width, and 480). It asks once per image and page; images with the same `src` on one page count as
one (the request carries the first one's `index`; `ui_view_set_image` or
`ui_view_image_failed` with another's fails with `EINVAL`), and the answer shows
in all of them with one card slot and one budget charge. The program answers, in the
callback or later (after a download, say), with `ui_view_set_image` (an FVB file;
`img_convert` of [`<image.h>`](../image.md) makes one from a PNG, JPEG, GIF or
BMP) or `ui_view_image_failed`. A picture no taller than a line of text sits in the
text like a character, centered on its line, and wraps like a word (it stays
with the letters touching it, and a link around it is clickable over its
cells); a taller one takes lines of its own at the left of its block's text.
Either shows at its own size. The page is laid out again and the view's top
stays where it was. A picture inside a link is clickable and takes the Tab
focus box like any link. A view narrowed later clips pictures at its right edge;
nothing is asked again. The pictures of one view take at most 192 KB of the
card's memory (`w * h / 2` bytes each); one past that, or one the card has no
room for, stays `[alt]` and its answer fails with `ENOSPC` (logged on stderr).
Images in table cells always show `[alt]` and are never asked for. The widget
keeps a copy of each FVB, uploads it again when the card forgets its images
(`UI_LOST`), and frees it, with its card slot, on `ui_view_set_markdown` and when the
widget is destroyed.

## HTML

`ui_view_set_html` puts an HTML page in the same model and layout as Markdown, so
selection, Find, copy, links and images work the same. There is no CSS and no
script. The parser is forgiving: a missing end tag is closed where the next
element needs it, an end tag with no open element is ignored, and the end of the
page closes everything.

- **Text**: whitespace collapses (except in `<pre>`); entities are decoded (the legacy names
  `&nbsp`, `&copy`, `&amp`... also without the `;`, as in browsers; in an attribute value not
  before a letter, digit or `=`, so `?a=1&copy=2` stays); `<br>`
  breaks the line. Charsets: UTF-8, US-ASCII, ISO-8859-1 and windows-1252.
- **Elements shown**: `p div section article header footer nav aside main figure
  figcaption address fieldset details summary center body html head menu dir
  legend noscript form`, `h1`-`h6` (bold, with the Markdown sizes), `ul ol li` (the
  `start` attribute of `ol`), `dl dt dd` (`dt` is bold, `dd` one list level in with
  no marker), `blockquote`, `pre` (a code block), `hr`, `a`, `b strong`, `i em cite
  var u`, `code tt kbd samp`, `s del strike`, `img`, `table`.
- **Links**: `a href`; its target is sent as `UI_LINK` as written (`ui_view_link.target`). `iframe`, `embed`
  and `object` become a `[frame]` link to `src` (`data` for `object`).
- **Images**: `img` is asked for like a Markdown image (`src` as written, `alt` as
  text); with no `alt` the file name stands in, and a 0 or 1 pixel image or a `data:`
  URI leaves just the alt text. Images in table cells show `[alt]` only.
- **Anchors**: every element's `id` and every `<a name>` is an anchor for
  `ui_view_scroll_to_anchor`.
- **Alignment**: `align=` on `p div h1`-`h6`, `style="text-align:..."` and
  `<center>` align the blocks inside (left, center or right).
- **Dropped**: an element with `hidden` or `style="display:none"` (spaces and case
  ignored) and everything inside it, `<template>`, `<script>`, `<style>` and
  comments. `<noscript>` content shows.
- **Tables**: the whole table is read first, then shown one of two ways. A table
  that looks like layout is shown as plain blocks: each cell's content, in source order
  (row by row), as ordinary full-width blocks, with no grid; empty cells and rows make
  nothing. That is a table with one row or one column, or with a `table p div ul ol dl
  h1`-`h6 blockquote pre form` anywhere inside (a nested table always makes the outer one
  layout; each inner table is then judged on its own). Any other table is a grid: `colspan`
  makes a cell span columns (`rowspan` counts as 1), the first row is a header (bold)
  when all its cells are `<th>`, a `<br>` in a cell breaks its line, an image in a cell
  shows `[alt]`, and a `<caption>` becomes a centered paragraph above.

## Functions

```c fragment
ui_widget *ui_view_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
int ui_view_set_theme(ui_widget *w, const ui_text_theme *t);
typedef bool (*ui_view_link_check)(const char *target, void *user);
int ui_view_set_link_check(ui_widget *w, ui_view_link_check active, void *user);
int ui_view_set_markdown(ui_widget *w, const char *md, size_t len);
int ui_view_set_html(ui_widget *w, const char *html, size_t len, const char *charset);
int ui_view_load_markdown(ui_widget *w, const char *md, size_t len);
int ui_view_load_html(ui_widget *w, const char *html, size_t len, const char *charset);
const char *ui_view_title(ui_widget *w);
bool ui_view_charset_known(ui_widget *w);
int ui_view_heading_count(ui_widget *w);
int ui_view_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor);
int ui_view_scroll_to_anchor(ui_widget *w, const char *anchor);
int ui_view_scroll(ui_widget *w);
int ui_view_set_scroll(ui_widget *w, int y);
int ui_view_find(ui_widget *w, const char *what, unsigned flags);
int ui_view_set_image(ui_widget *w, int index, const void *fvb, size_t n);
int ui_view_set_image_data(ui_widget *w, int index, const void *data, size_t n);
int ui_view_image_failed(ui_widget *w, int index);
int ui_view_images_from_files(ui_widget *w, const char *base_dir);

typedef struct {
    int index;          // the request's id: echo it in the answer
    const char *src;    // as written ("pic.png", "gopher://...", "../img/a.gif")
    const char *alt;    // "" when none
    int max_w, max_h;   // the box it may take, in px
} ui_view_image_req;      // UI_IMAGE's arg, valid during the callback only

typedef struct {
    const char *target;   // as written in the document
    unsigned mods;        // UI_MOD_* held at the click or the Enter
    int button;           // UI_BUTTON_LEFT or UI_BUTTON_MIDDLE (left for Enter)
} ui_view_link;           // UI_LINK's arg, valid during the callback only
```

- `ui_view_new` makes a view at `x`, `y` in `parent`, `w` x `h` pixels (0: a default
  size, 60 x 20 cells). `flags` must be 0 (`EINVAL` otherwise). `NULL` and `errno` on failure
  (logged).
- `ui_view_set_theme` draws the view with a [text theme](ui-theme.md): `bg` behind the text, `fg`
  for plain text and code, `link` for links, `heading` for headings (H1 to H6), `dim` for alt
  text, `code_bg` behind code spans and blocks, `sel_bg` and `sel_fg` for the selection, and
  `dim` for rules, quote bars, table grids and task boxes. When `bold` (or `italic`) is a
  color, bold (italic) text is drawn plain in it instead of overstriking (slanting); headings
  and links keep their own colors. `font` is loaded with `ui_font_load` (a failure logs and
  uses font 0); `margin` is the space around the page, in pixels (the default look is 4);
  `spacing` adds that many pixels under every line of text. The widget copies the theme, lays
  the page out again and keeps the view at the same place. `NULL` goes back to the system
  colors and the default margin (the font stays). 0, or -1 with `EINVAL` (not a view). Form
  fields keep the system colors.
- `ui_view_set_link_check` tells the view which links the program follows: the view calls
  `active(target, user)` once for each link of every page it shows (the target as written, on
  the UI thread, before the page is first drawn, for `ui_view_set_*` and `ui_view_load_*` pages
  alike). The links it answers `false` for are drawn in the theme's `link_off` color (the system's
  disabled-text color without a theme); only the color changes: they stay underlined, Tab stops,
  and a click still sends `UI_LINK`. Setting it asks again about the shown page and redraws it;
  `NULL` makes every link active (the default). 0, or -1 with `EINVAL` (not a view). Without
  memory for the marks every link is drawn as active (logged).
- `ui_view_set_markdown` copies `md` (`len` bytes; it need not end in NUL), parses and
  lays it out, and scrolls to the top. 0, or -1 with `errno` (`ENOMEM`); the
  old page stays when it fails.
- `ui_view_set_html` does the same for an HTML page (see HTML below). `charset` is
  `"utf-8"`, `"us-ascii"`, `"iso-8859-1"` or `"windows-1252"` (any case); `NULL`
  reads a `<meta>` charset in the first 1024 bytes, else UTF-8; a name it cannot
  decode reads as UTF-8. 0, or -1 with `errno` (`EINVAL`, `ENOMEM`); the old page
  stays when it fails.
- `ui_view_load_markdown` and `ui_view_load_html` do the same on a worker thread, for
  a page that may be big: parsing and laying out 500 KB takes about 2.4 s on the
  board, and the window manager takes a program that does not answer for 2 s as
  hung. The call copies the text and returns at once (0, or -1 with `errno`:
  `EINVAL`, `ENOMEM`, `EAGAIN` when the thread cannot start); the page appears
  later, from the main loop (`ui_run` or `ui_dispatch`), and the view sends
  `UI_LOADED`. Until then the old page stays shown, and the title, headings,
  anchors and links are the old page's: read them in `UI_LOADED`. Asking again, or
  calling `ui_view_set_*`, before the answer drops the earlier page (no event for
  it); so does destroying the view. While a page is made, the old page, the copy of
  the text and the new page are in memory together: a page near the process's memory
  limit still needs `ui_view_set_html`.
- A page of 32 KB of text or more is also laid out again on the worker thread when
  a picture arrives (`ui_view_set_image`), the view is resized, or its font or
  theme changes. Until the new layout arrives (a few hundred ms for the biggest
  pages) the view shows the old one, clipped to the new size; the scroll position
  is kept by text offset, and a burst of requests ends with one layout for the
  last state. No event is sent. Smaller pages are laid out at once, in the call.
- `ui_view_title` is the page's `<title>` with its whitespace collapsed; `""`
  without one and for Markdown. Valid until the next page. `ui_view_charset_known`
  is false when the last HTML page named a charset that could not be decoded.
- `ui_view_heading_count` is the number of headings, the table of contents.
- `ui_view_heading` gives heading `i` (0 to count - 1; else -1 with `EINVAL`): its
  `level` (1 to 6), its plain `text` and its `anchor`, GitHub's slug
  (`hello-world`, and `intro-1` for a second "Intro"; in HTML the heading's `id`, or `""` without one). Any out pointer may be
  `NULL`. The strings stay valid until the next `ui_view_set_markdown` or until the
  widget is destroyed.
- `ui_view_scroll_to_anchor` scrolls so the line of that anchor is at the top (as
  far as the page allows): a Markdown heading's slug, or in HTML any element's `id`
  or an `<a name>`; the first one with that name wins. 0, or -1 with `ENOENT` when
  there is no such anchor (nothing changes).
- `ui_view_scroll` is the scroll position in pixels (0: the top);
  `ui_view_set_scroll` sets it, clamped to the page.
- `ui_view_find` looks for `what` in the text as shown (the same text Copy gives)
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
- `ui_view_set_image` answers the `UI_IMAGE` with this `index`, during the callback
  or later: `fvb` is an FVB file of `n` bytes ([formats](../formats.md)), copied.
  0, or -1 with `errno`: `EINVAL` (not an index of this page, not an FVB file,
  or an index already answered), `ENOSPC` (over the view's 192 KB, or the card
  has no room: the image stays `[alt]` for good), `ENOMEM`. An answer for an
  earlier page (`ui_view_set_markdown` was called since the request) is ignored and
  gives 0: indexes are opaque and never repeat across pages, so just echo them.
- `ui_view_set_image_data` answers the `UI_IMAGE` like `ui_view_set_image`, but `data` is
  the encoded picture (PNG, JPEG, GIF, FVB; `n` bytes, copied) and the view converts it on
  its worker thread: to the request's own `max_w` x `max_h`, the view's background and
  Floyd-Steinberg dithering. Prefer it to `img_convert` + `ui_view_set_image`: converting
  takes about 0.5 s a picture on the board, and on the UI thread the window stops answering
  meanwhile. 0, or -1 with `errno`: `EINVAL` (bad index, no data, an index already answered
  or being converted), `ENOMEM`, `EAGAIN` (no worker thread). A picture that cannot be
  decoded logs one line to stderr and leaves `[alt]`; the picture shows when the worker
  is done (the call itself returns at once). Ignored (0) when the page changed since the
  request. `ui_view_images_from_files` uses it.
  When the picture is shown or has failed, the view sends `UI_IMAGE_DONE` (not when the
  page changed in between). Its argument, valid during the callback only:

  ```c
  typedef struct {
      int index;          // the UI_IMAGE request answered with ui_view_set_image_data
      const void *fvb;    // the converted picture (n bytes) when shown (err 0); NULL otherwise
      size_t n;
      int w, h;           // its size in px (0 when not shown)
      int err;            // 0: shown; else why not (the img_convert errno, ENOSPC, ...)
  } ui_view_image_done;
  ```

  Use it to cache the converted `fvb` (copy it) or to count shown and failed pictures. A
  program that does not set the handler still gets `[alt]` and the view's stderr line.
- `ui_view_image_failed` says there is no picture for `index`: `[alt]` stays. 0
  (also for an earlier page's index), or -1 with `EINVAL` (not this page's, or
  already answered).
- `ui_view_images_from_files(w, base_dir)` answers every `UI_IMAGE` from files, for
  programs whose images are files (mdview, Help): `src` is relative to `base_dir`
  (an absolute `src` as is; one with a scheme, `http://...`, fails), the file is
  read whole (at most 4 MB) and converted with `img_convert` (Floyd-Steinberg, the
  view's background color, fitted to the request's box). A file that can't be
  read or converted fails the image, with one line on stderr naming file and
  reason. `base_dir` is copied; call it again when the page's folder changes,
  before `ui_view_set_markdown` (the requests go out during it). `NULL` turns it off.
  It takes the widget's `UI_IMAGE` and `UI_DESTROYED` callbacks. Use `uiview`
  (or `ACE_UI_VIEW`) as usual: it now carries the image decoders (about 40 KB of code more; `imgsmoke`, which is little else, is 41 KB).

```c
ui_find_req req = { .flags = UI_FIND_WRAP };
if (ui_find_dialog_run(win, false, &req, NULL, NULL) == UI_ID_OK)
    if (ui_view_find(view, req.what, req.flags) == 0)
        ui_message_box_run(win, "Find", "Not found.", UI_MB_OK);
```

### Forms

`input`, `select` (with `option` and `optgroup`, flattened), `textarea` and `button`
become real controls in the page: text and password fields (`size`, `maxlength`,
`value`), text areas (`rows`, `cols`), check boxes, radio buttons (one group per
`name` in a form), drop-downs, and buttons. A file input is a disabled
"(not supported)" button; `input type=image` is a submit button showing its `alt`; any
other `type` (email, number, date, ...) is a text field. `disabled` fields cannot be
used or reached with Tab; `hidden` inputs show nothing but are sent. A control sits in
the line like a word (never split by the wrapping; wider than the line, it is cut to it),
the line grows to the tallest control and the text on it is centered on it. A form
inside a table cell of a grid has its controls in the cell; a one-row table is plain
blocks (see Tables), so its controls are ordinary. A field in `<pre>` is not shown, but
is still sent.

Tab and Shift+Tab move over links and controls in document order; past the last (or
before the first) the focus leaves the widget. Enter in a text or password field, or a
click or Enter on a submit button, sends `UI_FORM` with a `ui_view_submit`; Enter in a
form with no submit button submits too. A reset button restores the form's values from
the HTML. Fields outside a `<form>` do nothing on submit. The widget does no I/O: like
`UI_LINK`, the program sends the form (and may replace the page from the callback).

```c
typedef struct {
    const char *action;     // as written; "" when the form has none (the page's own URL)
    const char *method;     // "GET" or "POST"
    const char *data;       // successful controls, application/x-www-form-urlencoded
    size_t data_len;
} ui_view_submit;           // valid during the callback only
```

`data` has `name=value` pairs joined by `&`, in document order: letters, digits and
`*-._` as they are, a space as `+`, a line break as `%0D%0A`, every other byte as `%XX`.
Left out: unchecked boxes and radios, disabled fields, fields with no `name`, buttons
other than the one pressed (its `name=value` is included), and the unselected options. A
form with `enctype="multipart/form-data"` sends nothing: its submit button is disabled
"(not supported)", and Enter logs an error. `maxlength` counts characters (the field
holds at most four bytes for each).

Every function takes a widget made by `ui_view_new`; any other widget gives -1
with `EINVAL`. When the widget is resized or its font changes, the page is laid
out again and the block that was at the top stays there.

## Events

| Event | When (`arg`) |
|---|---|
| `UI_LINK` | a link was followed (`const ui_view_link *`: `target` as written, `mods`, `button`; valid during the callback) |
| `UI_IMAGE` | an image is wanted (`const ui_view_image_req *`): answer with `ui_view_set_image` or `ui_view_image_failed` |
| `UI_IMAGE_DONE` | a picture given with `ui_view_set_image_data` is shown or failed (`const ui_view_image_done *`: `index`, `fvb`/`n`/`w`/`h` when shown, `err`); not sent for `ui_view_set_image` or `ui_view_image_failed` |
| `UI_LOADED` | a page asked with `ui_view_load_*` is shown, or failed (`int *`: 0 or the `errno`, such as `ENOMEM`; the old page stays on an error) |
| `UI_FORM` | an HTML form was submitted (`const ui_view_submit *`, valid during the callback): the program sends it |

## Example

```c
#include <stdio.h>
#include <string.h>
#include <ui.h>
#include <ui_view.h>

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const char *target = ((const ui_view_link *)arg)->target;
    if (target[0] == '#')
        ui_view_scroll_to_anchor(w, target + 1);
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
    ui_widget *md = ui_view_new(win, 10, 10, 280, 180, 0);
    if (win == NULL || md == NULL)
        return 1;
    ui_view_set_markdown(md, page, sizeof page - 1);
    ui_on(md, UI_LINK, on_link, NULL);
    int r = ui_run();
    ui_exit();
    return r < 0;
}
```

Images from files, answered in the callback (a program that fetches them
answers later, with the same `index`):

```c fragment
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    const ui_view_image_req *r = arg;
    void *data, *fvb;
    size_t n, fvb_n;
    if (read_file(r->src, &data, &n) < 0) {        // the program's own helper
        ui_view_image_failed(w, r->index);
        return;
    }
    if (img_convert(data, n, r->max_w, r->max_h, ui_color(UI_COLOR_FIELD), IMG_DITHER_FS,
                    &fvb, &fvb_n, NULL, NULL) == 0) {
        ui_view_set_image(w, r->index, fvb, fvb_n);
        free(fvb);
    } else {
        ui_view_image_failed(w, r->index);
    }
    free(data);
}

ui_on(md, UI_IMAGE, on_image, NULL);
```
