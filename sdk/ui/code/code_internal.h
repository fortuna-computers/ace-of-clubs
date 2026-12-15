// code_internal.h: what the code editor widget's files (ui_code.c, the
// state, API and drawing; code_view.c, keys and mouse; code_brackets.c,
// bracket matching) share. Private to the widget.
#ifndef CODE_INTERNAL_H
#define CODE_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "code_buf.h"
#include "code_fold.h"
#include "code_syntax.h"
#include "ui_code.h"
#include "ui_internal.h"

#define CODE_BORDER 2   // the sunken bevel
#define CODE_PAD 3      // between the widget's edge and the gutter or text

typedef struct code_vi_host code_vi_host;

typedef struct {
    code_buf *buf;
    code_vi_host *vh;           // vi mode (9.2.19c3); NULL: off
    ui_code_pos cur, anchor;    // the cursor and the selection's other end (== cur: none)
    int goal;                   // the cell Up/Down keep; -1: none
    int top, left;              // first visible row (not line: folds hide lines), first visible cell
    int tab_w;                  // 1..16
    bool spaces;                // Tab inserts spaces
    bool readonly, numbers;
    bool auto_indent, brackets, folding;   // the options (9.5d); numbers is the fourth
    bool vshown, hshown;        // the vertical one is always shown once laid out
    int widest;                 // cells of the widest line (valid unless widest_dirty)
    bool widest_dirty;
    int digits;                 // the gutter's digit count at the last layout
    int timer;                  // blink timer id; 0: none
    bool blink_on;
    bool dragging, by_word, by_line;
    ui_code_pos word_from, word_to;   // the double-clicked word
    int line_from;              // the gutter-clicked line
    bool own_menu;              // the built-in clipboard menu is open
    size_t replaced;            // U+FFFD made by the last load
    char *needle;               // the last find; NULL: none
    unsigned find_flags;
    bool have_match;            // [match_a, match_b) is the last match, unchanged since
    ui_code_pos match_a, match_b;
    bool brackets_ok;           // bracket pair below is valid for the cursor
    bool brackets_found;
    ui_code_pos br_a, br_b;
    code_syn *syn;              // highlighting cache (created with the widget)
    code_fold *fold;            // regions and folded set (9.2.19d)
    int8_t class_color[UI_CODE_CLASS_COUNT];   // palette index; -1: the field's text color
    uint16_t class_bold;        // a bit per class
    ui_widget *vbar, *hbar;
    int vbar_set[2], hbar_set[2];   // the range and page last given to each bar
} code_view;

// ---- ui_code.c, for code_view.c ----
// The code editor's state of w (a live code editor), or NULL with errno set and the failure
// logged for the API function fn.
code_view *code__view_of(ui_widget *w, const char *fn);
int code__proc(ui_widget *w, int msg, void *arg);
int code__cell_w(ui_widget *w);
int code__text_x(ui_widget *w, const code_view *v);   // where cell `left` starts
int code__vis_rows(ui_widget *w, const code_view *v);
int code__vis_cells(ui_widget *w, const code_view *v);
int code__text_right(ui_widget *w, const code_view *v);
int code__text_bottom(ui_widget *w, const code_view *v);
int code__gutter_w(ui_widget *w, const code_view *v);
// Cell of byte col in line n (tabs to the next stop), and back: the byte
// at cell c (round: the nearest boundary, else the code point the cell is in).
int code__cell_of(const code_view *v, int n, int col);
int code__col_at(const code_view *v, int n, int cell, bool round);
// A state change: snap before, finish after (clamps, lays out, scrolls to the
// cursor, finds the brackets, invalidates what moved). finish: true when the
// cursor or the selection moved.
typedef struct {
    ui_code_pos cur, anchor;
    bool br;
    ui_code_pos br_a, br_b;
} code_snap;
void code__snap(const code_view *v, code_snap *s);
bool code__finish(ui_widget *w, code_view *v, const code_snap *s);
int code__undo(ui_widget *w, code_view *v, bool redo);   // 1 done, 0 nothing
// The last needle again (see ui_code_find_again); `again` false: a match at
// the selection's start counts.
int code__find(ui_widget *w, code_view *v, bool again, bool backward);
void code__relayout(ui_widget *w, code_view *v);
void code__show_cursor(ui_widget *w, code_view *v);
void code__set_top(ui_widget *w, code_view *v, int t);
void code__blink_restart(ui_widget *w, code_view *v);
void code__out_of_memory(void);
void code__draw_run(ui_widget *w, const code_view *v, const char *s, size_t from, size_t to,
                    int col_from, int y, int fg, bool bold);

