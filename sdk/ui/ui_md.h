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
// The widget does no navigation: every link is sent, "#anchor" ones too. The
// program decides (ui_md_scroll_to_anchor, open a file, nothing) and keeps
// any Back history, with ui_md_scroll and ui_md_set_scroll.
#pragma once

#include "ui.h"

// A view at x, y in parent, w x h px (0: a default size). flags: none yet (0).
// NULL and errno on failure (logged). The font is the widget's
// (ui_widget_set_font, built-in fonts only); bold and italic are drawn by
// overstriking and slanting it.
ui_widget *ui_md_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);

// Copies md (len bytes, need not end in NUL), parses and lays it out, and
// scrolls to the top. 0, or -1 and errno (ENOMEM; the old page stays).
int ui_md_set_text(ui_widget *w, const char *md, size_t len);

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

// Look for what in the text as shown (the same text Copy gives), starting
// after the selection (before it with UI_FIND_UP), or at the top of the view
// with no selection. flags: UI_FIND_CASE, UI_FIND_WORD, UI_FIND_UP,
// UI_FIND_WRAP. Found: the match is selected and scrolled into view, 1.
// Not found: 0, nothing changes. -1 and errno (EINVAL: what empty or NULL,
// or other flags).
int ui_md_find(ui_widget *w, const char *what, unsigned flags);
