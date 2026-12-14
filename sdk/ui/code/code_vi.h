// code_vi.h: the code editor's vi engine (9.2.19c1): keys in, buffer edits and
// cursor/mode changes out. Pure: no drawing, no WM; the widget (9.2.19c3)
// connects it. Private to the widget, hence the code_ prefix.
//
// The host sets the fields marked "host", calls code_vi_key for each key and
// reads the fields marked "out" afterwards. Between keys the host may move
// the cursor (a click, or the arrow keys it handles in insert mode): the
// engine clamps it on the next key.
#ifndef CODE_VI_H
#define CODE_VI_H

#include <stdbool.h>
#include <stdint.h>

#include "code_buf.h"

typedef enum {
    CODE_VI_NORMAL,
    CODE_VI_INSERT,
    CODE_VI_REPLACE,
    CODE_VI_VISUAL,
    CODE_VI_VISUAL_LINE,
    CODE_VI_PENDING,   // a count, an operator or a prefix (g, r) is typed
    CODE_VI_CMDLINE,   // ':', '/' or '?' line in cmdline[]
} code_vi_mode;

typedef struct code_vi_replaced code_vi_replaced;

// Says whether the character at p is inside a string or comment (so a
// bracket there does not count); the host passes the highlighter's answer.
typedef bool (*code_vi_skip_fn)(void *u, ui_code_pos p);

// The last change, for '.': the parsed command plus the keys typed in its
// insert or replace session.
typedef struct {
    int kind;                // R_* in code_vi.c; 0: none yet
    int count;               // 0: none typed
    char op;                 // d c y > <
    uint32_t key;            // motion, command or text object key
    uint32_t arg;            // r's character, f/t's character, 'i' or 'a' of an object
    char fkind;              // f F t T, for a find motion
    int vlines, vchars;      // a visual change: lines, and characters (last line if several)
    bool vline;              // linewise visual
    uint32_t *ins;           // keys typed after it in insert/replace mode
    int nins, capins;
} code_vi_change;

typedef struct {
    // host
    code_buf *buf;
    int page_rows;                                   // visible rows, for Ctrl-D/U/F/B
    int tab_width;                                   // 1-16, for >>, << and Tab in insert mode
    bool spaces;                                     // indent with spaces, not tabs
    void (*yank)(void *u, const char *text, bool linewise);   // each yank and delete; may be NULL
    char *(*paste)(void *u, bool *linewise);         // malloc'd text for p/P; NULL: use the register
    void (*command)(void *u, const char *cmd);       // a ':' line other than :<n>; may be NULL
    code_vi_skip_fn skip;                            // for % and bracket objects; may be NULL
    void *skip_user;
    void *user;
    // out (cursor also host, see above)
    ui_code_pos cursor, anchor;   // anchor: the other end of the visual selection (== cursor outside visual)
    code_vi_mode mode;
    char cmdline[256];            // ":wq", "/foo"; "" when none
    int cmd_cursor;               // byte offset in cmdline (>= 1 while one is open)
    char message[80];             // "" when none; cleared by each key
    bool changed;                 // the buffer changed during the last key

    // private to the engine
    int count, count2;            // typed counts (0: none)
    char op;                      // pending operator: d c y > < (0: none)
    char prefix;                  // pending g or r (0: none)
    code_vi_mode cmd_from;        // the mode a command line returns to
    char cmd_op;                  // operator waiting for a '/' or '?' motion
    int cmd_count;
    int goal;                     // goal cell for j/k; INT_MAX: end of line
    bool keep_goal;               // the running command keeps the goal (j, k) or set it ($)
    ui_code_pos seen;             // the cursor after the last key (else the host moved it)
    bool group;                   // an insert or replace session holds an undo group
    char *reg;                    // the unnamed register (malloc'd) and its kind
    bool reg_linewise;
    char *last_search;            // last '/' or '?' pattern (malloc'd)
    bool last_backward;
    code_vi_replaced *rep;        // replace mode: what each typed key overwrote
    int nrep, caprep;
    code_vi_change last;          // for '.'
    bool rec_ins;                 // the insert session in progress is recorded into last.ins
    bool replaying;               // '.' is running: nothing is recorded
    char find_kind;               // the last f F t T (0: none) and its character
    uint32_t find_ch;
    char pf_kind;                 // the find being run: set by the parser or the replay
    uint32_t pf_ch;
} code_vi;

// Zeroes the engine's state and sets the defaults (normal mode, tabs 4,
// spaces); the host then sets buf and its hooks. code_vi_free frees what the
// engine allocated (not the buffer).
void code_vi_init(code_vi *v);
void code_vi_free(code_vi *v);

// One key: hid, mods (UI_MOD_*) and ch as in ui_key. Returns 1 when the
// engine consumed it, 0 when it is the host's (insert mode's arrows, Home,
// End, PgUp/PgDn, and keys vi has no use for, such as Ctrl+Tab or F3).
int code_vi_key(code_vi *v, int hid, unsigned mods, uint32_t ch);

// ---- Internal: motions and positions (code_vi_motion.c) -------------------
// Word motions as vim's fwd_word, bck_word and end_word; big: W B E. eol: an
// operator is pending (w stops at the end of the last line it crosses);
// stop: e stays at the end of the current word (cw). False: no move possible.
bool code_vi__fwd_word(const code_buf *b, ui_code_pos *p, int count, bool big, bool eol);
bool code_vi__bck_word(const code_buf *b, ui_code_pos *p, int count, bool big);
bool code_vi__end_word(const code_buf *b, ui_code_pos *p, int count, bool big, bool stop);
int code_vi__line_len(const code_buf *b, int line);
int code_vi__first_nonblank(const code_buf *b, int line);   // byte column
ui_code_pos code_vi__last_char(const code_buf *b, ui_code_pos p);   // onto a character (normal mode)
int code_vi__cell(const code_buf *b, int tab, ui_code_pos p);       // display cell of p
int code_vi__col_at_cell(const code_buf *b, int tab, int line, int cell);   // the character at cell
int code_vi__indent_cells(const code_buf *b, int tab, int line, int *bytes);   // width and length of the indent

// ---- Internal: text objects and % (code_vi_textobj.c) ----------------------------------
// The charwise range [a, e) of text object obj (w W ( ) b [ ] { } B < > " ' `)
// around cur; around: the a- form. False: no such object there.
bool code_vi__textobj(const code_buf *b, ui_code_pos cur, uint32_t obj, bool around, int count,
                      code_vi_skip_fn skip, void *u, ui_code_pos *a, ui_code_pos *e);
// The partner of the first ()[]{} at or after cur on its line.
bool code_vi__match(const code_buf *b, ui_code_pos cur, code_vi_skip_fn skip, void *u,
                    ui_code_pos *out);

// ---- Internal: regex search and :s (code_vi_search.c) ---------------------------------
// A regex search (neatvi's ERE, case-sensitive) from p, count times, wrapping;
// moves *p and sets v->message ("Pattern not found", "search hit ..."). False: no move.
bool code_vi__search(code_vi *v, const char *pat, bool backward, int count, ui_code_pos *p);
// * and #: the word at or after p, searched as \<word\>; records it as the last pattern.
bool code_vi__star(code_vi *v, bool backward, int count, ui_code_pos *p);
// :s and :%s. False: cmd is not one (the host gets it); true: done, v->message set.
bool code_vi__substitute(code_vi *v, const char *cmd);

#endif
