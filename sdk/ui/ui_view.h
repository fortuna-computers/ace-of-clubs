// The Markdown view (task 9.2.18c): a read-only, scrollable page made from
// Markdown text (GitHub dialect: headings, lists, task lists, quotes, code,
// tables, links, bold, italic, strikethrough, images; raw HTML as text). For
// the viewer and the Help app.
//
// Compiled apart from the ui_*.c files (ACE_UI_VIEW in the SDK's recipes:
// these sources, md4c and the widget library), so programs without a
// Markdown view don't carry md4c.
//
// Keys, with the focus: Up/Down scroll a line, PgUp/PgDn/Space a page,
// Home/End the ends. The mouse wheel and the scrollbar (shown only when the
// page is taller than the view) scroll too. Tab moves a focus box to the next
// link, Shift+Tab to the previous; past the last (or before the first) the
// focus leaves the widget. A click (left or middle button) on a link, or Enter on the
// focused link, sends UI_LINK (a ui_view_link).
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
// ui_view_set_markdown clears the selection.
//
// Form fields (HTML pages, 17.3f): each laid-out field is a real widget in the page (text
// and password fields, text areas, check boxes, radios, drop-downs, buttons; a file
// input is a disabled "(not supported)" button). Tab and Shift+Tab walk links and
// fields in document order; Enter in a text field or a submit button sends UI_FORM
// (ui_view_submit). Reset restores the values from the HTML. Fields outside a form do
// nothing on submit, and a multipart form sends nothing (it logs an error). Like links
// and images, the widget does no I/O: the program sends the form.
//
// The widget does no navigation: every link is sent, "#anchor" ones too. The
// program decides (ui_view_scroll_to_anchor, open a file, nothing) and keeps
// any Back history, with ui_view_scroll and ui_view_set_scroll.
//
// Images (17.6c): the widget does no I/O for them either. An image shows as
// "[alt]" (dim; "[]" with no alt) until the program gives its picture. When
// an image first comes within one view height of the visible part, the
// widget sends UI_IMAGE once (per image and page); the program answers, in
// the callback or later (after a fetch), with ui_view_set_image (an FVB file,
// e.g. from <image.h>'s img_convert with the request's max_w x max_h) or
// ui_view_image_failed. Images with the same src on a page are asked once (the
// first one's index; answering another's is EINVAL) and share one card slot and
// one budget charge. A picture no taller than a line of text sits in the text,
// like a character (it wraps like a word); a taller one is a box of its own
// lines at the left of its block's text; either at its own size. Inside a link it is clickable and takes the
// Tab focus. A narrower view clips it (nothing is asked again). The pictures
// of one view take at most 192 KB of card memory (w*h/2 bytes each); past
// that, or when the card has no room, the image stays "[alt]". Images in
// table cells always show "[alt]" and are never asked for. The widget keeps
// a copy of each FVB and uploads it again when the card forgets its images
// (UI_LOST); ui_view_set_markdown and the widget's destruction free them.
#pragma once

#include "ui.h"
#include "ui_theme.h"

// The arg of UI_LINK: the link followed. target is as written in the document, mods the UI_MOD_*
// held at the click (at the release) or at the Enter, button the mouse button of the click
// (UI_BUTTON_LEFT or UI_BUTTON_MIDDLE; UI_BUTTON_LEFT, 0, for Enter). Valid during the callback only.
typedef struct {
    const char *target;
    unsigned mods;
    int button;
} ui_view_link;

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
} ui_view_submit;

// A view at x, y in parent, w x h px (0: a default size). flags: none yet (0).
// NULL and errno on failure (logged). The font is the widget's
// (ui_widget_set_font, built-in fonts only); bold and italic are drawn by
// overstriking and slanting it.
ui_widget *ui_view_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);

// Draws the view with a text theme (ui_theme.h): its background, text, link, heading, dim, code
// background and selection colors, its font, the margin around the page and the extra spacing
// between lines. Bold and italic text is drawn plain in the theme's bold/italic color when it
// has one. The widget copies the theme; a font that fails to load falls back to font 0 (logged).
// NULL: back to the ui_color roles and the default margin. The page is laid out again. 0, or -1
// and errno EINVAL (not a ui_view).
int ui_view_set_theme(ui_widget *w, const ui_text_theme *t);

