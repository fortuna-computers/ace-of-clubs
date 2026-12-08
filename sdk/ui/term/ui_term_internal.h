// What the terminal widget's files share (ui_term.h is the interface).
// - ui_term.c: the widget proc, libvterm's callbacks, painting.
// - ui_term_colors.c: libvterm colors to the card's palette.
// - ui_term_keys.c: keys to libvterm.
// - ui_term_sb.c: the scrollback ring (pure).
// - ui_term_sel.c: the selection model, words and text (pure).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <vterm.h>

#include "ui.h"

// Card palette entries the terminal uses by name.
enum {
    TERM_BLACK = 0,
    TERM_SKY_BLUE = 5,   // gray, by default
    TERM_LIME = 6,       // the cursor
    TERM_WHITE = 15,
};

// ANSI color 0..15 to card color; gray is the card color for ANSI 8.
uint8_t ui_term__ansi(uint8_t index, uint8_t gray);
// Any other color (256-color index already turned into RGB, or true color): the
// nearest card color; grays to black, gray (the card color given) or white.
uint8_t ui_term__rgb(uint8_t r, uint8_t g, uint8_t b, uint8_t gray);

// UI_MOD_* to libvterm's modifiers.
VTermModifier ui_term__vmods(unsigned mods);
// A key down to libvterm, which calls the output callback with its bytes.
void ui_term__key(VTerm *vt, const ui_key *k);

// A cell with the default pens and no character.
void ui_term__blank_cell(VTermScreenCell *c);
// One code point as UTF-8 (up to 4 bytes, no NUL); returns the length.
size_t ui_term__utf8(char *out, uint32_t ch);

// ---- The scrollback (ui_term_sb.c) ---------------------------------------------

typedef struct ui_term_sb ui_term_sb;

// A ring of up to capacity rows (0 keeps none). Rows can be any width.
ui_term_sb *ui_term__sb_new(int capacity);
void ui_term__sb_free(ui_term_sb *sb);
// Changes the capacity (keeps the newest rows that fit). 0, or -1 out of memory.
int ui_term__sb_set_capacity(ui_term_sb *sb, int capacity);
// Empties it; the rows count as dropped.
void ui_term__sb_clear(ui_term_sb *sb);
int ui_term__sb_count(const ui_term_sb *sb);
// Rows that left the ring so far (overflow, clear, or capacity 0): a row's
// line number is dropped + its index, and stays the same as it scrolls.
long ui_term__sb_dropped(const ui_term_sb *sb);
// Add a row on top of the newest; the oldest goes when it is full. 0, or -1
// (out of memory: the row is lost).
int ui_term__sb_push(ui_term_sb *sb, int cols, const VTermScreenCell *cells);
// The newest row, removed, in cols cells (cut or padded with blanks).
bool ui_term__sb_pop(ui_term_sb *sb, int cols, VTermScreenCell *cells);
// Row n (0 the oldest) in cols cells; false when there is none.
bool ui_term__sb_get(const ui_term_sb *sb, int n, int cols, VTermScreenCell *cells);
// Row n filled its width: it probably continues in row n + 1.
bool ui_term__sb_full(const ui_term_sb *sb, int n);

// ---- The selection (ui_term_sel.c) ---------------------------------------------

// A cell by line number (scrollback rows then screen rows, see sb_dropped) and
// column.
typedef struct {
    long line;
    int col;
} ui_term_pos;

typedef struct {
    bool active;           // some cells are selected
    bool held;             // the button is down
    bool words;            // it grows by words (double-click)
    ui_term_pos a, b;      // the fixed end and the moving one
    ui_term_pos w0, w1;    // the first word, when it grows by words
} ui_term_sel;

typedef struct {
    void (*row)(void *ctx, long line, VTermScreenCell *cells);   // the whole row
    bool (*continued)(void *ctx, long line);   // the row continues the one above
} ui_term_rows;

void ui_term__sel_clear(ui_term_sel *s);
void ui_term__sel_start(ui_term_sel *s, ui_term_pos at);        // nothing selected yet
void ui_term__sel_drag(ui_term_sel *s, ui_term_pos to);
void ui_term__sel_start_word(ui_term_sel *s, ui_term_pos lo, ui_term_pos hi);
void ui_term__sel_drag_word(ui_term_sel *s, ui_term_pos lo, ui_term_pos hi);   // the word under the pointer
void ui_term__sel_all(ui_term_sel *s, long first, long last, int cols);
bool ui_term__sel_range(const ui_term_sel *s, ui_term_pos *lo, ui_term_pos *hi);   // in order
bool ui_term__sel_has(const ui_term_sel *s, long line, int col);
// Any selected cell in lines line0..line1 - 1.
bool ui_term__sel_touches(const ui_term_sel *s, long line0, long line1);
// The word (or run of blanks, or of other characters) of cells at col, as
// columns lo..hi.
void ui_term__word_bounds(const VTermScreenCell *cells, int cols, int col, int *lo, int *hi);
// The selected text, malloc'd: rows joined by \n (not wrapped ones),
// trailing blanks dropped. NULL when out of memory.
char *ui_term__sel_text(const ui_term_sel *s, int cols, const ui_term_rows *src, void *ctx);