// ---- code_fold_view.c (9.2.19d): folds in the widget ----
#define CODE_FOLD_W 12   // the gutter column of the [-]/[+] boxes (the language has regions)
void code__fold_sync(code_view *v);                 // rescan the regions when the text changed
int code__rows(const code_view *v);                       // visible rows
int code__row_of(const code_view *v, int line);           // a hidden line: its fold's row
int code__line_of(const code_view *v, int row);
int code__fold_x(ui_widget *w, const code_view *v);             // x of the box column; -1: none
// The gutter's pieces: whether there is one, and the box and ` ... ` of a line.
bool code__gutter_on(const code_view *v);
void code__paint_fold(ui_widget *w, code_view *v, int line, int y);
void code__paint_fold_marker(ui_widget *w, code_view *v, int line, int y);
// Fold or unfold the cursor's innermost region (Ctrl+Shift+[ and ]); true when something changed.
bool code__fold_cursor(ui_widget *w, code_view *v, bool fold);
// A click on a box: toggles the region starting at line. false: none there.
bool code__fold_toggle(ui_widget *w, code_view *v, int line);
// The cursor's line is hidden: open what hides it. True when folds were opened.
bool code__fold_reveal(code_view *v);
// Replace [a, b) with s, cursor after it, selection cleared. 0, or -1 (logged).
int code__replace(code_view *v, ui_code_pos a, ui_code_pos b, const char *s, int kind);
// Selection ordered; false when empty.
bool code__sel(const code_view *v, ui_code_pos *a, ui_code_pos *b);

// ---- code_view.c ----
bool code__key_down(ui_widget *w, code_view *v, const ui_key *k);
bool code__char(ui_widget *w, code_view *v, const ui_key *k);
int code__edit_cmd(ui_widget *w, code_view *v, ui_edit_cmd cmd);   // UI_MSG_EDIT's result
void code__mouse_down(ui_widget *w, code_view *v, const ui_mouse *m);
void code__mouse_move(ui_widget *w, code_view *v, const ui_mouse *m);
int code__context(ui_widget *w, code_view *v, const ui_context *c);
// Ctrl+/ and ui_code_toggle_comment: 1 changed, 0 nothing to do, -1 out of memory.
int code__toggle_comment(ui_widget *w, code_view *v);

// ---- code_vi_glue.c (9.2.19c3): vi mode in the widget; code_vi.h has the engine ----
// The engine's mode type is not visible here: modes are passed as ints (CODE_VI_*).
int code__vi_set(ui_widget *w, code_view *v, bool on);
void code__vi_free(code_view *v);
void code__vi_reset(ui_widget *w, code_view *v);    // the text was replaced
int code__vi_status(const code_view *v, ui_code_vi_info *s);
void code__vi_status_sync(ui_widget *w, code_view *v);   // after the mouse changed the mode
int code__vi_key(ui_widget *w, code_view *v, const ui_key *k);   // 1: consumed
bool code__vi_insertish(const code_view *v);        // insert or replace mode
int code__vi_shape(const code_view *v);             // cursor: 0 bar, 1 block, 2 underline
ui_code_pos code__vi_clamp(const code_view *v, ui_code_pos p);   // onto a character
// The selection to draw in visual modes (inclusive of the cursor's character).
bool code__vi_vsel(const code_view *v, ui_code_pos *a, ui_code_pos *b);
// Mouse: leave a pending command or visual mode (mode 0: normal) or enter visual (mode 1).
void code__vi_enter(code_view *v, bool visual);
int code__vi_is_cmdline(const code_view *v);
bool code__vi_is_visual(const code_view *v);
bool code__bracket_skip(void *u, ui_code_pos p);

// ---- code_brackets.c (pure) ----
#define CODE_BRACKET_LINES 10000   // the farthest a partner is looked for
// skip(u, p): true when the byte at p is inside a string or comment (9.2.19b
// fills it in; NULL: nothing is skipped).
typedef bool (*code_skip_fn)(void *u, ui_code_pos p);
// The bracket after p (or, when none, before it) and its partner, nesting
// aware. 1 with *open and *close (the opening one first), 0 when there is no
// bracket at p or it has no partner within CODE_BRACKET_LINES lines.
int code_bracket_match(const code_buf *b, ui_code_pos p, code_skip_fn skip, void *u,
                       ui_code_pos *open, ui_code_pos *close);

#endif
