// The Markdown view's private declarations (ui_md.h, 9.2.18c, is the interface).
// Each file in sdk/ui/md/ has one job:
// - md_doc.c: the document model: md4c's callbacks turned into blocks, styled
//   text runs, link targets and headings with their anchors (pure, no drawing).
// - html_doc.c: the same model filled from HTML (the tokenizer in html_tok.c).
// - md_layout.c: the layout: a document and a width turned into positioned
//   text fragments, decorations and link boxes (pure, no drawing).
// - md_select.c: the selection model: a point to a document offset, words,
//   the selected part of a fragment, the plain text of a selection (pure).
// ui_md.c is the widget (9.2.18c).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Run style bits.
enum {
    UI_MD_BOLD = 1, UI_MD_ITALIC = 2, UI_MD_CODE = 4, UI_MD_STRIKE = 8,
    UI_MD_LINK = 16,    // run.link is the target's index in doc.links
    UI_MD_ALT = 32,     // image alt text (drawn "[alt]", dim)
    UI_MD_BREAK = 64,   // a hard line break before this run's text
    UI_MD_DIM = 128,    // layout only (fragments): drawn dim (H4-H6, alt text)
    UI_MD_FIELD = 256,  // HTML form field (len 0): run.link is its index in doc.fields
};

// text[off .. off+len) of the document; link is -1 without UI_MD_LINK.
typedef struct { uint32_t off, len; uint16_t style; int16_t link; } ui_md_run;

enum { UI_MD_PARA, UI_MD_HEADING, UI_MD_CODEBLOCK, UI_MD_RULE, UI_MD_TABLE };
enum { UI_MD_BULLET = 1, UI_MD_NUMBER, UI_MD_TASK, UI_MD_TASK_DONE };

typedef struct {
    uint8_t kind;
    uint8_t level;      // heading 1-6
    uint8_t quote;      // block-quote depth (0: none; capped at 255)
    uint8_t list;       // list depth (0: not in a list; capped at 255)
    uint8_t marker;     // first block of a list item: UI_MD_BULLET.. ; else 0
    bool tight;         // innermost list is tight (no gap before the block)
    int number;         // UI_MD_NUMBER: the item's number (start + index)
    int first, count;   // runs [first, first+count); not used by a table (cells are)
    int table;          // UI_MD_TABLE: index into doc.tables
} ui_md_block;

// Cell (r, c) is at index r*cols + c; its runs are [cell_first, cell_first+cell_count).
// Row 0 is the header. Short rows have empty cells, extra cells are dropped.
typedef struct {
    int rows, cols;
    uint8_t *align;     // cols entries: 0 left (and default), 1 center, 2 right
    int *cell_first, *cell_count;
} ui_md_table;

// ---- HTML forms (html_doc.c, 14.3f) ----
// A form field sits in the text flow as a run with UI_MD_FIELD (len 0); the
// field is doc.fields[run.link]. All strings are owned, never NULL.
enum {
    UI_MD_F_TEXT, UI_MD_F_PASSWORD, UI_MD_F_HIDDEN, UI_MD_F_CHECK, UI_MD_F_RADIO,
    UI_MD_F_SELECT, UI_MD_F_TEXTAREA, UI_MD_F_SUBMIT, UI_MD_F_RESET, UI_MD_F_BUTTON,
    UI_MD_F_UNSUPPORTED,    // file inputs
};
enum { UI_MD_GET, UI_MD_POST };

typedef struct { char *label, *value; bool selected; } ui_md_option;

typedef struct {
    uint8_t kind;
    bool checked, disabled;
    int form;           // index in doc.forms, or -1 (outside a form: does nothing on submit)
    char *name;
    char *value;        // text/password/hidden/textarea: the initial text; check/radio: the
                        // submitted value ("on" by default); buttons: the submitted value
    char *label;        // submit/reset/button: the text shown
    int size, maxlength, rows, cols;    // as written (0: not given)
    ui_md_option *options; int noptions;    // SELECT; optgroups flattened
} ui_md_field;

// action as written ("" when absent: the page's own URL). multipart: enctype is
// multipart/form-data, which the widget does not send.
typedef struct { char *action; uint8_t method; bool multipart; } ui_md_form;

// text: the heading's plain text; anchor: GitHub's slug ("hello-world", "intro-1").
typedef struct { int block; int level; char *text; char *anchor; } ui_md_head;

typedef struct {
    char *text;                 // decoded text every run points into, NUL-terminated
    size_t text_len, text_cap;
    ui_md_run *runs;            int nruns, runs_cap;
    ui_md_block *blocks;        int nblocks, blocks_cap;
    ui_md_table *tables;        int ntables, tables_cap;
    char **links;               int nlinks, links_cap;   // targets as written, owned
    ui_md_head *headings;    int nheadings, headings_cap;
    char *title;                // HTML's <title> (html_doc.c), else NULL
    ui_md_field *fields;        int nfields, fields_cap;
    ui_md_form *forms;          int nforms, forms_cap;
} ui_md_doc;

// Parses src[0..len) (GitHub dialect, raw HTML shown as text) into d, which
// is overwritten. Returns 0, ENOMEM (and d is empty) or EINVAL (the same).
// A code block is one run with its lines joined by '\n' (no trailing one).
int ui__md_parse(ui_md_doc *d, const char *src, size_t len);

// Frees everything and zeroes d; safe to call twice.
void ui__md_free(ui_md_doc *d);

