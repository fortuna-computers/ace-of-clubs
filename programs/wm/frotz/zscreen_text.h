// zscreen_text: the model behind the Z-machine screen widget (14.28c). No ui calls, so the
// host tests run it. Two parts: the lower window's text, kept as paragraphs that rewrap when
// the width changes (history capped in wrapped lines), and the upper window's grid of cells.
#ifndef ZSCREEN_TEXT_H
#define ZSCREEN_TEXT_H

#include <stddef.h>
#include <stdint.h>

#define ZS_BOLD 0x01
#define ZS_ITALIC 0x02
#define ZS_REVERSE 0x04
#define ZS_FIXED 0x08       // looks the same: every font is monospace
#define ZS_DEFAULT 255      // fg or bg: the theme's field colors

typedef struct {
    uint8_t style;          // ZS_*
    uint8_t fg, bg;         // card palette index, or ZS_DEFAULT
} zs_pen;

#define ZT_HISTORY 2000     // wrapped lines kept (OPEN_QUESTIONS "Frotz (14.28)")

// ---- The lower window's text ---------------------------------------------------

typedef struct zt zt;

// Columns >= 1 (smaller is raised to 1); cap >= 1 wrapped lines of history.
zt *zt_new(int cols, int cap);
void zt_free(zt *t);

// Rewraps every paragraph.
void zt_set_cols(zt *t, int cols);
// Appends UTF-8 (n bytes) with the pen; '\n' ends a paragraph. An invalid UTF-8 byte is
// kept and takes one cell. The text goes after the input tail, which stays last.
void zt_print(zt *t, const char *utf8, size_t n, zs_pen pen);
// The screen is cleared: the open line ends, and the view starts at the next text.
// Everything before stays as history.
void zt_clear(zt *t);
// The line being typed, drawn after the last text but not part of it: replaces the
// previous tail. NULL removes it and the caret; "" is an empty line being read (caret, no text). caret is a byte offset into text.
void zt_set_tail(zt *t, const char *utf8, int caret, zs_pen pen);

// Wrapped lines in all, counting the open (last) one even when empty.
int zt_lines(const zt *t);
// The first line of the current screen (after the last zt_clear): lines before it are history.
int zt_mark(const zt *t);
// Lines dropped from the front by the cap since the last call (the view subtracts them).
int zt_take_dropped(zt *t);
// Where the tail's caret is, as a wrapped line and a column; false when no line is being read (zt_set_tail with NULL or never called).
int zt_caret(const zt *t, int *line, int *col);

// One piece of a line in one pen: text is not NUL-ended.
typedef struct {
    const char *text;
    size_t len;
    int col;                // the column of its first character
    zs_pen pen;
} zt_span;

// The spans of wrapped line `line` (0-based) into out[max]; the number of spans the line
// has, which may be more than max (call again with room); 0 for an empty or missing line.
// The pointers hold until the next change.
int zt_line(const zt *t, int line, zt_span *out, int max);

// A hash of what wrapped line `line` shows (spans, pens, selected columns, the caret if it is
// there): equal lines before and after a change need no repaint. Hash collisions are possible
// but rare, and cost one stale row until it next changes.
uint32_t zt_line_sig(const zt *t, int line);

// ---- Selection (14.28f) -------------------------------------------------------------
// A selection is two positions in the paragraphs' text, so it stays on its words when the
// width changes. The typed line (the tail) cannot be selected. The selection goes away when
// its paragraphs are dropped from the history, and when new text is appended to the open
// paragraph it reaches.

typedef struct {
    int para;               // paragraph index
    size_t off;             // byte offset in its text
} zt_pos;

// The position under column col (0-based, clamped to the line's end) of wrapped line `line`;
// false when there is no such line.
int zt_hit(const zt *t, int line, int col, zt_pos *out);
// The word at p (letters, digits, '_' and UTF-8), or the one character when p is not on a word.
void zt_word(const zt *t, zt_pos p, zt_pos *lo, zt_pos *hi);
// Selects from a to b (either order); an empty range clears.
void zt_sel_set(zt *t, zt_pos a, zt_pos b);
void zt_sel_clear(zt *t);
int zt_sel_active(const zt *t);
// The selected columns [*c0, *c1) of wrapped line `line`; false when none are.
int zt_sel_cols(const zt *t, int line, int *c0, int *c1);
// The selected text, malloc'd and NUL-ended (paragraphs joined by '\n'); NULL when nothing is
// selected.
char *zt_sel_text(const zt *t);

// ---- The upper window's grid -----------------------------------------------------

typedef struct {
    uint32_t ch;            // code point; ' ' when blank
    zs_pen pen;
} zg_cell;

typedef struct zg zg;

zg *zg_new(int rows, int cols);
void zg_free(zg *g);
// Keeps what overlaps, blank (default pen) elsewhere.
void zg_resize(zg *g, int rows, int cols);
int zg_rows(const zg *g);
int zg_cols(const zg *g);
// UTF-8 from (row, col) rightward, one cell a character, clipped at the edge; false when
// (row, col) is outside.
int zg_put(zg *g, int row, int col, const char *utf8, zs_pen pen);
// Every cell blank in the pen.
void zg_clear(zg *g, zs_pen pen);
// NULL outside.
const zg_cell *zg_cell_at(const zg *g, int row, int col);

// Code point of the UTF-8 character at s (n bytes left, n >= 1) and its length; an invalid
// byte is returned as itself, length 1.
uint32_t zt_utf8_decode(const char *s, size_t n, int *len);
// The UTF-8 of c in out (5 bytes), NUL-ended; its length.
int zt_utf8_encode(uint32_t c, char *out);

#endif
