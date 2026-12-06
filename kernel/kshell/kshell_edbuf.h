// The text buffer behind kshell's `edit`: the file's bytes in one array,
// a cursor, and the moves and edits an editor needs. Pure C (no ESP-IDF),
// tested on the host; kshell_edit.c draws it and reads the keys.
//
// Lines end with '\n'; the last line may have none. Columns are screen
// cells: a UTF-8 character takes one, a tab runs to the next multiple of
// KSHELL_EDBUF_TAB, and other control bytes one (drawn as '?'). The cursor
// is always on the first byte of a character (or at the end).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define KSHELL_EDBUF_TAB 8

typedef struct {
    char *text;       // the bytes, not '\0'-terminated
    size_t len;
    size_t cap;       // the array's size: the longest the text can get
    size_t cursor;    // offset in text, 0..len
    size_t goal;      // column Up and Down try to keep
    bool changed;     // edited since loaded or saved
} kshell_edbuf_t;

// Use storage (cap bytes, owned by the caller) holding len bytes of text.
// The cursor starts at the top.
void kshell_edbuf_init(kshell_edbuf_t *b, char *storage, size_t cap, size_t len);

// Insert len bytes at the cursor and move past them. False (nothing
// inserted) if they don't fit.
bool kshell_edbuf_insert(kshell_edbuf_t *b, const char *bytes, size_t len);

// Delete the character before the cursor (Backspace; at a line's start it
// joins the line to the one above) or at it (Delete). False at the text's
// start or end: nothing to delete.
bool kshell_edbuf_backspace(kshell_edbuf_t *b);
bool kshell_edbuf_delete(kshell_edbuf_t *b);

// Cursor moves. Left and Right cross line ends; Up and Down move by lines
// (count of them; PgUp and PgDn pass a screenful) and keep the goal column
// where the line is long enough. Up on the first line goes to its start,
// Down on the last to its end.
void kshell_edbuf_left(kshell_edbuf_t *b);
void kshell_edbuf_right(kshell_edbuf_t *b);
void kshell_edbuf_up(kshell_edbuf_t *b, size_t count);
void kshell_edbuf_down(kshell_edbuf_t *b, size_t count);
void kshell_edbuf_home(kshell_edbuf_t *b);
void kshell_edbuf_end(kshell_edbuf_t *b);

// Offset of the start of the line holding pos, and of its end (its '\n',
// or len).
size_t kshell_edbuf_line_start(const kshell_edbuf_t *b, size_t pos);
size_t kshell_edbuf_line_end(const kshell_edbuf_t *b, size_t pos);

// The start of the line after (or before) the one starting at start;
// false if there is none.
bool kshell_edbuf_next_line(const kshell_edbuf_t *b, size_t start, size_t *next);
bool kshell_edbuf_prev_line(const kshell_edbuf_t *b, size_t start, size_t *prev);

// The line number of pos (0 = the first) and the number of lines.
size_t kshell_edbuf_line_of(const kshell_edbuf_t *b, size_t pos);
size_t kshell_edbuf_lines(const kshell_edbuf_t *b);

// The column of pos in its line.
size_t kshell_edbuf_column(const kshell_edbuf_t *b, size_t pos);

// Draw the line starting at start as it shows on screen from column left,
// at most width cells: into out (room for width * 4 + 1 bytes), '\0'
// ended. Tabs become spaces and control bytes '?'. Returns the bytes used.
size_t kshell_edbuf_render(const kshell_edbuf_t *b, size_t start, size_t left, size_t width,
                           char *out);
