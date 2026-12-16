// code_syntax.h: syntax highlighting for the code editor (9.2.19b). Pure: no
// drawing, no WM. A language is a line scanner: it reads one line from the
// state the previous line ended in, reports the spans that are not plain, and
// returns the state its line ends in. The cache (code_syn) keeps one end state
// per line and rescans lazily. Private to the widget.
#ifndef CODE_SYNTAX_H
#define CODE_SYNTAX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "code_buf.h"
#include "ui_code.h"

// Bytes [col, col+len) of a line are class cls (a ui_code_class). Spans are
// sorted and don't overlap; the gaps are UI_CODE_NORMAL.
typedef struct {
    int col, len;
    uint8_t cls;
} code_span;

// Scan one line s[0, len) from state `in` (0: plain, the start of the text).
// Fills up to max spans in sp (sp may be NULL when max is 0: only the state
// is wanted), *n is how many were filled (more were dropped when max is
// reached). Returns the state at the end of the line, always < 0xFFFF.
typedef struct code_lang {
    const char *name;
    const char *line_comment;   // "-- ", "// ", NULL: none
    uint16_t (*scan)(const char *s, size_t len, uint16_t in, code_span *sp, int *n, int max);
} code_lang;

// The default look of each ui_code_class: a palette index, -1 for the field's
// text color, and bold.
typedef struct {
    int8_t color;
    bool bold;
} code_class_style;
extern const code_class_style code_default_style[UI_CODE_CLASS_COUNT];

const code_lang *code_lang_find(const char *name);   // NULL: unknown

extern const code_lang code_lang_lua, code_lang_teal, code_lang_c, code_lang_md;

// The Lua scanner over word tables (sorted, for code_word_in): Lua and Teal are two sets
// of tables over one scanner. `context` words are keywords only where they can't be a
// field or variable name; `types` are UI_CODE_TYPE unless used as a library (`string.x`).
typedef struct {
    const char *const *keywords; size_t nkeywords;
    const char *const *builtins; size_t nbuiltins;
    const char *const *types; size_t ntypes;
    const char *const *context; size_t ncontext;
} code_lua_words;
uint16_t code_lua_scan(const code_lua_words *w, const char *s, size_t len, uint16_t in,
                       code_span *sp, int *n, int max);

// Shared by the scanners: add a span, merged with the one before when they
// touch and have the same class; dropped when full.
static inline void code_span_add(code_span *sp, int *n, int max, int col, int len, int cls)
{
    if (len <= 0 || sp == NULL)
        return;
    if (*n > 0 && sp[*n - 1].cls == cls && sp[*n - 1].col + sp[*n - 1].len == col) {
        sp[*n - 1].len += len;
        return;
    }
    if (*n >= max)
        return;
    sp[*n] = (code_span){ col, len, (uint8_t)cls };
    (*n)++;
}

// The end of the number starting at s[i] (a digit, or a '.' before one): hex
// and decimal, exponents with a sign, suffixes; a '.' followed by another '.'
// is not part of it (Lua's `1..2`).
size_t code_scan_number(const char *s, size_t len, size_t i);

// Binary search in a sorted table of words; true when s[0, n) is in it.
bool code_word_in(const char *const *table, size_t count, const char *s, size_t n);

// ---- The cache ----

typedef struct code_syn code_syn;

code_syn *code_syn_new(void);
void code_syn_free(code_syn *c);
// Choose the language (NULL: none); forgets every state.
void code_syn_set_lang(code_syn *c, const code_lang *lang);
const code_lang *code_syn_lang(const code_syn *c);
// The buffer's change hook: lines [line, line+old_n) became [line, line+new_n).
void code_syn_changed(code_syn *c, int line, int old_n, int new_n);
// The spans of a line (valid until the next call or change); 0 spans when
// there is no language. *out is NULL then.
int code_syn_spans(code_syn *c, const code_buf *b, int line, const code_span **out);
// The class of the byte at p (UI_CODE_NORMAL when no language).
int code_syn_class_at(code_syn *c, const code_buf *b, ui_code_pos p);
// How many lines the scanner has read since the cache was created (a test hook).
unsigned long code_syn_scanned(const code_syn *c);

#endif
