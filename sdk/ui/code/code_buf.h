// code_buf.h: the text model of the code editor widget (9.2.19a1): lines,
// positions, edits with undo/redo and a save point, plain-text find. Pure: no
// drawing, no WM. Private to the widget, hence the code_ prefix.
#ifndef CODE_BUF_H
#define CODE_BUF_H

#include <stdbool.h>
#include <stddef.h>

#include "ui_code.h"

typedef struct code_buf code_buf;

// The undo history keeps at most this many bytes of text (removed + inserted);
// the oldest steps go first, the newest is always kept.
#define CODE_UNDO_CAP (256 * 1024)

code_buf *code_buf_new(void);
void code_buf_free(code_buf *b);

// Replaces everything. '\r' is dropped; invalid UTF-8 (and NUL) becomes
// U+FFFD, one per bad byte, counted in *replaced (may be NULL). Clears the
// undo history; the buffer is unmodified. -1 with errno ENOMEM leaves the old text.
int code_buf_set(code_buf *b, const char *s, size_t len, size_t *replaced);
// The whole text, '\n'-joined, malloc'd and NUL-ended (*len may be NULL).
char *code_buf_text(const code_buf *b, size_t *len);
int code_buf_lines(const code_buf *b);   // always >= 1
const char *code_buf_line(const code_buf *b, int n, size_t *len);   // NUL-ended; NULL if n is out of range

ui_code_pos code_buf_clamp(const code_buf *b, ui_code_pos p);   // into the text, to a code point start
int code_buf_cmp(ui_code_pos a, ui_code_pos b);
// The text of [a, b) (a <= b, both inside the text), malloc'd and NUL-ended; *len (may be NULL)
// is its length. NULL: out of memory.
char *code_buf_range(const code_buf *b, ui_code_pos a, ui_code_pos e, size_t *len);

// Moves (pure position math). Line ends join to the next/previous line.
ui_code_pos code_buf_next(const code_buf *b, ui_code_pos p);        // by code point
ui_code_pos code_buf_prev(const code_buf *b, ui_code_pos p);
ui_code_pos code_buf_word_next(const code_buf *b, ui_code_pos p);   // like ui_edit: end of word, then to the next word
ui_code_pos code_buf_word_prev(const code_buf *b, ui_code_pos p);
// The run of the same class (word, blank, other) around p, for a double click.
void code_buf_word_at(const code_buf *b, ui_code_pos p, ui_code_pos *from, ui_code_pos *to);

// How an edit groups into undo steps.
#define CODE_EDIT_TYPE   0   // typing: merges into the open run (a blank after a word starts a new step)
#define CODE_EDIT_DELETE 1   // Backspace/Delete: merges into an open delete run
#define CODE_EDIT_BLOCK  2   // paste, cut, indent...: a step of its own

// Replaces [a, bpos) with s ('\r' in s is dropped); *end (may be NULL) is the
// position after the inserted text. -1 with errno ENOMEM changes nothing.
int code_buf_replace(code_buf *b, ui_code_pos a, ui_code_pos bpos, const char *s, int kind,
                     ui_code_pos *end);
void code_buf_break_run(code_buf *b);   // the widget calls it on a cursor jump
// Edits between begin and end form one undo step (nestable).
void code_buf_group_begin(code_buf *b);
void code_buf_group_end(code_buf *b);

// 1 done, 0 nothing to do; *sel_a, *sel_b: the selection to show afterwards.
int code_buf_undo(code_buf *b, ui_code_pos *sel_a, ui_code_pos *sel_b);
int code_buf_redo(code_buf *b, ui_code_pos *sel_a, ui_code_pos *sel_b);
bool code_buf_can_undo(const code_buf *b);
bool code_buf_can_redo(const code_buf *b);
bool code_buf_modified(const code_buf *b);
void code_buf_set_saved(code_buf *b, bool saved);   // false: modified, with no save point

// Equal to the public UI_CODE_BACKWARD/ICASE/WORD of 9.2.19a2.
#define CODE_FIND_BACKWARD 0x01
#define CODE_FIND_ICASE    0x02   // ASCII only
#define CODE_FIND_WORD     0x04
// From p (forward: a match starting at or after p; backward: starting before
// p), wrapping once. 1 found, 0 not; -1 with errno EINVAL for an empty needle
// or one with '\n'. *wrapped may be NULL.
int code_buf_find(const code_buf *b, const char *needle, ui_code_pos p, unsigned flags,
                  ui_code_pos *from, ui_code_pos *to, bool *wrapped);
// Replaces every match in one undo step; returns the count, -1 on error.
int code_buf_replace_all(code_buf *b, const char *needle, const char *repl, unsigned flags);

// Called after each change: lines [line, line+old_n) became [line, line+new_n).
void code_buf_on_change(code_buf *b, void (*fn)(void *u, int line, int old_n, int new_n), void *u);

#endif
