// The Markdown view's private declarations (ui_view.h, 9.2.18c, is the interface).
// Each file in sdk/ui/view/ has one job:
// - view_markdown.c: the document model: md4c's callbacks turned into blocks, styled
//   text runs, link targets and headings with their anchors (pure, no drawing).
// - view_html.c: the same model built from HTML (17.3d), through html_tok.
// - view_layout.c: the layout: a document and a width turned into positioned
//   text fragments, decorations and link boxes (pure, no drawing).
// - html_tok.{c,h}: the HTML tokenizer (17.3c), streaming, private to view_html.c.
// - view_select.c: the selection model: a point to a document offset, words,
//   the selected part of a fragment, the plain text of a selection (pure).
// ui_view.c is the widget (9.2.18c).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Run style bits.
enum {
    UI_VIEW_BOLD = 1, UI_VIEW_ITALIC = 2, UI_VIEW_CODE = 4, UI_VIEW_STRIKE = 8,
    UI_VIEW_LINK = 16,    // run.link is the target's index in doc.links
    UI_VIEW_ALT = 32,     // image alt text (drawn "[alt]", dim)
    UI_VIEW_BREAK = 64,   // a hard line break before this run's text
    UI_VIEW_DIM = 128,    // layout only (fragments): drawn dim (H4-H6, alt text)
    UI_VIEW_HEAD = 512,   // layout only (fragments): a heading's text (drawn in the theme's heading color)
    UI_VIEW_FIELD = 256,  // HTML form field (len 0): run.link is its index in doc.fields (17.3e)
};

// text[off .. off+len) of the document; link is -1 without UI_VIEW_LINK.
typedef struct { uint32_t off, len; uint16_t style; int16_t link; } ui_view_run;

enum { UI_VIEW_PARA, UI_VIEW_HEADING, UI_VIEW_CODEBLOCK, UI_VIEW_RULE, UI_VIEW_TABLE };
// UI_VIEW_INDENT (HTML's <dd>): the first block of a list level with no marker drawn.
enum { UI_VIEW_BULLET = 1, UI_VIEW_NUMBER, UI_VIEW_TASK, UI_VIEW_TASK_DONE, UI_VIEW_INDENT };

typedef struct {
    uint8_t kind;
    uint8_t level;      // heading 1-6
    uint8_t quote;      // block-quote depth (0: none; capped at 255)
    uint8_t list;       // list depth (0: not in a list; capped at 255)
    uint8_t marker;     // first block of a list item: UI_VIEW_BULLET.. ; else 0
    bool tight;         // innermost list is tight (no gap before the block)
    int number;         // UI_VIEW_NUMBER: the item's number (start + index)
    int first, count;   // runs [first, first+count); not used by a table (cells are)
    int table;          // UI_VIEW_TABLE: index into doc.tables
    uint8_t align;      // text alignment (17.3b): 0 left, 1 center, 2 right (HTML's align, <center>)
} ui_view_block;

// Cell (r, c) is at index r*cols + c; its runs are [cell_first, cell_first+cell_count).
// Row 0 is the header when head is set (bold). Short rows have empty cells, extra
// cells are dropped. span (17.3b) is the colspan: 1 normally; a cell covered by a
// span on its left has span 0 and no runs.
typedef struct {
    int rows, cols;
    bool head;
    uint8_t *align;     // cols entries: 0 left (and default), 1 center, 2 right
    uint8_t *span;      // rows * cols entries
    int *cell_first, *cell_count;
} ui_view_table;

// ---- HTML forms (view_html.c, 17.3e) ----
// A form field sits in the text flow as a run with UI_VIEW_FIELD (len 0); the field is
// doc.fields[run.link]. All strings are owned, never NULL.
enum {
    UI_VIEW_F_TEXT, UI_VIEW_F_PASSWORD, UI_VIEW_F_HIDDEN, UI_VIEW_F_CHECK, UI_VIEW_F_RADIO,
    UI_VIEW_F_SELECT, UI_VIEW_F_TEXTAREA, UI_VIEW_F_SUBMIT, UI_VIEW_F_RESET, UI_VIEW_F_BUTTON,
    UI_VIEW_F_UNSUPPORTED,  // file inputs
};
enum { UI_VIEW_GET, UI_VIEW_POST };

