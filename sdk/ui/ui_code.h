// ui_code.h: the code editor widget (9.2.19): source code with a line-number
// gutter, no wrap, tabs to stops, undo, bracket matching, find and replace.
// Programs opt in with ACE_UI_CODE (sdk/ace.mk, sdk/ace-program.cmake).
//
// ui_widget_set_text loads the text (cursor at 1:1, view at the top, undo
// cleared, unmodified); read it back with ui_code_text (ui_widget_text gives
// ""). Events: UI_CHANGED after each edit by the user, UI_CODE_CURSOR after
// the user moved the cursor or selection (and after an edit), UI_CODE_FIND
// and UI_CODE_REPLACE on Ctrl+F and Ctrl+H (the program shows its dialog and
// calls ui_code_find...), UI_ACTIVATE on Ctrl+Enter. Calls by the program
// emit no events. Every function takes a code editor first (EINVAL for
// another widget); errors are logged as for the rest of the library.
#ifndef UI_CODE_H
#define UI_CODE_H

#include <stdbool.h>
#include <stddef.h>

#include "ui.h"

// A place in the text: 0-based line, and column in bytes (always at the start
// of a UTF-8 sequence once clamped by the buffer).
typedef struct {
    int line, col;
} ui_code_pos;

#define UI_CODE_NO_LINE_NUMBERS 0x01
#define UI_CODE_NO_AUTO_INDENT  0x02   // Enter doesn't copy the line above's indentation
#define UI_CODE_NO_BRACKETS     0x04   // no bracket-match boxes
#define UI_CODE_NO_FOLDING      0x08   // no fold boxes, no fold keys; all folds opened

// w or h 0: 80 x 25 cells of the widget's font, with the gutter and bars.
ui_widget *ui_code_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
// The whole text, '\n'-joined, malloc'd and NUL-ended; NULL and errno.
char *ui_code_text(ui_widget *w, size_t *len);
size_t ui_code_replaced(ui_widget *w);           // U+FFFD made by the last load
int ui_code_line_count(ui_widget *w);            // always >= 1
// Line n (0-based) without its '\n', NUL-ended; valid until the next edit.
const char *ui_code_line(ui_widget *w, int n, size_t *len);
int ui_code_cursor(ui_widget *w, ui_code_pos *p);
int ui_code_set_cursor(ui_widget *w, ui_code_pos p);   // clamps, clears the selection, scrolls
int ui_code_select(ui_widget *w, ui_code_pos anchor, ui_code_pos cursor);   // scrolls to the cursor
int ui_code_selection(ui_widget *w, ui_code_pos *a, ui_code_pos *b);   // ordered; a == b: none
int ui_code_insert(ui_widget *w, const char *utf8);    // replaces the selection; one undo step
int ui_code_set_tabs(ui_widget *w, int width, bool spaces);   // width 1-16; default 4, spaces
int ui_code_set_readonly(ui_widget *w, bool on);       // the user can't edit (the program can)
bool ui_code_modified(ui_widget *w);
int ui_code_set_modified(ui_widget *w, bool modified);   // false: the save point is here
int ui_code_undo(ui_widget *w);                        // 1 done, 0 nothing to undo
int ui_code_redo(ui_widget *w);
bool ui_code_can_undo(ui_widget *w);
bool ui_code_can_redo(ui_widget *w);

// Syntax highlighting (9.2.19b). The language is picked by name; mapping file
// names to languages is the program's.
typedef enum {
    UI_CODE_NORMAL, UI_CODE_KEYWORD, UI_CODE_BUILTIN, UI_CODE_STRING, UI_CODE_NUMBER,
    UI_CODE_COMMENT, UI_CODE_OPERATOR, UI_CODE_HEADING, UI_CODE_EMPHASIS, UI_CODE_CODE,
    UI_CODE_LINK, UI_CODE_TYPE, UI_CODE_CLASS_COUNT
} ui_code_class;

