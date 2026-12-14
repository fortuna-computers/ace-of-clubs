// code_vi.c: the code editor's vi engine (9.2.19c1): the key parser
// ([count] [operator [count]] motion | command), the motion table, the
// operators over a range, insert, replace and command-line modes, undo and
// plain search. Word motions and position helpers are in code_vi_motion.c.
// Pure: edits go through code_buf, the rest goes to the host's hooks.
#include "code_vi.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui.h"            // UI_MOD_*
#include "ui_internal.h"   // ui__utf8_next, ui__utf8_prev

#define HID_A 0x04
#define HID_Z 0x1D
#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_LBRACKET 0x2F
#define HID_HOME 0x4A
#define HID_PAGEUP 0x4B
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_ENTER 0x58

// Keys after normalization: a Unicode character, or one of these.
enum {
    K_ESC = 0x110000,
    K_ENTER,
    K_BS,
    K_DEL,
    K_TAB,
    K_LEFT,
    K_RIGHT,
    K_UP,
    K_DOWN,
    K_HOME,
    K_END,
    K_PGUP,
    K_PGDN,
    K_GG,              // "gg", for the motion table
    K_FIND,            // f F t T, for the motion table: the kind and character are in pf_kind, pf_ch
    K_CTRL = 0x120000, // + 'a'..'z'
};
#define CTRL(c) (K_CTRL + (c))

#define COUNT_MAX 100000

// Kinds of change for '.' (code_vi_change.kind).
enum { R_NONE, R_MOTION, R_LINES, R_TEXTOBJ, R_CMD, R_VISUAL };

struct code_vi_replaced {
    char kind;      // 'r' typed over orig, 'a' appended, 'n' line break inserted
    char orig[5];
};

// ---- Small helpers ------------------------------------------------------------------

static int lines(const code_vi *v)
{
    return code_buf_lines(v->buf);
}

static int len_of(const code_vi *v, int line)
{
    return code_vi__line_len(v->buf, line);
}

static ui_code_pos P(int line, int col)
{
    return (ui_code_pos){line, col};
}

static bool visual(const code_vi *v)
{
    return v->mode == CODE_VI_VISUAL || v->mode == CODE_VI_VISUAL_LINE;
}

// A visual selection exists: in visual mode, or in a '/' line typed from it.
static bool selecting(const code_vi *v)
{
    return visual(v)
           || (v->mode == CODE_VI_CMDLINE
               && (v->cmd_from == CODE_VI_VISUAL || v->cmd_from == CODE_VI_VISUAL_LINE));
}

static void msg(code_vi *v, const char *fmt, const char *arg)
{
    snprintf(v->message, sizeof v->message, fmt, arg);
}