typedef struct { char *label, *value; bool selected; } ui_view_option;

typedef struct {
    uint8_t kind;
    bool checked, disabled;
    int form;           // index in doc.forms, or -1 (outside a form: does nothing on submit)
    char *name;
    char *value;        // text/password/hidden/textarea: the initial text; check/radio: the
                        // submitted value ("on" by default); buttons: the submitted value
    char *label;        // submit/reset/button: the text shown
    int size, maxlength, rows, cols;    // as written (0: not given)
    ui_view_option *options; int noptions;  // SELECT; optgroups flattened
} ui_view_field;

// action as written ("" when absent: the page's own URL). multipart: enctype is
// multipart/form-data, which the widget does not send.
typedef struct { char *action; uint8_t method; bool multipart; } ui_view_form;

// text: the heading's plain text; anchor: GitHub's slug ("hello-world", "intro-1").
typedef struct { int block; int level; char *text; char *anchor; } ui_view_head;

// A place a link's "#name" can scroll to (17.3b): the Markdown headings' slugs and,
// for HTML, any element's id and <a name>. In document order; the first match wins.
// off is a byte offset into text: the line holding it is the target (the block's
// top when no fragment holds it, for an empty block).
typedef struct { char *name; int block; uint32_t off; } ui_view_anchor;

// An image (17.6c): its alt text is runs [run_first, run_first+run_count) of
// block (none when the alt is empty: run_first is where it would start);
// link is the link around it, or -1. src as written, alt as plain text, owned.
// Images in table cells are not listed (they show "[alt]" only).
typedef struct { int block; uint32_t run_first, run_count; int link; char *src; char *alt; } ui_view_img;

typedef struct {
    char *text;                 // decoded text every run points into, NUL-terminated
    size_t text_len, text_cap;
    ui_view_run *runs;            int nruns, runs_cap;
    ui_view_block *blocks;        int nblocks, blocks_cap;
    ui_view_table *tables;        int ntables, tables_cap;
    char **links;               int nlinks, links_cap;   // targets as written, owned
    ui_view_head *headings;    int nheadings, headings_cap;
    ui_view_anchor *anchors;   int nanchors, anchors_cap;
    ui_view_img *imgs;         int nimgs, imgs_cap;     // in document order
    char *title;               // HTML's <title> (owned), or NULL
    ui_view_field *fields;     int nfields, fields_cap;
    ui_view_form *forms;       int nforms, forms_cap;
} ui_view_model;

// Parses src[0..len) (GitHub dialect, raw HTML shown as text) into d, which
// is overwritten. Returns 0, ENOMEM (and d is empty) or EINVAL (the same).
// A code block is one run with its lines joined by '\n' (no trailing one).
int ui__view_parse_markdown(ui_view_model *d, const char *src, size_t len);

// Parses an HTML page (17.3d, view_html.c) into d, which is overwritten. charset: see
// ui_view_set_html (NULL: sniff a <meta>). *known (may be NULL) is false when the
// charset could not be decoded (read as UTF-8). 0, ENOMEM or EINVAL (d is empty).
int ui__view_parse_html(ui_view_model *d, const char *html, size_t len, const char *charset, bool *known);

// Shared by the two parsers (view_markdown.c): grow an array to hold need entries of esz
// bytes (cap is in entries); make room for extra more bytes of text. 0 or ENOMEM.
int ui__view_grow(void **p, int *cap, int need, size_t esz);
int ui__view_text_reserve(ui_view_model *d, size_t extra);

// Adds an anchor (a copy of name) at the end of the list. 0 or ENOMEM.
int ui__view_add_anchor(ui_view_model *d, const char *name, int block, uint32_t off);

// Frees everything and zeroes d; safe to call twice.
void ui__view_free(ui_view_model *d);

// The allocator view_markdown.c uses; tests replace it to make allocations fail.
// Pages whose text is at least this many bytes are laid out again on the worker thread
// (18.16.5b); smaller ones in the caller, which is quicker than the hand-over. Tests set it.
extern size_t ui__view_async_min;

