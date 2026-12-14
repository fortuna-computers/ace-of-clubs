// code_fold.h: folding for the code editor (9.2.19d). Two pure parts:
//  - the regions a language has (code_fold_scan: from the highlighter's spans),
//  - the folded set and the mapping between buffer lines and visible rows
//    (code_fold). A folded region [start, end] keeps its start line visible and
//    hides lines start+1 .. end. Private to the widget.
#ifndef CODE_FOLD_H
#define CODE_FOLD_H

#include <stdbool.h>

#include "code_buf.h"
#include "code_syntax.h"

typedef struct {
    int start, end;   // buffer lines, start < end
} code_range;

// Every foldable region of the text, sorted by start, outermost first (a
// larger end first when starts are equal). Lua: `function ... end` and long
// comments; C: a `{` at brace depth 0 to its `}` (an Allman brace folds from
// the line above) and multi-line comments; Markdown: heading sections. malloc'd
// into *out (NULL when none); returns the count, or -1 when out of memory.
// Without a language there are none.
int code_fold_scan(code_syn *syn, const code_buf *b, code_range **out);

typedef struct code_fold code_fold;

code_fold *code_fold_new(void);
void code_fold_free(code_fold *f);

// The regions, as code_fold_scan gives them (copied). Folded regions that are
// no longer exactly one of them are dropped. 0, or -1 when out of memory.
int code_fold_set_regions(code_fold *f, const code_range *r, int n);
// true once the text changed since the regions were set: they must be rescanned.
bool code_fold_stale(const code_fold *f);
// The outermost region starting at line, or NULL.
const code_range *code_fold_region_at(const code_fold *f, int line);
// The innermost region with start <= line <= end that is not folded (want
// folded false) or is folded (true); NULL when none.
const code_range *code_fold_region_around(const code_fold *f, int line, bool folded);

bool code_fold_is_folded(const code_fold *f, int start);
// Fold or unfold the region starting at start. 0, -1 with errno ENOENT (no
// such region) or ENOMEM.
int code_fold_set(code_fold *f, int start, bool folded);
// Fold every region, or unfold all. 0, or -1 when out of memory.
int code_fold_all(code_fold *f, bool folded);
int code_fold_count(const code_fold *f);   // folded regions

// Forget every fold and mark the regions stale (a new text or language).
void code_fold_reset(code_fold *f);

// The text changed: lines [line, line+old_n) became [line, line+new_n). Folds
// after the change move; those before it stay; one the change touches is
// dropped, except an edit inside its first line alone. Marks the regions stale.
void code_fold_changed(code_fold *f, int line, int old_n, int new_n);

// ---- Mapping ----
bool code_fold_hidden(const code_fold *f, int line);
// The line shown in line's place: itself, or the start of the fold hiding it.
int code_fold_visible(const code_fold *f, int line);
int code_fold_rows(const code_fold *f, int total_lines);   // visible rows
int code_fold_row_of(const code_fold *f, int line);        // hidden: its fold's row
int code_fold_line_of(const code_fold *f, int row);        // the line shown in a row
// Unfold every fold hiding line; how many were opened.
int code_fold_open_line(code_fold *f, int line);

#endif