static int utf8_put(uint32_t c, char *out)
{
    if (c < 0x80) {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = (char)(0xE0 | c >> 12);
        out[1] = (char)(0x80 | (c >> 6 & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | c >> 18);
    out[1] = (char)(0x80 | (c >> 12 & 0x3F));
    out[2] = (char)(0x80 | (c >> 6 & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

// The position after the character at p: the next character, or the next
// line's start from a line end (stays at the text's end).
static ui_code_pos after(const code_vi *v, ui_code_pos p)
{
    return code_buf_next(v->buf, p);
}

static ui_code_pos pmin(ui_code_pos a, ui_code_pos b)
{
    return code_buf_cmp(a, b) <= 0 ? a : b;
}

// Every edit goes through here: it marks the key as a change, and an
// out-of-memory failure shows as a message.
static bool edit(code_vi *v, ui_code_pos a, ui_code_pos b, const char *s, ui_code_pos *end)
{
    if (code_buf_cmp(a, b) == 0 && *s == '\0') {
        if (end != NULL)
            *end = a;
        return true;
    }
    if (code_buf_replace(v->buf, a, b, s, CODE_EDIT_BLOCK, end) != 0) {
        msg(v, "%s", "Out of memory");
        return false;
    }
    v->changed = true;
    return true;
}

// The text of [a, b) (a <= b), malloc'd.
static char *range_text(const code_vi *v, ui_code_pos a, ui_code_pos b)
{
    size_t total = 1;
    for (int l = a.line; l <= b.line; l++)
        total += (size_t)len_of(v, l) + 1;
    char *out = malloc(total), *o = out;
    if (out == NULL)
        return NULL;
    for (int l = a.line; l <= b.line; l++) {
        size_t len;
        const char *s = code_buf_line(v->buf, l, &len);
        size_t from = l == a.line ? (size_t)a.col : 0, to = l == b.line ? (size_t)b.col : len;
        memcpy(o, s + from, to - from);
        o += to - from;
        if (l < b.line)
            *o++ = '\n';
    }
    *o = '\0';
    return out;
}

// Lines first..last, each followed by '\n', malloc'd.
static char *lines_text(const code_vi *v, int first, int last)
{
    char *t = range_text(v, P(first, 0), P(last, len_of(v, last)));
    if (t == NULL)
        return NULL;
    size_t n = strlen(t);
    char *r = realloc(t, n + 2);
    if (r == NULL) {
        free(t);
        return NULL;
    }
    r[n] = '\n';
    r[n + 1] = '\0';
    return r;
}

// Stores a yank or delete in the register and gives it to the host.
static void set_reg(code_vi *v, char *text, bool linewise)
{
    if (text == NULL) {
        msg(v, "%s", "Out of memory");
        return;
    }
    free(v->reg);
    v->reg = text;
    v->reg_linewise = linewise;
    if (v->yank != NULL)
        v->yank(v->user, text, linewise);
}

// ---- Change record for '.' ------------------------------------------------------------

// Starts the record of a change that is about to run. Changes that open an
// insert or replace session go on collecting the keys typed in it.
static void rec_begin(code_vi *v, int kind, int count, char op, uint32_t key, uint32_t arg)
{
    if (v->replaying)
        return;
    code_vi_change *c = &v->last;
    c->kind = kind;
    c->count = count;
    c->op = op;
    c->key = key;
    c->arg = arg;
    c->fkind = 0;
    c->vlines = c->vchars = 0;
    c->vline = false;
    c->nins = 0;
    v->rec_ins = op == 'c' || (kind == R_CMD && key < 0x80 && strchr("iaIAoORS", (int)key) != NULL);
}

// A key typed in an insert or replace session that is being recorded.
static void rec_key(code_vi *v, uint32_t k)
{
    if (!v->rec_ins || v->replaying)
        return;
    code_vi_change *c = &v->last;
    if (k == K_BS) {
        if (c->nins > 0)
            c->nins--;
        return;
    }
    if (k == CTRL('z') || k == CTRL('y')) {
        c->nins = 0;
        return;
    }
    if (k >= 0x110000 && k != K_ENTER && k != K_TAB)
        return;
    if (c->nins == c->capins) {
        int cap = c->capins ? c->capins * 2 : 32;
        uint32_t *n = realloc(c->ins, (size_t)cap * sizeof *n);
        if (n == NULL) {
            v->rec_ins = false;
            c->nins = 0;
            return;
        }
        c->ins = n;
        c->capins = cap;
    }
    c->ins[c->nins++] = k;
}

static void start_insert(code_vi *v, code_vi_mode mode)
{
    v->mode = mode;
    v->group = true;   // the command's undo group stays open until Esc
    v->nrep = 0;
}

// ---- Operators ----------------------------------------------------------------------

typedef struct {
    ui_code_pos a, b;   // ordered; charwise: [a, b); linewise: lines a.line..b.line
    bool linewise;
    ui_code_pos start;  // where a yank leaves the cursor
} range;

// The leading blanks of a line, copied into out (at most n - 1 bytes).
static int indent_of(const code_vi *v, int line, int max, char *out, size_t n)
{
    int k = code_vi__first_nonblank(v->buf, line);
    if (k > max)
        k = max;
    if ((size_t)k >= n)
        k = (int)n - 1;
    memcpy(out, code_buf_line(v->buf, line, NULL), (size_t)k);
    out[k] = '\0';
    return k;
}

// > or < on lines first..last, times times: vim's shift without shiftround:
// the indent's width grows or shrinks by tab_width cells and is rebuilt with
// tabs or spaces. Empty lines are left alone.
static void shift_lines(code_vi *v, int first, int last, int dir, int times)
{
    for (int l = first; l <= last; l++) {
        if (len_of(v, l) == 0)
            continue;
        int bytes, w = code_vi__indent_cells(v->buf, v->tab_width, l, &bytes);
        int nw = w + dir * times * v->tab_width;
        if (nw < 0)
            nw = 0;
        if (nw == w)
            continue;
        int tabs = v->spaces ? 0 : nw / v->tab_width, sp = v->spaces ? nw : nw % v->tab_width;
        char *ind = malloc((size_t)tabs + (size_t)sp + 1);
        if (ind == NULL) {
            msg(v, "%s", "Out of memory");
            return;
        }
        memset(ind, '\t', (size_t)tabs);
        memset(ind + tabs, ' ', (size_t)sp);
        ind[tabs + sp] = '\0';
        bool ok = edit(v, P(l, 0), P(l, bytes), ind, NULL);
        free(ind);
        if (!ok)
            return;
    }
}

// Deletes lines first..last, leaving at least one (empty) line.
static void delete_lines(code_vi *v, int first, int last)
{
    if (last + 1 < lines(v))
        edit(v, P(first, 0), P(last + 1, 0), "", NULL);
    else if (first > 0)
        edit(v, P(first - 1, len_of(v, first - 1)), P(last, len_of(v, last)), "", NULL);
    else
        edit(v, P(0, 0), P(last, len_of(v, last)), "", NULL);
}

static void do_op(code_vi *v, char op, range r, int times)
{
    int first = r.a.line, last = r.b.line;
    switch (op) {
    case 'y':
        set_reg(v, r.linewise ? lines_text(v, first, last) : range_text(v, r.a, r.b), r.linewise);
        v->cursor = r.start;
        break;
    case 'd':
        set_reg(v, r.linewise ? lines_text(v, first, last) : range_text(v, r.a, r.b), r.linewise);
        if (r.linewise) {
            delete_lines(v, first, last);
            int l = first < lines(v) ? first : lines(v) - 1;
            v->cursor = P(l, code_vi__first_nonblank(v->buf, l));
        } else {
            edit(v, r.a, r.b, "", NULL);
            v->cursor = r.a;
        }
        break;
    case 'c':
        if (r.linewise) {
            set_reg(v, lines_text(v, first, last), true);
            char ind[256];
            int k = indent_of(v, first, INT_MAX, ind, sizeof ind);
            edit(v, P(first, 0), P(last, len_of(v, last)), ind, NULL);
            v->cursor = P(first, k);
        } else {
            set_reg(v, range_text(v, r.a, r.b), false);
            edit(v, r.a, r.b, "", NULL);
            v->cursor = r.a;
        }
        start_insert(v, CODE_VI_INSERT);
        break;
    case '>':
    case '<':
        shift_lines(v, first, last, op == '>' ? 1 : -1, times);
        v->cursor = P(first, code_vi__first_nonblank(v->buf, first));
        break;
    }
}

// An operator over the motion from the cursor to target, with vim's rules for
// exclusive motions (:help exclusive): an end at column 0 of a later line
// moves to the end of the line before, and the motion becomes linewise when it
// also starts at or before the first non-blank.
static void op_motion(code_vi *v, char op, ui_code_pos target, bool linewise, bool inclusive)
{
    range r = {pmin(v->cursor, target), code_buf_cmp(v->cursor, target) <= 0 ? target : v->cursor,
               linewise, pmin(v->cursor, target)};
    if (!linewise) {
        if (inclusive)
            r.b = after(v, r.b);
        else if (r.b.col == 0 && r.b.line > r.a.line) {
            r.b = P(r.b.line - 1, len_of(v, r.b.line - 1));
            if (r.a.col <= code_vi__first_nonblank(v->buf, r.a.line) && r.b.line > r.a.line)
                r.linewise = true;
        }
    }
    if (op == '>' || op == '<')
        r.linewise = true;
    do_op(v, op, r, 1);
}

// ---- Motions ------------------------------------------------------------------------

#define M_LINE 0x01   // linewise
#define M_INCL 0x02   // inclusive
#define M_GOAL 0x04   // keeps the goal column (j, k...)
#define M_EOL 0x08    // sets the goal to the line end ($)

typedef struct {
    code_vi *v;
    int n;          // the count, 1 when none
    bool has;       // a count was typed
    char op;        // the pending operator
    unsigned flags; // in: the table's; out: may change (cw)
    char fkind;     // out: set by a find motion: the f F t T it ran, and its character
    uint32_t fch;
} mctx;

typedef bool (*motion_fn)(mctx *m, ui_code_pos *p);

static ui_code_pos goal_pos(const code_vi *v, int line)
{
    if (v->goal == INT_MAX)
        return P(line, len_of(v, line));
    return P(line, code_vi__col_at_cell(v->buf, v->tab_width, line, v->goal));
}

static bool m_left(mctx *m, ui_code_pos *p)
{
    if (p->col == 0)
        return false;
    const char *s = code_buf_line(m->v->buf, p->line, NULL);
    for (int i = 0; i < m->n && p->col > 0; i++)
        p->col = (int)ui__utf8_prev(s, (size_t)p->col);
    return true;
}

static bool m_right(mctx *m, ui_code_pos *p)
{
    size_t len;
    const char *s = code_buf_line(m->v->buf, p->line, &len);
    if ((size_t)p->col >= len)
        return false;
    for (int i = 0; i < m->n && (size_t)p->col < len; i++)
        p->col = (int)ui__utf8_next(s, (size_t)p->col);
    return true;
}

static bool vertical(mctx *m, ui_code_pos *p, int dir, bool nonblank)
{
    code_vi *v = m->v;
    int l = p->line + dir * m->n;
    if (l < 0)
        l = 0;
    if (l >= lines(v))
        l = lines(v) - 1;
    if (l == p->line)
        return false;
    *p = nonblank ? P(l, code_vi__first_nonblank(v->buf, l)) : goal_pos(v, l);
    return true;
}

static bool m_down(mctx *m, ui_code_pos *p)
{
    return vertical(m, p, 1, false);
}

static bool m_up(mctx *m, ui_code_pos *p)
{
    return vertical(m, p, -1, false);
}

static bool m_down_nb(mctx *m, ui_code_pos *p)
{
    return vertical(m, p, 1, true);
}

static bool m_up_nb(mctx *m, ui_code_pos *p)
{
    return vertical(m, p, -1, true);
}

static bool pages(mctx *m, ui_code_pos *p, int dir, int rows)
{
    if (rows < 1)
        rows = 1;
    m->n = rows * (m->has ? m->n : 1);
    return vertical(m, p, dir, false);
}

static bool m_half_down(mctx *m, ui_code_pos *p)
{
    return pages(m, p, 1, m->v->page_rows / 2);
}

static bool m_half_up(mctx *m, ui_code_pos *p)
{
    return pages(m, p, -1, m->v->page_rows / 2);
}

static bool m_page_down(mctx *m, ui_code_pos *p)
{
    return pages(m, p, 1, m->v->page_rows - 2);
}

static bool m_page_up(mctx *m, ui_code_pos *p)
{
    return pages(m, p, -1, m->v->page_rows - 2);
}

static bool is_blank_at(const code_vi *v, ui_code_pos p)
{
    size_t len;
    const char *s = code_buf_line(v->buf, p.line, &len);
    return (size_t)p.col < len && (s[p.col] == ' ' || s[p.col] == '\t');
}

static bool word_fwd(mctx *m, ui_code_pos *p, bool big)
{
    ui_code_pos start = *p;
    code_vi *v = m->v;
    // cw on a non-blank is ce, and stays on the current word's end (vim).
    if (m->op == 'c' && len_of(v, p->line) > 0 && !is_blank_at(v, *p)) {
        m->flags |= M_INCL;
        code_vi__end_word(v->buf, p, m->n, big, true);
        return true;
    }
    code_vi__fwd_word(v->buf, p, m->n, big, m->op != 0);
    return code_buf_cmp(*p, start) != 0;
}

static bool m_w(mctx *m, ui_code_pos *p)
{
    return word_fwd(m, p, false);
}

static bool m_W(mctx *m, ui_code_pos *p)
{
    return word_fwd(m, p, true);
}

static bool m_b(mctx *m, ui_code_pos *p)
{
    return code_vi__bck_word(m->v->buf, p, m->n, false);
}

static bool m_B(mctx *m, ui_code_pos *p)
{
    return code_vi__bck_word(m->v->buf, p, m->n, true);
}

static bool m_e(mctx *m, ui_code_pos *p)
{
    ui_code_pos start = *p;
    code_vi__end_word(m->v->buf, p, m->n, false, false);
    return code_buf_cmp(*p, start) != 0;
}

static bool m_E(mctx *m, ui_code_pos *p)
{
    ui_code_pos start = *p;
    code_vi__end_word(m->v->buf, p, m->n, true, false);
    return code_buf_cmp(*p, start) != 0;
}

static bool m_zero(mctx *m, ui_code_pos *p)
{
    (void)m;
    p->col = 0;
    return true;
}

static bool m_caret(mctx *m, ui_code_pos *p)
{
    p->col = code_vi__first_nonblank(m->v->buf, p->line);
    return true;
}

static bool m_dollar(mctx *m, ui_code_pos *p)
{
    int l = p->line + m->n - 1;
    if (l >= lines(m->v))
        return false;
    *p = P(l, len_of(m->v, l));
    return true;
}

static bool to_line(mctx *m, ui_code_pos *p, int l)
{
    if (l >= lines(m->v))
        l = lines(m->v) - 1;
    if (l < 0)
        l = 0;
    *p = P(l, code_vi__first_nonblank(m->v->buf, l));
    return true;
}

static bool m_G(mctx *m, ui_code_pos *p)
{
    return to_line(m, p, m->has ? m->n - 1 : lines(m->v) - 1);
}

static bool m_gg(mctx *m, ui_code_pos *p)
{
    return to_line(m, p, m->has ? m->n - 1 : 0);
}

static bool search(code_vi *v, const char *pat, bool backward, int count, ui_code_pos *p);

static bool m_n(mctx *m, ui_code_pos *p)
{
    if (m->v->last_search == NULL) {
        msg(m->v, "%s", "No previous search pattern");
        return false;
    }
    return search(m->v, m->v->last_search, m->v->last_backward, m->n, p);
}

static bool m_N(mctx *m, ui_code_pos *p)
{
    if (m->v->last_search == NULL) {
        msg(m->v, "%s", "No previous search pattern");
        return false;
    }
    return search(m->v, m->v->last_search, !m->v->last_backward, m->n, p);
}

// f F t T on the cursor's line: the count-th occurrence of ch. repeat: this is
// ';' or ',', where t and T skip the match next to the cursor (vim without
// cpo-;), so that repeating does not stay put.
static bool find_char(mctx *m, ui_code_pos *p, char kind, uint32_t ch, bool repeat)
{
    if (kind == 0)
        return false;
    size_t len;
    const char *s = code_buf_line(m->v->buf, p->line, &len);
    char u[5] = {0};
    size_t ul = (size_t)utf8_put(ch, u);
    bool fwd = kind == 'f' || kind == 't', till = kind == 't' || kind == 'T';
    size_t i = (size_t)p->col;
    if (repeat && till && m->n == 1) {
        size_t adj = fwd ? ui__utf8_next(s, i) : i > 0 ? ui__utf8_prev(s, i) : i;
        if (adj != i && adj < len && ul <= len - adj && memcmp(s + adj, u, ul) == 0)
            i = adj;
    }
    for (int k = 0; k < m->n; k++) {
        do {
            if (fwd) {
                if (i >= len || (i = ui__utf8_next(s, i)) >= len)
                    return false;
            } else {
                if (i == 0)
                    return false;
                i = ui__utf8_prev(s, i);
            }
        } while (ul > len - i || memcmp(s + i, u, ul) != 0);
    }
    if (till)
        i = fwd ? ui__utf8_prev(s, i) : ui__utf8_next(s, i);
    p->col = (int)i;
    if (fwd)
        m->flags |= M_INCL;
    m->fkind = kind;
    m->fch = ch;
    return true;
}

static bool m_find(mctx *m, ui_code_pos *p)
{
    return find_char(m, p, m->v->pf_kind, m->v->pf_ch, false);
}

static bool m_semi(mctx *m, ui_code_pos *p)
{
    return find_char(m, p, m->v->find_kind, m->v->find_ch, true);
}

static bool m_comma(mctx *m, ui_code_pos *p)
{
    static const char from[] = "fFtT", to[] = "FfTt";
    const char *k = m->v->find_kind != 0 ? strchr(from, m->v->find_kind) : NULL;
    return k != NULL && find_char(m, p, to[k - from], m->v->find_ch, true);
}

static bool m_percent(mctx *m, ui_code_pos *p)
{
    return code_vi__match(m->v->buf, *p, m->v->skip, m->v->skip_user, p);
}

// The motions: the rules (linewise, inclusive, goal column) are data here,
// so the parser and the operators stay generic.
static const struct {
    uint32_t key;
    motion_fn fn;
    unsigned flags;
} motions[] = {
    {'h', m_left, 0},
    {K_LEFT, m_left, 0},
    {K_BS, m_left, 0},
    {'l', m_right, 0},
    {K_RIGHT, m_right, 0},
    {' ', m_right, 0},
    {'j', m_down, M_LINE | M_GOAL},
    {K_DOWN, m_down, M_LINE | M_GOAL},
    {'k', m_up, M_LINE | M_GOAL},
    {K_UP, m_up, M_LINE | M_GOAL},
    {'+', m_down_nb, M_LINE},
    {K_ENTER, m_down_nb, M_LINE},
    {'-', m_up_nb, M_LINE},
    {'w', m_w, 0},
    {'W', m_W, 0},
    {'b', m_b, 0},
    {'B', m_B, 0},
    {'e', m_e, M_INCL},
    {'E', m_E, M_INCL},
    {'0', m_zero, 0},
    {K_HOME, m_zero, 0},
    {'^', m_caret, 0},
    {'$', m_dollar, M_EOL},
    {K_END, m_dollar, M_EOL},
    {'G', m_G, M_LINE},
    {K_GG, m_gg, M_LINE},
    {CTRL('d'), m_half_down, M_LINE | M_GOAL},
    {CTRL('u'), m_half_up, M_LINE | M_GOAL},
    {CTRL('f'), m_page_down, M_LINE | M_GOAL},
    {K_PGDN, m_page_down, M_LINE | M_GOAL},
    {CTRL('b'), m_page_up, M_LINE | M_GOAL},
    {K_PGUP, m_page_up, M_LINE | M_GOAL},
    {'n', m_n, 0},
    {'N', m_N, 0},
    {K_FIND, m_find, 0},
    {';', m_semi, 0},
    {',', m_comma, 0},
    {'%', m_percent, M_INCL},
};

static int find_motion(uint32_t k)
{
    for (size_t i = 0; i < sizeof motions / sizeof motions[0]; i++)
        if (motions[i].key == k)
            return (int)i;
    return -1;
}

static int total_count(const code_vi *v)
{
    long n = (long)(v->count ? v->count : 1) * (v->count2 ? v->count2 : 1);
    return n > COUNT_MAX ? COUNT_MAX : (int)n;
}

static void reset_pending(code_vi *v)
{
    v->count = v->count2 = 0;
    v->op = v->prefix = 0;
}

static void do_motion(code_vi *v, int i)
{
    mctx m = {v, total_count(v), v->count || v->count2, v->op, motions[i].flags, 0, 0};
    ui_code_pos p = v->cursor;
    bool ok = motions[i].fn(&m, &p);
    char op = v->op;
    reset_pending(v);
    if (!ok)
        return;
    if (op != 0) {
        if (op != 'y') {
            rec_begin(v, R_MOTION, m.has ? m.n : 0, op, m.fkind ? K_FIND : motions[i].key, m.fch);
            v->last.fkind = m.fkind;
        }
        op_motion(v, op, p, m.flags & M_LINE, m.flags & M_INCL);
        return;
    }
    v->cursor = p;
    if (m.flags & M_EOL)
        v->goal = INT_MAX;
    v->keep_goal = m.flags & (M_GOAL | M_EOL);
}

// Runs a command as an operator and a motion: x is dl, D is d$...
static void op_key(code_vi *v, char op, uint32_t motion_key)
{
    v->op = op;
    do_motion(v, find_motion(motion_key));
}

// ---- Search -------------------------------------------------------------------------

static bool search(code_vi *v, const char *pat, bool backward, int count, ui_code_pos *p)
{
    ui_code_pos at = *p;
    for (int i = 0; i < count; i++) {
        ui_code_pos from, to, start = backward ? at : after(v, at);
        bool wrapped = false;
        if (code_buf_find(v->buf, pat, start, backward ? CODE_FIND_BACKWARD : 0, &from, &to,
                          &wrapped) <= 0) {
            msg(v, "Pattern not found: %.55s", pat);
            return false;
        }
        if (wrapped)
            msg(v, "%s", backward ? "search hit TOP, continuing at BOTTOM"
                                  : "search hit BOTTOM, continuing at TOP");
        at = from;
    }
    *p = at;
    return true;
}

// ---- Commands -----------------------------------------------------------------------

static void undo(code_vi *v, bool redo, int n)
{
    for (int i = 0; i < n; i++) {
        ui_code_pos a, b;
        int r = redo ? code_buf_redo(v->buf, &a, &b) : code_buf_undo(v->buf, &a, &b);
        if (r <= 0) {
            if (i == 0)
                msg(v, "%s", r < 0 ? "Out of memory"
                                   : redo ? "Already at newest change" : "Already at oldest change");
            break;
        }
        v->changed = true;
        v->cursor = a;
    }
}

// Ctrl+Z/Ctrl+Y in insert or replace mode: the session's group is closed
// first (undo inside an open group would add to the undone step).
static void undo_in_insert(code_vi *v, bool redo)
{
    if (v->group)
        code_buf_group_end(v->buf);
    undo(v, redo, 1);
    v->cursor = code_buf_clamp(v->buf, v->cursor);
    code_buf_group_begin(v->buf);
    v->group = true;
    v->nrep = 0;
}

static void join(code_vi *v, int n)
{
    int joins = (n < 2 ? 2 : n) - 1;
    if (v->cursor.line + joins >= lines(v))
        joins = lines(v) - 1 - v->cursor.line;
    if (joins <= 0)
        return;
    int l = v->cursor.line;
    for (int i = 0; i < joins; i++) {
        size_t len, nlen;
        const char *s = code_buf_line(v->buf, l, &len);
        const char *t = code_buf_line(v->buf, l + 1, &nlen);
        int k = code_vi__first_nonblank(v->buf, l + 1);
        // One space between, unless the next line is blank, this one is empty
        // or ends in a blank, or the next starts with ')' (vim).
        bool space = (size_t)k < nlen && len > 0 && s[len - 1] != ' ' && s[len - 1] != '\t'
                     && t[k] != ')';
        if (!edit(v, P(l, (int)len), P(l + 1, k), space ? " " : "", NULL))
            return;
        v->cursor = P(l, (int)len);
    }
}

static void replace_chars(code_vi *v, uint32_t k, int n)
{
    size_t len;
    const char *s = code_buf_line(v->buf, v->cursor.line, &len);
    size_t end = (size_t)v->cursor.col;
    for (int i = 0; i < n; i++) {
        if (end >= len)
            return;   // fewer characters than the count: nothing (vim)
        end = ui__utf8_next(s, end);
    }
    if (k == K_ENTER) {
        if (edit(v, v->cursor, P(v->cursor.line, (int)end), "\n", NULL))
            v->cursor = P(v->cursor.line + 1, 0);
        return;
    }
    char one[4];
    int cl = utf8_put(k, one);
    char *rep = malloc((size_t)n * (size_t)cl + 1);
    if (rep == NULL) {
        msg(v, "%s", "Out of memory");
        return;
    }
    for (int i = 0; i < n; i++)
        memcpy(rep + i * cl, one, (size_t)cl);
    rep[n * cl] = '\0';
    if (edit(v, v->cursor, P(v->cursor.line, (int)end), rep, NULL))
        v->cursor.col += (n - 1) * cl;
    free(rep);
}

static void open_line(code_vi *v, bool below)
{
    char ind[256];
    int l = v->cursor.line, k = indent_of(v, l, INT_MAX, ind, sizeof ind);
    char text[258];
    if (below) {
        snprintf(text, sizeof text, "\n%s", ind);
        if (!edit(v, P(l, len_of(v, l)), P(l, len_of(v, l)), text, &v->cursor))
            return;
    } else {
        snprintf(text, sizeof text, "%s\n", ind);
        if (!edit(v, P(l, 0), P(l, 0), text, NULL))
            return;
        v->cursor = P(l, k);
    }
    start_insert(v, CODE_VI_INSERT);
}

static char *repeat(const char *s, size_t len, int n)
{
    char *out = malloc(len * (size_t)n + 1);
    if (out == NULL)
        return NULL;
    for (int i = 0; i < n; i++)
        memcpy(out + len * (size_t)i, s, len);
    out[len * (size_t)n] = '\0';
    return out;
}

static void put(code_vi *v, bool before, int n)
{
    bool lw = v->reg_linewise;
    char *own = v->paste != NULL ? v->paste(v->user, &lw) : NULL;
    const char *text = own != NULL ? own : v->reg;
    if (own == NULL)
        lw = v->reg_linewise;
    if (text == NULL || *text == '\0') {
        msg(v, "%s", "Nothing to put");
        free(own);
        return;
    }
    size_t len = strlen(text);
    int l = v->cursor.line;
    if (lw) {
        if (text[len - 1] == '\n')
            len--;   // one '\n' per line is added back below
        char *one = malloc(len + 2);
        if (one == NULL)
            goto oom;
        memcpy(one, text, len);
        one[len] = '\n';
        one[len + 1] = '\0';
        char *all = repeat(one, len + 1, n);
        free(one);
        if (all == NULL)
            goto oom;
        size_t alen = strlen(all);
        bool ok;
        if (before) {
            ok = edit(v, P(l, 0), P(l, 0), all, NULL);
        } else {   // "\n" + the lines without their last '\n', at this line's end
            memmove(all + 1, all, alen - 1);
            all[0] = '\n';
            ok = edit(v, P(l, len_of(v, l)), P(l, len_of(v, l)), all, NULL);
            l++;
        }
        free(all);
        if (ok)
            v->cursor = P(l, code_vi__first_nonblank(v->buf, l));
    } else {
        char *all = repeat(text, len, n);
        if (all == NULL)
            goto oom;
        ui_code_pos at = v->cursor, end;
        if (!before && len_of(v, l) > 0)
            at = after(v, at);
        if (edit(v, at, at, all, &end))
            v->cursor = strchr(all, '\n') != NULL ? at : code_buf_prev(v->buf, end);
        free(all);
    }
    free(own);
    return;
oom:
    msg(v, "%s", "Out of memory");
    free(own);
}

// ---- Command line -------------------------------------------------------------------

static void open_cmdline(code_vi *v, char c)
{
    v->cmd_from = visual(v) && c != ':' ? v->mode : CODE_VI_NORMAL;
    if (c == ':' && visual(v))
        v->anchor = v->cursor;
    v->mode = CODE_VI_CMDLINE;
    v->cmdline[0] = c;
    v->cmdline[1] = '\0';
    v->cmd_cursor = 1;
}

static void close_cmdline(code_vi *v)
{
    v->mode = v->cmd_from;
    v->cmdline[0] = '\0';
    v->cmd_cursor = 0;
    v->cmd_op = 0;
}

static void run_colon(code_vi *v, char *cmd)
{
    while (*cmd == ' ')
        cmd++;
    size_t n = strlen(cmd);
    while (n > 0 && cmd[n - 1] == ' ')
        cmd[--n] = '\0';
    if (n == 0)
        return;
    if (strspn(cmd, "0123456789") == n || strcmp(cmd, "$") == 0) {
        long l = cmd[0] == '$' ? lines(v) : strtol(cmd, NULL, 10);
        if (l < 1)
            l = 1;
        if (l > lines(v))
            l = lines(v);
        v->cursor = P((int)l - 1, code_vi__first_nonblank(v->buf, (int)l - 1));
        return;
    }
    if (v->command != NULL)
        v->command(v->user, cmd);
    else
        msg(v, "Not an editor command: %.50s", cmd);
}

static void run_cmdline(code_vi *v)
{
    char line[sizeof v->cmdline];
    memcpy(line, v->cmdline, sizeof line);
    char op = v->cmd_op;
    int count = v->cmd_count;
    close_cmdline(v);
    if (line[0] == ':') {
        code_buf_group_begin(v->buf);
        run_colon(v, line + 1);
        code_buf_group_end(v->buf);
        return;
    }
    bool backward = line[0] == '?';
    if (line[1] != '\0') {
        char *p = strdup(line + 1);
        if (p == NULL) {
            msg(v, "%s", "Out of memory");
            return;
        }
        free(v->last_search);
        v->last_search = p;
    } else if (v->last_search == NULL) {
        msg(v, "%s", "No previous search pattern");
        return;
    }
    v->last_backward = backward;
    ui_code_pos p = v->cursor;
    if (!search(v, v->last_search, backward, count, &p))
        return;
    if (op != 0) {
        code_buf_group_begin(v->buf);
        op_motion(v, op, p, false, false);
        if (!v->group)
            code_buf_group_end(v->buf);
    } else {
        v->cursor = p;
    }
}

static int cmdline_key(code_vi *v, uint32_t k)
{
    char *s = v->cmdline;
    size_t len = strlen(s);
    switch (k) {
    case K_ESC:
        close_cmdline(v);
        break;
    case K_ENTER:
        run_cmdline(v);
        break;
    case K_BS:
        if (len <= 1) {
            close_cmdline(v);
        } else if (v->cmd_cursor > 1) {
            size_t p = ui__utf8_prev(s, (size_t)v->cmd_cursor);
            memmove(s + p, s + v->cmd_cursor, len - (size_t)v->cmd_cursor + 1);
            v->cmd_cursor = (int)p;
        }
        break;
    case K_DEL:
        if ((size_t)v->cmd_cursor < len) {
            size_t e = ui__utf8_next(s, (size_t)v->cmd_cursor);
            memmove(s + v->cmd_cursor, s + e, len - e + 1);
        }
        break;
    case K_LEFT:
        if (v->cmd_cursor > 1)
            v->cmd_cursor = (int)ui__utf8_prev(s, (size_t)v->cmd_cursor);
        break;
    case K_RIGHT:
        if ((size_t)v->cmd_cursor < len)
            v->cmd_cursor = (int)ui__utf8_next(s, (size_t)v->cmd_cursor);
        break;
    case K_HOME:
        v->cmd_cursor = 1;
        break;
    case K_END:
        v->cmd_cursor = (int)len;
        break;
    default:
        if (k < 0x110000) {
            char u[4];
            int n = utf8_put(k, u);
            if (len + (size_t)n < sizeof v->cmdline) {
                memmove(s + v->cmd_cursor + n, s + v->cmd_cursor, len - (size_t)v->cmd_cursor + 1);
                memcpy(s + v->cmd_cursor, u, (size_t)n);
                v->cmd_cursor += n;
            }
        }
        break;   // other keys (Tab, arrows up and down) do nothing here
    }
    return 1;
}

// ---- Insert and replace modes -------------------------------------------------------

static void leave_insert(code_vi *v)
{
    if (v->group) {
        code_buf_group_end(v->buf);
        v->group = false;
    }
    v->mode = CODE_VI_NORMAL;
    v->nrep = 0;
    v->rec_ins = false;
    if (v->cursor.col > 0)
        v->cursor = code_buf_prev(v->buf, v->cursor);
}

static void insert_text(code_vi *v, const char *s)
{
    edit(v, v->cursor, v->cursor, s, &v->cursor);
}

static void insert_tab(code_vi *v)
{
    if (!v->spaces) {
        insert_text(v, "\t");
        return;
    }
    int n = v->tab_width - code_vi__cell(v->buf, v->tab_width, v->cursor) % v->tab_width;
    char sp[17];
    memset(sp, ' ', (size_t)n);
    sp[n] = '\0';
    insert_text(v, sp);
}

static void insert_newline(code_vi *v)
{
    char text[258];
    text[0] = '\n';
    indent_of(v, v->cursor.line, v->cursor.col, text + 1, sizeof text - 1);
    insert_text(v, text);
}

static int insert_key(code_vi *v, uint32_t k)
{
    ui_code_pos c = v->cursor;
    rec_key(v, k);
    switch (k) {
    case K_ESC:
        leave_insert(v);
        return 1;
    case CTRL('z'):
    case CTRL('y'):
        undo_in_insert(v, k == CTRL('y'));
        return 1;
    case K_ENTER:
        insert_newline(v);
        return 1;
    case K_TAB:
        insert_tab(v);
        return 1;
    case K_BS:
        if (c.line > 0 || c.col > 0) {
            ui_code_pos a = code_buf_prev(v->buf, c);
            if (edit(v, a, c, "", NULL))
                v->cursor = a;
        }
        return 1;
    case K_DEL:
        edit(v, c, after(v, c), "", NULL);
        return 1;
    }
    if (k >= 0x110000) {   // the host's (arrows, Home, End, PgUp, PgDn, other Ctrl keys) move the cursor: what was typed so far is not repeated
        if (v->rec_ins && !v->replaying)
            v->last.nins = 0;
        return 0;
    }
    char u[5] = {0};
    utf8_put(k, u);
    insert_text(v, u);
    return 1;
}

static bool push_rep(code_vi *v, char kind, const char *orig, size_t n)
{
    if (v->nrep == v->caprep) {
        int cap = v->caprep ? v->caprep * 2 : 32;
        code_vi_replaced *r = realloc(v->rep, (size_t)cap * sizeof *r);
        if (r == NULL)
            return false;
        v->rep = r;
        v->caprep = cap;
    }
    code_vi_replaced *e = &v->rep[v->nrep++];
    e->kind = kind;
    memcpy(e->orig, orig, n);
    e->orig[n] = '\0';
    return true;
}

static void replace_type(code_vi *v, uint32_t k)
{
    size_t len;
    const char *s = code_buf_line(v->buf, v->cursor.line, &len);
    char u[5] = {0};
    if (k == K_ENTER) {
        if (push_rep(v, 'n', "", 0))
            insert_text(v, "\n");
        return;
    }
    utf8_put(k, u);
    if ((size_t)v->cursor.col >= len) {
        if (push_rep(v, 'a', "", 0))
            insert_text(v, u);
        return;
    }
    size_t e = ui__utf8_next(s, (size_t)v->cursor.col);
    if (!push_rep(v, 'r', s + v->cursor.col, e - (size_t)v->cursor.col)) {
        msg(v, "%s", "Out of memory");
        return;
    }
    edit(v, v->cursor, P(v->cursor.line, (int)e), u, &v->cursor);
}

// Backspace in replace mode: undoes the last key typed over, or only moves
// left past what was there before the session.
static void replace_back(code_vi *v)
{
    ui_code_pos c = v->cursor;
    if (v->nrep == 0) {
        if (c.col > 0)
            v->cursor = code_buf_prev(v->buf, c);
        return;
    }
    code_vi_replaced *e = &v->rep[--v->nrep];
    ui_code_pos a = code_buf_prev(v->buf, c);
    if (edit(v, a, c, e->kind == 'r' ? e->orig : "", NULL))
        v->cursor = a;
}

static int replace_key(code_vi *v, uint32_t k)
{
    rec_key(v, k);
    switch (k) {
    case K_ESC:
        leave_insert(v);
        return 1;
    case CTRL('z'):
    case CTRL('y'):
        undo_in_insert(v, k == CTRL('y'));
        return 1;
    case K_BS:
        replace_back(v);
        return 1;
    case K_ENTER:
        replace_type(v, k);
        return 1;
    }
    if (k >= 0x110000) {
        if (v->rec_ins && !v->replaying)
            v->last.nins = 0;
        v->nrep = 0;   // the host moves the cursor: what was typed over is forgotten
        return 0;
    }
    replace_type(v, k);
    return 1;
}

// ---- Normal and visual modes --------------------------------------------------------

static void visual_op(code_vi *v, char op)
{
    range r = {pmin(v->anchor, v->cursor), code_buf_cmp(v->anchor, v->cursor) <= 0 ? v->cursor : v->anchor,
               v->mode == CODE_VI_VISUAL_LINE || op == '>' || op == '<', {0, 0}};
    r.start = r.a;
    if (op != 'y' && !v->replaying) {   // '.' repeats it over the same number of lines or characters
        rec_begin(v, R_VISUAL, v->count || v->count2 ? total_count(v) : 0, op, 0, 0);
        v->last.vline = v->mode == CODE_VI_VISUAL_LINE;
        v->last.vlines = r.b.line - r.a.line + 1;
        size_t len;
        const char *s = code_buf_line(v->buf, r.b.line, &len);
        size_t i = r.a.line == r.b.line ? (size_t)r.a.col : 0;
        int n = 1;
        for (; s != NULL && i < (size_t)r.b.col; i = ui__utf8_next(s, i))
            n++;
        v->last.vchars = n;
    }
    if (!r.linewise)
        r.b = after(v, r.b);
    int times = total_count(v);
    reset_pending(v);
    v->mode = CODE_VI_NORMAL;
    do_op(v, op, r, times);
}

// dd, cc, yy, >>, <<: n lines from the cursor.
static void line_op(code_vi *v, char op, int n)
{
    int last = v->cursor.line + n - 1;
    if (last >= lines(v))
        last = lines(v) - 1;
    do_op(v, op, (range){v->cursor, P(last, 0), true, v->cursor}, 1);
}

// An operator over a text object's range [a, e).
static void apply_obj(code_vi *v, char op, ui_code_pos a, ui_code_pos e)
{
    range r = {a, e, false, a};
    if (op == '>' || op == '<') {
        r.linewise = true;
        r.b = P(e.line - (e.col == 0 && e.line > a.line), 0);
    } else if (op == 'd' && e.line > a.line && a.col <= code_vi__first_nonblank(v->buf, a.line)) {
        // vim: a multi-line delete from the indent to a line end is linewise
        size_t len;
        const char *s = code_buf_line(v->buf, e.line, &len);
        size_t i = (size_t)e.col;
        while (i < len && (s[i] == ' ' || s[i] == '\t'))
            i++;
        if (i >= len) {
            r.linewise = true;
            r.b = P(e.line, 0);
        }
    }
    if (!r.linewise && code_buf_cmp(a, e) == 0) {   // empty: only c does something
        if (op == 'c') {
            v->cursor = a;
            start_insert(v, CODE_VI_INSERT);
        }
        return;
    }
    do_op(v, op, r, 1);
}

// The key after i or a: select the object (visual) or run the pending operator on it.
static void textobj_key(code_vi *v, bool around, uint32_t k)
{
    int n = total_count(v), cnt = v->count || v->count2 ? n : 0;
    char op = v->op;
    reset_pending(v);
    ui_code_pos a, e;
    if (!code_vi__textobj(v->buf, v->cursor, k, around, n, v->skip, v->skip_user, &a, &e))
        return;
    if (visual(v)) {
        if (code_buf_cmp(a, e) < 0) {
            v->anchor = a;
            v->cursor = code_buf_prev(v->buf, e);
        }
        return;
    }
    if (op != 'y')
        rec_begin(v, R_TEXTOBJ, cnt, op, k, around ? 'a' : 'i');
    apply_obj(v, op, a, e);
}

// '.' of a visual operator: the same number of lines or characters from the cursor.
static void replay_visual(code_vi *v)
{
    code_vi_change *c = &v->last;
    int last = v->cursor.line + c->vlines - 1;
    if (last >= lines(v))
        last = lines(v) - 1;
    ui_code_pos t = v->cursor;
    v->anchor = v->cursor;
    if (c->vline) {
        t.line = last;
    } else {
        if (c->vlines > 1)
            t = P(last, 0);
        size_t len;
        const char *s = code_buf_line(v->buf, t.line, &len);
        size_t i = (size_t)t.col;
        for (int k = 1; k < c->vchars && i < len; k++) {
            size_t nx = ui__utf8_next(s, i);
            if (nx >= len)
                break;
            i = nx;
        }
        t.col = (int)i;
    }
    v->cursor = t;
    v->mode = c->vline ? CODE_VI_VISUAL_LINE : CODE_VI_VISUAL;
    visual_op(v, c->op);
}

static bool command(code_vi *v, uint32_t k);

// '.': runs the last change again through the same functions, with a new
// count if one was typed, then types its recorded insert keys. The whole
// repeat is one undo step: the group begun for this key stays open until the
// session is left (leave_insert is called with the group already released,
// so code_vi_key closes it).
static void repeat_last(code_vi *v, int newcount)
{
    code_vi_change *c = &v->last;
    if (c->kind == R_NONE)
        return;
    if (newcount)
        c->count = newcount;
    int n = c->count;
    v->replaying = true;
    reset_pending(v);
    v->count = n;
    switch (c->kind) {
    case R_MOTION:
        v->op = c->op;
        if (c->fkind) {
            v->find_kind = v->pf_kind = c->fkind;
            v->find_ch = v->pf_ch = c->arg;
        }
        do_motion(v, find_motion(c->key));
        break;
    case R_LINES:
        reset_pending(v);
        line_op(v, c->op, n ? n : 1);
        break;
    case R_TEXTOBJ:
        v->op = c->op;
        textobj_key(v, c->arg == 'a', c->key);
        break;
    case R_CMD:
        if (c->key == 'r')
            replace_chars(v, c->arg, n ? n : 1);
        else
            command(v, c->key);
        break;
    case R_VISUAL:
        replay_visual(v);
        break;
    }
    reset_pending(v);
    if (v->mode == CODE_VI_INSERT || v->mode == CODE_VI_REPLACE) {
        for (int i = 0; i < c->nins; i++) {
            if (v->mode == CODE_VI_REPLACE)
                replace_key(v, c->ins[i]);
            else
                insert_key(v, c->ins[i]);
        }
        v->group = false;
        leave_insert(v);
    }
    v->replaying = false;
}

static void enter_visual(code_vi *v, code_vi_mode m)
{
    if (v->mode == m) {
        v->mode = CODE_VI_NORMAL;
        return;
    }
    if (!visual(v))
        v->anchor = v->cursor;
    v->mode = m;
}

// The commands other than motions and operators; false: not a command.
static bool command(code_vi *v, uint32_t k)
{
    int n = total_count(v);
    ui_code_pos *c = &v->cursor;
    if (k < 0x80 && strchr("JiaIAoORpPS", (int)k) != NULL)
        rec_begin(v, R_CMD, v->count, 0, k, 0);
    switch (k) {
    case '.':
        repeat_last(v, v->count);
        break;
    case 'x':
    case K_DEL:
        op_key(v, 'd', 'l');
        return true;
    case 'X':
        op_key(v, 'd', 'h');
        return true;
    case 'D':
        op_key(v, 'd', '$');
        return true;
    case 'C':
        op_key(v, 'c', '$');
        return true;
    case 's':
        if (len_of(v, c->line) == 0) {   // nothing to change: just insert
            reset_pending(v);
            rec_begin(v, R_CMD, 0, 'c', 's', 0);
            start_insert(v, CODE_VI_INSERT);
        } else {
            op_key(v, 'c', 'l');
        }
        return true;
    case 'S':
        do_op(v, 'c', (range){*c, P(c->line + n - 1 < lines(v) ? c->line + n - 1 : lines(v) - 1, 0), true, *c}, 1);
        break;
    case 'J':
        join(v, n);
        break;
    case 'i':
        start_insert(v, CODE_VI_INSERT);
        break;
    case 'a':
        if (len_of(v, c->line) > 0)
            *c = after(v, *c);
        start_insert(v, CODE_VI_INSERT);
        break;
    case 'I':
        c->col = code_vi__first_nonblank(v->buf, c->line);
        start_insert(v, CODE_VI_INSERT);
        break;
    case 'A':
        c->col = len_of(v, c->line);
        start_insert(v, CODE_VI_INSERT);
        break;
    case 'o':
    case 'O':
        open_line(v, k == 'o');
        break;
    case 'R':
        start_insert(v, CODE_VI_REPLACE);
        break;
    case 'p':
    case 'P':
        put(v, k == 'P', n);
        break;
    case 'u':
    case CTRL('z'):
        undo(v, false, n);
        break;
    case CTRL('r'):
    case CTRL('y'):
        undo(v, true, n);
        break;
    case 'v':
        enter_visual(v, CODE_VI_VISUAL);
        break;
    case 'V':
        enter_visual(v, CODE_VI_VISUAL_LINE);
        break;
    case 'r':
        v->prefix = 'r';
        return true;   // keeps the count
    case ':':
        reset_pending(v);
        open_cmdline(v, ':');
        return true;
    default:
        return false;
    }
    reset_pending(v);
    return true;
}

static int normal_key(code_vi *v, uint32_t k)
{
    if (v->prefix == 'r') {
        int n = total_count(v), cnt = v->count;
        reset_pending(v);
        if (k < 0x110000 || k == K_ENTER) {
            rec_begin(v, R_CMD, cnt, 0, 'r', k);
            replace_chars(v, k, n);
        }
        return 1;
    }
    if (v->prefix == 'f' || v->prefix == 'F' || v->prefix == 't' || v->prefix == 'T') {
        char kind = v->prefix;
        v->prefix = 0;
        if (k < 0x110000) {
            v->find_kind = v->pf_kind = kind;
            v->find_ch = v->pf_ch = k;
            do_motion(v, find_motion(K_FIND));
        } else {
            reset_pending(v);
        }
        return 1;
    }
    if (v->prefix == 'i' || v->prefix == 'a') {
        bool around = v->prefix == 'a';
        v->prefix = 0;
        if (k < 0x110000)
            textobj_key(v, around, k);
        else
            reset_pending(v);
        return 1;
    }
    if (v->prefix == 'g') {
        v->prefix = 0;
        if (k == 'g')
            do_motion(v, find_motion(K_GG));
        else
            reset_pending(v);
        return 1;
    }
    if ((k >= '1' && k <= '9') || (k == '0' && (v->op ? v->count2 : v->count) > 0)) {
        int *cnt = v->op ? &v->count2 : &v->count;
        if (*cnt < COUNT_MAX)
            *cnt = *cnt * 10 + (int)(k - '0');
        return 1;
    }
    if (k == K_ESC) {
        if (visual(v) && !v->op && !v->count)
            v->mode = CODE_VI_NORMAL;
        reset_pending(v);
        return 1;
    }
    if (k == 'f' || k == 'F' || k == 't' || k == 'T' || ((k == 'i' || k == 'a') && (v->op || visual(v)))) {
        v->prefix = (char)k;
        return 1;
    }
    int m = find_motion(k);
    if (m >= 0) {
        do_motion(v, m);
        return 1;
    }
    if (k == 'g') {
        v->prefix = 'g';
        return 1;
    }
    if (k == '/' || k == '?') {
        v->cmd_op = v->op;
        v->cmd_count = total_count(v);
        reset_pending(v);
        open_cmdline(v, (char)k);
        return 1;
    }
    if (visual(v)) {
        if (k < 0x80 && strchr("dcy<>x", (int)k) != NULL) {
            visual_op(v, k == 'x' ? 'd' : (char)k);
        } else if (k == 'o') {
            ui_code_pos t = v->anchor;
            v->anchor = v->cursor;
            v->cursor = t;
        } else if (k == 'v' || k == 'V' || k == ':' || k == CTRL('z') || k == CTRL('r') || k == CTRL('y')) {
            if (k == CTRL('z') || k == CTRL('r') || k == CTRL('y'))
                v->mode = CODE_VI_NORMAL;
            command(v, k);
        } else if (k >= 0x110000) {
            return 0;
        }
        reset_pending(v);
        return 1;
    }
    if (k < 0x80 && strchr("dcy<>", (int)k) != NULL) {
        if (v->op == (char)k) {   // dd, cc, yy, >>, <<: count lines from the cursor
            int n = total_count(v), cnt = v->count || v->count2 ? n : 0;
            reset_pending(v);
            if (k != 'y')
                rec_begin(v, R_LINES, cnt, (char)k, 0, 0);
            line_op(v, (char)k, n);
        } else if (v->op) {
            reset_pending(v);
        } else {
            v->op = (char)k;
        }
        return 1;
    }
    if (v->op) {   // an operator and a key that is no motion: cancel
        reset_pending(v);
        return 1;
    }
    if (command(v, k))
        return 1;
    reset_pending(v);
    return k < 0x110000 ? 1 : 0;   // unknown characters are swallowed, other keys are the host's
}

// ---- Entry points -------------------------------------------------------------------

void code_vi_init(code_vi *v)
{
    memset(v, 0, sizeof *v);
    v->mode = CODE_VI_NORMAL;
    v->tab_width = 4;
    v->spaces = true;
    v->page_rows = 25;
}

void code_vi_free(code_vi *v)
{
    if (v->group && v->buf != NULL)
        code_buf_group_end(v->buf);
    free(v->reg);
    free(v->last_search);
    free(v->rep);
    free(v->last.ins);
    v->last.ins = NULL;
    v->last.nins = v->last.capins = 0;
    v->reg = v->last_search = NULL;
    v->rep = NULL;
    v->group = false;
}

static uint32_t normalize(int hid, unsigned mods, uint32_t ch)
{
    if (mods & (UI_MOD_ALT | UI_MOD_SUPER))
        return 0;
    if (mods & UI_MOD_CTRL) {
        if (mods & UI_MOD_SHIFT)
            return 0;
        if (hid >= HID_A && hid <= HID_Z)
            return CTRL('a' + (hid - HID_A));
        return hid == HID_LBRACKET ? K_ESC : 0;
    }
    switch (hid) {
    case HID_ESC:
        return K_ESC;
    case HID_ENTER:
    case HID_KP_ENTER:
        return K_ENTER;
    case HID_BACKSPACE:
        return K_BS;
    case HID_DELETE:
        return K_DEL;
    case HID_TAB:
        return mods & UI_MOD_SHIFT ? 0 : K_TAB;
    case HID_LEFT:
        return K_LEFT;
    case HID_RIGHT:
        return K_RIGHT;
    case HID_UP:
        return K_UP;
    case HID_DOWN:
        return K_DOWN;
    case HID_HOME:
        return K_HOME;
    case HID_END:
        return K_END;
    case HID_PAGEUP:
        return K_PGUP;
    case HID_PAGEDOWN:
        return K_PGDN;
    }
    if (ch >= 0x20 && ch != 0x7F && !(ch >= 0x80 && ch < 0xA0) && ch < 0x110000)
        return ch;
    return 0;
}

int code_vi_key(code_vi *v, int hid, unsigned mods, uint32_t ch)
{
    uint32_t k = normalize(hid, mods, ch);
    v->changed = false;
    v->message[0] = '\0';
    if (v->tab_width < 1 || v->tab_width > 16)
        v->tab_width = 4;
    bool normalish = v->mode != CODE_VI_INSERT && v->mode != CODE_VI_REPLACE && v->mode != CODE_VI_CMDLINE;
    v->cursor = normalish ? code_vi__last_char(v->buf, v->cursor) : code_buf_clamp(v->buf, v->cursor);
    if (!selecting(v))
        v->anchor = v->cursor;
    v->anchor = code_buf_clamp(v->buf, v->anchor);
    if (code_buf_cmp(v->cursor, v->seen) != 0)   // the host moved it: the goal follows
        v->goal = code_vi__cell(v->buf, v->tab_width, v->cursor);
    if (k == 0)
        return 0;
    int done;
    v->keep_goal = false;
    switch (v->mode) {
    case CODE_VI_INSERT:
        done = insert_key(v, k);
        break;
    case CODE_VI_REPLACE:
        done = replace_key(v, k);
        break;
    case CODE_VI_CMDLINE:
        done = cmdline_key(v, k);
        break;
    default:
        if (v->mode == CODE_VI_PENDING)
            v->mode = CODE_VI_NORMAL;
        code_buf_group_begin(v->buf);   // one undo step per command; insert sessions keep it open
        done = normal_key(v, k);
        if (!v->group)
            code_buf_group_end(v->buf);
        break;
    }
    // After the key: the cursor rests on a character outside insert and
    // replace modes, the anchor follows it outside visual, the mode shows a
    // pending command.
    if (v->mode == CODE_VI_NORMAL || visual(v))
        v->cursor = code_vi__last_char(v->buf, v->cursor);
    else
        v->cursor = code_buf_clamp(v->buf, v->cursor);
    if (!selecting(v))
        v->anchor = v->cursor;
    if (v->mode == CODE_VI_NORMAL && (v->op || v->prefix || v->count || v->count2))
        v->mode = CODE_VI_PENDING;
    if (!v->keep_goal && done)
        v->goal = code_vi__cell(v->buf, v->tab_width, v->cursor);
    v->seen = v->cursor;
    return done;
}