extern void *(*ui__view_realloc)(void *p, size_t n);

// ---- the layout (view_layout.c) ----

// One line's piece of one run, or of a generated text (gen: bullets, numbers,
// the brackets around alt text), which lives in the layout's gen buffer.
// style: the run's bits (never UI_VIEW_BREAK) plus UI_VIEW_BOLD for headings and
// table headers, UI_VIEW_DIM for H4-H6 and alt text.
// wide: the index into layout.wides of the scrolling code block the fragment is in, or -1.
typedef struct { int x, y; uint32_t off, len; uint16_t style; bool gen; int16_t link; int16_t wide; } ui_view_frag;

// Decorations, drawn before the fragments. BOX: a code block's or inline
// code's background; CHECK/CHECKED: a task item's box (drawn, not a glyph).
enum { UI_VIEW_D_RULE, UI_VIEW_D_BAR, UI_VIEW_D_BOX, UI_VIEW_D_GRID, UI_VIEW_D_CHECK, UI_VIEW_D_CHECKED };
typedef struct { uint8_t kind; int x, y, w, h; } ui_view_deco;

// A link's box on one line (a link wrapped over two lines has two), or a linked picture's box.
typedef struct { int x, y, w, h; int link; } ui_view_hit;

// A form field's box (17.3e): x, y, w, h in page pixels, field: index in doc.fields.
// A field cut off at a table's edge has w = h = 0. Fields come in document order. hits:
// how many hit boxes existed when its line began (the Tab order merge: the hits from this
// index on that are on its line and left of it come before it). Not a counter in every
// fragment: a 1 MB page has tens of thousands of them and the card's heap is tight.
typedef struct { int x, y, w, h; int field; int hits; } ui_view_fbox;

// One Tab stop: a link (idx: link index, at its first box) or a field (idx: field index).
typedef struct { bool field; int idx; } ui_view_tab;

// A code block whose longest line is wider than its box (16.49): it never wraps
// and has its own horizontal bar in a strip of HBAR_H px at the bottom of the
// box. x, y, w, h: the text area inside the box; content_w: the longest line's
// width in px; bar_y: the top of the bar strip (x to x + w, HBAR_H high). The box
// reaches CODE_PAD above y and ends under the strip. The block's fragments keep
// their unscrolled x (they run past the box); the widget adds the offset.
typedef struct { int block; int x, y, w, h; int content_w; int bar_y; } ui_view_wide;
enum { UI_VIEW_HBAR_H = 8, UI_VIEW_CODE_PAD = 4 };

// A picture's size, per doc image (17.6c): w or h 0 for none ("[alt]" shows).
typedef struct { int w, h; } ui_view_isize;

// A picture's box on the page: doc image img.
typedef struct { int x, y, w, h; int img; } ui_view_pic;

typedef struct {
    int width, height;                  // laid out for width; total height in px
    int cw, ch;                         // the font cell
    ui_view_frag *frags; int nfrags;      // in y order, then x
    ui_view_deco *decos; int ndecos;
    ui_view_hit *hits; int nhits;         // in document order: the Tab order of links
    ui_view_fbox *fboxes; int nfboxes;    // form fields, in document order
    ui_view_tab *tabs; int ntabs;         // links and fields merged in document order
    int *heading_y;                     // per doc heading: top y of its block
    int *block_y;                       // per doc block: its top y
    int *img_y;                         // per doc image: the top y of its box or "[alt]"; -1: none
    ui_view_pic *pics; int npics;         // in document order
    ui_view_wide *wides; int nwides;      // in document order
    char *gen; size_t gen_len, gen_cap; // generated texts
} ui_view_layout;

// Lays d out for width px with a cw x ch font cell into l (overwritten).
// isz (may be NULL: none) has d->nimgs picture sizes: an image with one is a
// w x h box on lines of its own at the left of its block's text, else "[alt]".
// has_glyph (may be NULL: no) says whether the font has a code point; list
// bullets fall back to ASCII without it. Returns 0, EINVAL (width or the cell
// not positive) or ENOMEM; on an error l is empty.
int ui__view_layout(ui_view_layout *l, const ui_view_model *d, const ui_view_isize *isz, int width,
                  int cw, int ch, bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx);

