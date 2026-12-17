// The Markdown view (task 9.2.18c): a read-only, scrollable page made from
// Markdown text (GitHub dialect: headings, lists, task lists, quotes, code,
// tables, links, bold, italic, strikethrough; images show as "[alt]", raw
// HTML as text). For the viewer and the Help app.
//
// Compiled apart from the ui_*.c files (ACE_UI_MD in the SDK's recipes:
// these sources, md4c and the widget library), so programs without a
// Markdown view don't carry md4c.
//
// Keys, with the focus: Up/Down scroll a line, PgUp/PgDn/Space a page,
// Home/End the ends. The mouse wheel and the scrollbar (shown only when the
// page is taller than the view) scroll too. Tab moves a focus box to the next
// link, Shift+Tab to the previous; past the last (or before the first) the
// focus leaves the widget. A click on a link, or Enter on the focused link,
// sends UI_LINK.
//
// Selection: dragging with the mouse selects text across styles, wrapped lines,
// blocks and table cells (a press on a link that moves 4 px or more selects
// instead of following it); a double click selects a word and the drag then
// extends by words; Shift+click extends the selection; dragging past the top or
// bottom edge scrolls. Ctrl+C or Ctrl+Insert copies, Ctrl+A selects all, and
// the right-click menu offers Copy and Select All (a UI_CONTEXT callback
// replaces it); ui_widget_edit takes UI_EDIT_COPY (1; 0 with nothing selected;
// -1 and errno EFBIG over 64 KB, nothing copied) and UI_EDIT_SELECT_ALL, and
// gives 0 for Cut and Paste. The copy is the text as shown, not the Markdown:
// a blank line between blocks, tabs between table cells, list markers kept.
// ui_md_set_text clears the selection.
//
// Form fields (HTML pages): each laid-out field is a real widget in the page (text
// and password fields, text areas, check boxes, radios, drop-downs, buttons; a file
// input is a disabled "(not supported)" button). Tab and Shift+Tab walk links and
// fields in document order; Enter in a text field or a submit button sends UI_FORM
// (below). Reset restores the values from the HTML. Fields outside a form do
// nothing on submit, and a multipart form sends nothing.
//
// The widget does no navigation: every link is sent, "#anchor" ones too. The
// program decides (ui_md_scroll_to_anchor, open a file, nothing) and keeps
// any Back history, with ui_md_scroll and ui_md_set_scroll.
#pragma once

#include "ui.h"

// The arg of UI_FORM: what a submitted form sends. action is the form's action as
// written ("" when it has none: the page's own URL, which the program knows), method
// "GET" or "POST", data the successful controls in document order as
// application/x-www-form-urlencoded (a pressed submit button's name=value included,
// unchecked boxes left out). Valid during the callback only.
typedef struct {
    const char *action;
    const char *method;
    const char *data;
    size_t data_len;
} ui_md_submit;

// A view at x, y in parent, w x h px (0: a default size). flags: none yet (0).
// NULL and errno on failure (logged). The font is the widget's
// (ui_widget_set_font, built-in fonts only); bold and italic are drawn by
// overstriking and slanting it.
ui_widget *ui_md_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);

// Copies md (len bytes, need not end in NUL), parses and lays it out, and
// scrolls to the top. 0, or -1 and errno (ENOMEM; the old page stays).
int ui_md_set_text(ui_widget *w, const char *md, size_t len);

// Like ui_md_set_text, for an HTML page (headings, paragraphs, lists, tables,
// links, images as their alt text, ...; the elements are in
// doc/developer/gui/ui-md.md). charset is "utf-8", "iso-8859-1" or
// "windows-1252"; NULL reads a <meta> in the first 1024 bytes, else UTF-8. An
// unknown charset is read as UTF-8 (ui_md_charset_known says so). Headings'
// anchors are their `id`, else GitHub's slug. 0, or -1 and errno (EINVAL,
// ENOMEM; the old page stays).
int ui_md_set_html(ui_widget *w, const char *html, size_t len, const char *charset);

// The <title> of the last ui_md_set_html page ("" without one, or for a
// Markdown page), valid until the next set. ui_md_charset_known: false when
// the last HTML page's charset could not be decoded (true for Markdown).
const char *ui_md_title(ui_widget *w);
bool ui_md_charset_known(ui_widget *w);

// The table of contents: the headings in document order. i from 0 to
// ui_md_heading_count - 1 (else -1, EINVAL). level is 1-6, anchor is GitHub's
// slug ("hello-world", "intro-1"). Any out pointer may be NULL. The strings
// stay valid until the next ui_md_set_text or the widget's destruction.
int ui_md_heading_count(ui_widget *w);
int ui_md_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor);

// Scroll so the heading with this anchor is at the top (or as far as the page
// allows). 0, or -1 and ENOENT (nothing changes).
int ui_md_scroll_to_anchor(ui_widget *w, const char *anchor);

// The scroll position in pixels (0: the top); set clamps it to the page.
int ui_md_scroll(ui_widget *w);
int ui_md_set_scroll(ui_widget *w, int y);