// Says whether the program follows a link (target as written). See ui_view_set_link_check.
typedef bool (*ui_view_link_check)(const char *target, void *user);
// The view asks active() once per link of each page it shows (on the UI thread, before the
// page is first drawn; for ui_view_set_* and ui_view_load_* pages alike) and draws the links
// it answers false for in the theme's link_off color (UI_COLOR_TEXT_DISABLED without a theme).
// They stay underlined, Tab stops, and still send UI_LINK. Setting it asks again for the shown
// page and redraws; NULL: every link is active (the default). 0, or -1 and EINVAL (not a ui_view).
int ui_view_set_link_check(ui_widget *w, ui_view_link_check active, void *user);

// Copies md (len bytes, need not end in NUL), parses and lays it out, and
// scrolls to the top. 0, or -1 and errno (ENOMEM; the old page stays).
int ui_view_set_markdown(ui_widget *w, const char *md, size_t len);

// Shows an HTML page (17.3): the same view, selection, find, copy, links and images
// as Markdown. html is len bytes, need not end in NUL. charset: "utf-8", "us-ascii",
// "iso-8859-1" or "windows-1252" (any case); NULL: a <meta> charset in the first
// 1024 bytes, else UTF-8; one that cannot be decoded reads as UTF-8
// (ui_view_charset_known says so). Headings, lists, definition lists, quotes, <pre>,
// links, images (UI_IMAGE as for Markdown, src as written), alignment (align=,
// <center>, text-align), tables (as grids or as plain blocks), anchors (any id,
// <a name>); `display:none`, `hidden`, <template>, <script> and <style> are dropped,
// <iframe>/<embed>/<object> become a "[frame]" link. 0, or -1 and errno (EINVAL,
// ENOMEM; the old page stays). Clears the selection.
int ui_view_set_html(ui_widget *w, const char *html, size_t len, const char *charset);

// The same two, made away from the UI thread (18.16.5a): for a page that may be big, since
// parsing and laying out 500 KB takes seconds on the board and the window manager takes a
// program that does not answer for 2 s as hung. They copy the text and return at once, 0 or -1
// and errno (EINVAL, ENOMEM, EAGAIN: no thread); the page appears later, from the main loop,
// and then the view sends UI_LOADED (arg: int *, 0 or the errno of the failure; the old page
// stays on an error). Until then the old page is shown and the title, headings, anchors and
// links are the old page's: read them in UI_LOADED. Asking again, or ui_view_set_*, before
// the answer drops the earlier page (no UI_LOADED for it); destroying the view drops it too.
// The program must run the main loop (ui_run or ui_dispatch).
int ui_view_load_markdown(ui_widget *w, const char *md, size_t len);
int ui_view_load_html(ui_widget *w, const char *html, size_t len, const char *charset);

// The page's <title> ("" without one, and for Markdown); valid until the next page is set.
const char *ui_view_title(ui_widget *w);

// False when the last HTML page named a charset that could not be decoded.
bool ui_view_charset_known(ui_widget *w);

// The table of contents: the headings in document order. i from 0 to
// ui_view_heading_count - 1 (else -1, EINVAL). level is 1-6, anchor is GitHub's
// slug ("hello-world", "intro-1"). Any out pointer may be NULL. The strings
// stay valid until the next ui_view_set_markdown or the widget's destruction.
int ui_view_heading_count(ui_widget *w);
int ui_view_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor);

// Scroll so the heading with this anchor is at the top (or as far as the page
// allows). 0, or -1 and ENOENT (nothing changes).
int ui_view_scroll_to_anchor(ui_widget *w, const char *anchor);

// The scroll position in pixels (0: the top); set clamps it to the page.
int ui_view_scroll(ui_widget *w);
int ui_view_set_scroll(ui_widget *w, int y);

// UI_IMAGE's argument, valid during the callback only.
typedef struct {
    int index;          // the request's id: echo it in the answer (opaque, unique across pages)
    const char *src;    // as written ("pic.png", "gopher://...", "../img/a.gif")
    const char *alt;    // "" when none
    int max_w, max_h;   // the box it may take, in px: the view's text width, 480
} ui_view_image_req;