// "lua", "teal", "c", "markdown", or NULL for none; EINVAL for another name. Brackets
// in strings and comments stop counting for the bracket match.
int ui_code_set_language(ui_widget *w, const char *name);
const char *ui_code_language(ui_widget *w);   // NULL: none
// The color (palette index 0-15) and weight of a class; the defaults are
// built in. NORMAL's color is the field's text color unless set here.
int ui_code_set_class_color(ui_widget *w, ui_code_class cls, int color);
int ui_code_set_class_style(ui_widget *w, ui_code_class cls, bool bold);
// As Ctrl+/: comment the selected lines (or the cursor's) with the language's
// line comment, or remove it when they all have it; one undo step. 0 also
// when there is no language or it has no line comment.
int ui_code_toggle_comment(ui_widget *w);

// Folding (9.2.19d): regions come from the language (Lua functions and long
// comments, C function bodies and block comments, Markdown heading sections).
// A folded region shows its first line; the rest is hidden. The cursor never
// stays in hidden lines: anything that moves it there opens the fold. Folds
// aren't saved, and an edit that touches a folded region's lines drops its fold.
// Fold or unfold the region that starts at line; -1 with ENOENT when none does.
int ui_code_fold(ui_widget *w, int line, bool folded);
int ui_code_fold_all(ui_widget *w, bool folded);
bool ui_code_folded(ui_widget *w, int line);

// The option flags above (the ones ui_code_new takes), changed on a live
// widget: the gutter, the cursor and the view follow. -1 with EINVAL on
// unknown bits. With folding off every fold is opened, the fold keys (and vi's
// z commands) do nothing and ui_code_fold, ui_code_fold_all fail with ENOTSUP;
// turning it on again finds the regions again, all open.
int ui_code_set_options(ui_widget *w, unsigned flags);
unsigned ui_code_options(ui_widget *w);

// Find: plain text, one line, wraps around the text once.
#define UI_CODE_BACKWARD 0x01
#define UI_CODE_ICASE    0x02   // ASCII letters only
#define UI_CODE_WORD     0x04   // whole words
// From the selection's start (backward: before it); 1 found and selected,
// 0 not found. Remembers the needle and flags for the calls below.
int ui_code_find(ui_widget *w, const char *needle, unsigned flags);
// The last needle again, from the selection's end (backward: its start);
// 0 when not found or no find yet. F3 and Shift+F3 call it.
int ui_code_find_again(ui_widget *w, bool backward);
// When the selection is the last match, replace it (one undo step); then
// find the next match: 1 found and selected, 0 not.
int ui_code_replace(ui_widget *w, const char *repl);
// Every match, as one undo step; the count.
int ui_code_replace_all(ui_widget *w, const char *needle, const char *repl, unsigned flags);

// vi mode (9.2.19c). Off by default; on, the keys follow vi (normal, insert,
// replace and visual modes, counts, operators, text objects, `.`, `/` search)
// and the program draws what vi shows besides the text: the mode, the `:` or
// `/` line while it is typed (the focus stays on the widget, which edits it)
// and messages. The cursor is a steady block outside insert mode. Esc is
// always taken. Every `:` command except `:<number>` goes to the program as
// UI_CODE_COMMAND ("w", "wq", "e foo.lua"); with no callback set, the
// message becomes "Not an editor command: <cmd>". Yanks and deletes also go
// to the clipboard; `p` pastes the clipboard when another client changed it.
// Ctrl+Z and Ctrl+Y undo and redo. zc zo za zM zR fold.
typedef enum {
    UI_CODE_VI_NORMAL, UI_CODE_VI_INSERT, UI_CODE_VI_REPLACE, UI_CODE_VI_VISUAL,
    UI_CODE_VI_VISUAL_LINE, UI_CODE_VI_PENDING, UI_CODE_VI_CMDLINE
} ui_code_vi_mode;

typedef struct {
    ui_code_vi_mode mode;
    const char *cmdline;   // ":wq", "/foo"; "" when none
    int cmd_cursor;        // byte offset in cmdline
    const char *message;   // "" when none
} ui_code_vi_info;

// on: normal mode; off: a pending command and an open insert session end.
// Fires UI_CODE_VI_STATUS (unlike other calls by the program, so a status
// bar always matches). The program's own edits are not subject to vi.
int ui_code_set_vi(ui_widget *w, bool on);
bool ui_code_vi(ui_widget *w);
// The strings stay valid until the next key.
int ui_code_vi_status(ui_widget *w, ui_code_vi_info *s);

#endif