// Builders shared with html_doc.c (md_doc.c). grow: makes the array *p (cap
// entries of esz bytes) hold need entries; text_reserve: room for extra more
// bytes (and the NUL) in d->text; make_anchor: GitHub's slug of text, made
// unique among d's headings (malloc'd, NULL on no memory). 0 or ENOMEM.
int ui__md_grow(void **p, int *cap, int need, size_t esz);
int ui__md_text_reserve(ui_md_doc *d, size_t extra);
char *ui__md_make_anchor(const ui_md_doc *d, const char *text);

// ---- HTML (html_doc.c, 14.3e) ----
// Parses html[0..len) into d (overwritten) as ui__md_parse does for Markdown.
// charset: "utf-8", "iso-8859-1", "windows-1252", or NULL to read it from a
// <meta> in the first 1024 bytes (else UTF-8). *known is false when the
// charset named could not be decoded (the page is then read as UTF-8).
// d->title is the <title>, or NULL. Returns 0, ENOMEM or EINVAL (d is empty).
int ui__html_parse(ui_md_doc *d, const char *html, size_t len, const char *charset, bool *known);

// The allocator md_doc.c uses; tests replace it to make allocations fail.
extern void *(*ui__md_realloc)(void *p, size_t n);

// ---- the layout (md_layout.c) ----

// One line's piece of one run, or of a generated text (gen: bullets, numbers,
// the brackets around alt text), which lives in the layout's gen buffer.
// style: the run's bits (never UI_MD_BREAK) plus UI_MD_BOLD for headings and
// table headers, UI_MD_DIM for H4-H6 and alt text.
typedef struct { int x, y; uint32_t off, len; uint8_t style; bool gen; int16_t link; uint32_t ord; } ui_md_frag;

// Decorations, drawn before the fragments. BOX: a code block's or inline
// code's background; CHECK/CHECKED: a task item's box (drawn, not a glyph).
enum { UI_MD_D_RULE, UI_MD_D_BAR, UI_MD_D_BOX, UI_MD_D_GRID, UI_MD_D_CHECK, UI_MD_D_CHECKED };
typedef struct { uint8_t kind; int x, y, w, h; } ui_md_deco;

// A link's box on one line (a link wrapped over two lines has two).
typedef struct { int x, y, w, h; int link; uint32_t ord; } ui_md_hit;

// A form field's box (14.3f): x, y, w, h in page pixels, field: index in doc.fields.
// A field cut off at a table's edge has w = h = 0. Fields come in document order.
typedef struct { int x, y, w, h; int field; uint32_t ord; } ui_md_fbox;

// One Tab stop: a link (idx: link index, its first box) or a field (idx: field index).
typedef struct { bool field; int idx; } ui_md_tab;

typedef struct {
    int width, height;                  // laid out for width; total height in px
    int cw, ch;                         // the font cell
    ui_md_frag *frags; int nfrags;      // in y order, then x
    ui_md_deco *decos; int ndecos;
    ui_md_hit *hits; int nhits;         // in document order: the Tab order of links
    ui_md_fbox *fboxes; int nfboxes;    // form fields, in document order
    ui_md_tab *tabs; int ntabs;         // links and fields merged in document order
    int *heading_y;                     // per doc heading: top y of its block
    int *block_y;                       // per doc block: its top y
    char *gen; size_t gen_len, gen_cap; // generated texts
} ui_md_layout;

// Lays d out for width px with a cw x ch font cell into l (overwritten).
// has_glyph (may be NULL: no) says whether the font has a code point; list
// bullets fall back to ASCII without it. Returns 0, EINVAL (width or the cell
// not positive) or ENOMEM; on an error l is empty.
int ui__md_layout(ui_md_layout *l, const ui_md_doc *d, int width, int cw, int ch,
                  bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx);

// Frees everything and zeroes l; safe to call twice.
void ui__md_layout_free(ui_md_layout *l);

// The first fragment whose line reaches below y (nfrags if none): where painting starts.
int ui__md_first_frag_at(const ui_md_layout *l, int y);

// The link index under (x, y), or -1.
int ui__md_hit_at(const ui_md_layout *l, int x, int y);

// ---- the selection (md_select.c) ----
// A position is a byte offset into doc.text (0..text_len) on a code point
// boundary; a selection is [a, b) with a <= b.

// The position nearest to (x, y), in page coordinates (the layout's, before
// scrolling). Above the first line: 0; below the last: text_len. On a line:
// the code point boundary nearest x in the fragment under x, else the line's
// start or end; between two fragments of a line (table columns): the nearer
// one's edge. A y in a gap between lines: the start of the next line.
// Generated fragments (bullets, numbers, "[", "]") snap to the text beside them.
uint32_t ui__md_pos_at(const ui_md_layout *l, const ui_md_doc *d, int x, int y);

// The word around pos, inside pos's block (or table cell): the run of one
// class (word: letters, digits, '_', non-ASCII; blank; other) holding the code
// point at pos, else the one before it; an empty block gives [pos, pos).
void ui__md_word_at(const ui_md_doc *d, uint32_t pos, uint32_t *from, uint32_t *to);

// Fragment i's selected bytes for [a, b): true and *from/*to (0..frag.len,
// from < to) when some of it is selected. A generated fragment is wholly
// selected when the text character beside it is (the following one for
// prefixes and "[", the preceding one for "]").
bool ui__md_frag_sel(const ui_md_layout *l, int i, uint32_t a, uint32_t b,
                     uint32_t *from, uint32_t *to);

// The selection [a, b) as plain text (docs: ui_md.h); malloc'd, NUL-terminated,
// *len its length. NULL and errno ENOMEM on failure. a == b gives "".
char *ui__md_sel_text(const ui_md_doc *d, uint32_t a, uint32_t b, size_t *len);
