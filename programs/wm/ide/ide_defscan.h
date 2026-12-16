// ide_defscan.h -- the text-scan fallback of Go to Definition (task 5.4g3), for when the Teal
// helper failed or knows nothing at the position. Pure: no files, no widgets.
#ifndef IDE_DEFSCAN_H
#define IDE_DEFSCAN_H
#include <stdbool.h>
#include <stddef.h>

// The Lua identifier at byte col of a line (col may be just past its end), copied to out.
// Returns its length, 0 when there is none or it doesn't fit.
size_t ide_defscan_word(const char *line, size_t len, size_t col, char *out, size_t size);

// Look for the definition of word in text. before_line >= 0: the nearest match on a line
// before it (0-based), else the first match in the text when before_line < 0.
// On a match: true, *line and *col (0-based, on the name).
// A definition is at a line's start (after blanks): local function W, function W,
// function X.W / X:W, local W (also in a name list), W = (also a list), local/global
// record|enum|type|interface W, global W, global function W, record|enum|interface W, and
// W: or W = inside a record body. Comments and long strings are skipped.
bool ide_defscan_find(const char *text, size_t len, const char *word, int before_line, int *line, int *col);

#endif