// The same with the page's padding (the margin around the text, 4 above) and the extra px
// added under every line (theme margin and spacing, 18.7.1b); both >= 0, else EINVAL.
int ui__view_layout_ex(ui_view_layout *l, const ui_view_model *d, const ui_view_isize *isz, int width,
                       int cw, int ch, int pad, int spacing,
                       bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx);

// What a page is laid out for (the widget's size, font cell and padding), so that the layout
// can run on another thread without the widget (18.16.5a). width is the text width without the
// scroll bar, width_bar with it, height the view's.
typedef struct {
    int width, width_bar, height, cw, ch, pad, spacing, font;
} ui_view_lay_params;

// Lays d out for p: without the bar first, and again with it if the page is taller than the
// view (narrower text is never shorter, so the bar stays). *bar says which one l holds.
// Pure, safe on any thread; 0 or the error of ui__view_layout_ex (l is empty then).
int ui__view_lay_out(const ui_view_lay_params *p, const ui_view_model *d, const ui_view_isize *isz,
                     ui_view_layout *l, bool *bar);

// Frees everything and zeroes l; safe to call twice.
void ui__view_layout_free(ui_view_layout *l);

// The first fragment whose line reaches below y (nfrags if none): where painting starts.
int ui__view_first_frag_at(const ui_view_layout *l, int y);

// The link index under (x, y), or -1.
int ui__view_hit_at(const ui_view_layout *l, int x, int y);

// ---- the selection (view_select.c) ----
// A position is a byte offset into doc.text (0..text_len) on a code point
// boundary; a selection is [a, b) with a <= b.

// The position nearest to (x, y), in page coordinates (the layout's, before
// scrolling). Above the first line: 0; below the last: text_len. On a line:
// the code point boundary nearest x in the fragment under x, else the line's
// start or end; between two fragments of a line (table columns): the nearer
// one's edge. A y in a gap between lines: the start of the next line.
// Generated fragments (bullets, numbers, "[", "]") snap to the text beside them.
uint32_t ui__view_pos_at(const ui_view_layout *l, const ui_view_model *d, int x, int y);

// The word around pos, inside pos's block (or table cell): the run of one
// class (word: letters, digits, '_', non-ASCII; blank; other) holding the code
// point at pos, else the one before it; an empty block gives [pos, pos).
void ui__view_word_at(const ui_view_model *d, uint32_t pos, uint32_t *from, uint32_t *to);

// Fragment i's selected bytes for [a, b): true and *from/*to (0..frag.len,
// from < to) when some of it is selected. A generated fragment is wholly
// selected when the text character beside it is (the following one for
// prefixes and "[", the preceding one for "]").
bool ui__view_frag_sel(const ui_view_layout *l, int i, uint32_t a, uint32_t b,
                     uint32_t *from, uint32_t *to);

// The selection [a, b) as plain text (docs: ui_view.h); malloc'd, NUL-terminated,
// *len its length. NULL and errno ENOMEM on failure. a == b gives "".
char *ui__view_sel_text(const ui_view_model *d, uint32_t a, uint32_t b, size_t *len);

// ---- find (view_select.c) ----
// The Find dialog's flags (ui.h UI_FIND_*), repeated so the pure files need no ui.h.
enum { UI_VIEW_FIND_CASE = 1, UI_VIEW_FIND_WORD = 2, UI_VIEW_FIND_UP = 4, UI_VIEW_FIND_WRAP = 8 };

// Looks for what (non-empty) in the document's text, block by block: a match
// may span runs and soft breaks, never a hard break, block or table cell.
// Forward: the first match starting at or after from; UP: the last one ending
// at or before from; WRAP goes on once from the other end. 1 and [*s, *e), or 0.
int ui__view_find(const ui_view_model *d, uint32_t from, const char *what, unsigned flags,
                uint32_t *s, uint32_t *e);

// The y of the line holding document offset off, or -1 (view_layout.c).
int ui__view_y_of(const ui_view_layout *l, uint32_t off);

// The fragment holding document offset off, or -1 (view_layout.c).
int ui__view_frag_of(const ui_view_layout *l, uint32_t off);