// The answer to a UI_IMAGE, during the callback or later. fvb: an FVB file
// (n bytes, copied). 0, or -1 and errno: EINVAL (bad index, not an FVB,
// index already answered), ENOSPC (over the view's budget, or the card has
// no room: the image stays "[alt]"). Ignored (0) when the page changed
// since the request: index answers are per ui_view_set_markdown.
int ui_view_set_image(ui_widget *w, int index, const void *fvb, size_t n);

// Like ui_view_set_image, but data is the encoded picture (any format img_convert reads, n bytes,
// copied). The view converts it on its worker thread, so the window keeps answering (a picture
// takes 0.5 s or more on the board), to the box of the request (max_w x max_h), the FIELD
// color as background and Floyd-Steinberg, then shows it or, if it cannot be decoded, logs one
// line to stderr and leaves "[alt]". 0, or -1 and errno: EINVAL (bad index, no data, index
// already answered or being converted), ENOMEM, EAGAIN (no worker). Ignored (0) when the page
// changed since the request. After a 0 return the view sends UI_IMAGE_DONE (ui_view_image_done)
// when the picture is shown or failed, but not when the page changed in between. Link <image.h>'s library through the view (ACE_UI_VIEW).
int ui_view_set_image_data(ui_widget *w, int index, const void *data, size_t n);

// UI_IMAGE_DONE's argument, valid during the callback only.
typedef struct {
    int index;          // the UI_IMAGE request answered with ui_view_set_image_data
    const void *fvb;    // the converted picture (n bytes) when shown (err 0); NULL otherwise
    size_t n;
    int w, h;           // its size in px (0 when not shown)
    int err;            // 0: shown; else why not (the img_convert errno, ENOSPC, ...)
} ui_view_image_done;

// No image for index: "[alt]" stays. 0 (also for a page changed since), or
// -1 and EINVAL (bad index, already answered).
int ui_view_image_failed(ui_widget *w, int index);

// Answer every UI_IMAGE of w from files: src relative to base_dir (an
// absolute src as is; a src with a scheme, "x://...", fails), read whole
// (at most 4 MB), converted with img_convert (Floyd-Steinberg, the view's
// background as bg, fitted to the request's box) and set at once; a file
// that can't be read or converted fails the image (one stderr line naming
// the file and the reason). base_dir is copied; call again when the page's
// folder changes. NULL turns it off. 0, or -1 and errno. It uses w's UI_IMAGE
// and UI_DESTROYED callbacks (a program using this sets no UI_IMAGE of its
// own). The program adds ACE_UI_VIEW (it carries the image decoders).
int ui_view_images_from_files(ui_widget *w, const char *base_dir);

// Look for what in the text as shown (the same text Copy gives), starting
// after the selection (before it with UI_FIND_UP), or at the top of the view
// with no selection. flags: UI_FIND_CASE, UI_FIND_WORD, UI_FIND_UP,
// UI_FIND_WRAP. Found: the match is selected and scrolled into view, 1.
// Not found: 0, nothing changes. -1 and errno (EINVAL: what empty or NULL,
// or other flags).
int ui_view_find(ui_widget *w, const char *what, unsigned flags);

// ---- Text theme dialog (task 18.7.1c; needs libuiview, its preview is a ui_view) ----
// The View > Theme... dialog of a program with a text view (ui_theme.h): the list of themes
// (built-in ones marked), a live preview of the selected one, Edit... (colors, font, margin,
// spacing, saved under a name), Save as... (a copy under a new name), Delete (your own themes
// only), OK and Cancel. Blocking (ui_dialog_run). The selected theme starts as the program's
// (ui_theme_for(prog, dflt)). With UI_ID_OK the pick is stored as <prog>.text_theme
// (ui_theme_set_for) and copied into *out (may be NULL); *out is untouched otherwise. The
// result, or -1 and errno (EINVAL: bad prog or dflt; ENOMEM).
int ui_theme_dialog_run(ui_window *owner, const char *prog, const char *dflt, ui_text_theme *out);
