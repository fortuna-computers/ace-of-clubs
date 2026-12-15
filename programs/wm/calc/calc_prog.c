// The Programmer calculator engine: see calc_prog.h.
#include "calc_prog.h"

#include <stdio.h>
#include <string.h>

#include "calc_keys.h"

enum { TOK_NUM, TOK_OP, TOK_NOT, TOK_LP, TOK_RP };

// ---- Values --------------------------------------------------------------------

static uint64_t mask_of(const calc_prog *c)
{
    return c->bits == 64 ? UINT64_MAX : ((uint64_t)1 << c->bits) - 1;
}

static int64_t sext(const calc_prog *c, uint64_t v)
{
    if (c->bits < 64 && (v >> (c->bits - 1) & 1))
        v |= ~mask_of(c);
    return (int64_t)v;
}

static bool negative(const calc_prog *c, uint64_t v)
{
    return c->is_signed && (v >> (c->bits - 1) & 1);
}

void calc_prog_init(calc_prog *c)
{
    memset(c, 0, sizeof *c);
    c->bits = 64;
    c->is_signed = true;
    c->base = 10;
}

// ---- Rendering -------------------------------------------------------------------

static const char DIGITS[] = "0123456789ABCDEF";

// v in base, no grouping, no sign handling (the pattern): returns the length.
static size_t render_pattern(uint64_t v, int base, char *out)
{
    char rev[65];
    size_t n = 0;
    do {
        rev[n++] = DIGITS[v % (unsigned)base];
        v /= (unsigned)base;
    } while (v != 0);
    for (size_t i = 0; i < n; i++)
        out[i] = rev[n - 1 - i];
    out[n] = '\0';
    return n;
}

// The value as text in base; group: BIN nibbles separated by spaces.
static void render(const calc_prog *c, uint64_t v, int base, bool group, char *out, size_t cap)
{
    char tmp[96];
    size_t n = 0;
    if (base == 10 && negative(c, v)) {
        tmp[n++] = '-';
        v = (0 - v) & mask_of(c);        // the magnitude (the width's minimum maps to itself)
    }
    char digits[65];
    size_t nd = render_pattern(v, base, digits);
    if (base == 2 && group) {
        for (size_t i = 0; i < nd; i++) {
            if (i > 0 && (nd - i) % 4 == 0)
                tmp[n++] = ' ';
            tmp[n++] = digits[i];
        }
    } else {
        memcpy(tmp + n, digits, nd);
        n += nd;
    }
    tmp[n] = '\0';
    if (cap == 0)
        return;
    if (n >= cap)
        n = cap - 1;
    memcpy(out, tmp, n);
    out[n] = '\0';
}

void calc_prog_text(const calc_prog *c, int base, char *buf, size_t n)
{
    render(c, c->cur, base, true, buf, n);
}

const char *calc_prog_display(const calc_prog *c)
{
    calc_prog *m = (calc_prog *)c;      // the text is kept in the struct, not part of its value
    if (c->error)
        return "Error";
    render(c, c->cur, c->base, true, m->disp, sizeof m->disp);
    return c->disp;
}

static const char *op_name(int op)
{
    switch (op) {
    case CK_AND: return "AND";
    case CK_OR: return "OR";
    case CK_XOR: return "XOR";
    case CK_SHL: return "<<";
    case CK_SHR: return ">>";
    default: return NULL;
    }
}

const char *calc_prog_expr(const calc_prog *c)
{
    calc_prog *m = (calc_prog *)c;
    char *e = m->expr;
    size_t cap = sizeof m->expr;
    size_t len = 0;
    e[0] = '\0';
    for (int i = 0; i < c->ntoks; i++) {
        char piece[72];
        const calc_tok *t = &c->toks[i];
        switch (t->kind) {
        case TOK_NUM: render(c, t->val, c->base, false, piece, sizeof piece); break;
        case TOK_NOT: strcpy(piece, "NOT"); break;
        case TOK_LP: strcpy(piece, "("); break;
        case TOK_RP: strcpy(piece, ")"); break;
        default: {
            const char *name = op_name(t->op);
            if (name != NULL)
                strcpy(piece, name);
            else
                snprintf(piece, sizeof piece, "%c", t->op);
        }
        }
        size_t need = strlen(piece) + (len > 0 ? 1 : 0);
        if (len + need >= cap) {        // drop the head: the end is what matters
            size_t drop = len + need - (cap - 1);
            if (drop > len)
                drop = len;
            memmove(e, e + drop, len - drop + 1);
            len -= drop;
        }
        if (len > 0)
            e[len++] = ' ';
        memcpy(e + len, piece, strlen(piece) + 1);
        len += strlen(piece);
    }
    return c->expr;
}

// ---- Evaluation ------------------------------------------------------------------

typedef struct {
    const calc_prog *c;
    int pos;
    bool fail;
} parser;

static uint64_t parse_or(parser *p);

static uint64_t parse_primary(parser *p)
{
    const calc_prog *c = p->c;
    if (p->pos >= c->ntoks) {
        p->fail = true;
        return 0;
    }
    const calc_tok *t = &c->toks[p->pos];
    if (t->kind == TOK_NUM) {
        p->pos++;
        return t->val;
    }
    if (t->kind == TOK_LP) {
        p->pos++;
        uint64_t v = parse_or(p);
        if (p->pos < c->ntoks && c->toks[p->pos].kind == TOK_RP)
            p->pos++;                   // a missing ")" at the end is closed implicitly
        return v;
    }
    p->fail = true;
    return 0;
}

static uint64_t parse_unary(parser *p)
{
    if (p->pos < p->c->ntoks && p->c->toks[p->pos].kind == TOK_NOT) {
        p->pos++;
        return ~parse_unary(p) & mask_of(p->c);
    }
    return parse_primary(p);
}

static bool is_op(const parser *p, const char *ops)
{
    if (p->pos >= p->c->ntoks || p->c->toks[p->pos].kind != TOK_OP)
        return false;
    return strchr(ops, p->c->toks[p->pos].op) != NULL;
}

static uint64_t divide(const calc_prog *c, uint64_t a, uint64_t b, bool remainder, bool *fail)
{
    uint64_t m = mask_of(c);
    if (b == 0) {
        *fail = true;
        return 0;
    }
    if (!c->is_signed)
        return remainder ? a % b : a / b;
    int64_t sa = sext(c, a), sb = sext(c, b);
    if (sb == -1)                       // INT_MIN / -1 wraps, with no overflow trap
        return remainder ? 0 : (0 - a) & m;
    return (uint64_t)(remainder ? sa % sb : sa / sb) & m;
}

static uint64_t parse_mul(parser *p)
{
    uint64_t a = parse_unary(p);
    while (!p->fail && is_op(p, "*/%")) {
        int op = p->c->toks[p->pos++].op;
        uint64_t b = parse_unary(p);
        if (op == CK_MUL)
            a = a * b & mask_of(p->c);
        else
            a = divide(p->c, a, b, op == CK_PCT, &p->fail);
    }
    return a;
}

static uint64_t parse_add(parser *p)
{
    uint64_t a = parse_mul(p);
    while (!p->fail && is_op(p, "+-")) {
        int op = p->c->toks[p->pos++].op;
        uint64_t b = parse_mul(p);
        a = (op == CK_ADD ? a + b : a - b) & mask_of(p->c);
    }
    return a;
}

static uint64_t shift(const calc_prog *c, uint64_t a, uint64_t count, bool left)
{
    uint64_t m = mask_of(c);
    if (left)
        return count >= (uint64_t)c->bits ? 0 : (a << count) & m;
    if (!c->is_signed)
        return count >= (uint64_t)c->bits ? 0 : a >> count;
    int64_t s = sext(c, a);
    if (count >= (uint64_t)c->bits)
        return s < 0 ? m : 0;
    return (uint64_t)(s >> count) & m;
}

static uint64_t parse_shift(parser *p)
{
    uint64_t a = parse_add(p);
    while (!p->fail && is_op(p, "<>")) {
        int op = p->c->toks[p->pos++].op;
        uint64_t b = parse_add(p);
        a = shift(p->c, a, b, op == CK_SHL);
    }
    return a;
}

static uint64_t parse_and(parser *p)
{
    uint64_t a = parse_shift(p);
    while (!p->fail && is_op(p, "&")) {
        p->pos++;
        a &= parse_shift(p);
    }
    return a;
}

static uint64_t parse_xor(parser *p)
{
    uint64_t a = parse_and(p);
    while (!p->fail && is_op(p, "^")) {
        p->pos++;
        a ^= parse_and(p);
    }
    return a;
}

static uint64_t parse_or(parser *p)
{
    uint64_t a = parse_xor(p);
    while (!p->fail && is_op(p, "|")) {
        p->pos++;
        a |= parse_xor(p);
    }
    return a;
}

// Evaluate the tokens: false on a division by zero or a malformed expression.
static bool evaluate(const calc_prog *c, uint64_t *out)
{
    parser p = { .c = c };
    uint64_t v = parse_or(&p);
    if (p.fail || p.pos != c->ntoks)
        return false;
    *out = v & mask_of(c);
    return true;
}

// ---- Keys ------------------------------------------------------------------------

static const calc_tok *last_tok(const calc_prog *c)
{
    return c->ntoks > 0 ? &c->toks[c->ntoks - 1] : NULL;
}

static bool last_is(const calc_prog *c, int kind)
{
    const calc_tok *t = last_tok(c);
    return t != NULL && t->kind == kind;
}

// One slot is always kept free: "=" may need to add the last operand.
static bool room(const calc_prog *c, int n)
{
    return c->ntoks + n + 1 <= CALC_PROG_TOKENS;
}

static void push(calc_prog *c, int kind, int op, uint64_t val)
{
    c->toks[c->ntoks++] = (calc_tok){ .kind = (uint8_t)kind, .op = op, .val = val };
}

static int digit_value(int key)
{
    if (key >= '0' && key <= '9')
        return key - '0';
    if (key >= 'A' && key <= 'F')
        return key - 'A' + 10;
    return -1;
}

bool calc_prog_key_enabled(const calc_prog *c, int key)
{
    int d = digit_value(key);
    return d < 0 || d < c->base;
}

// The largest value the entry may reach: signed decimal takes the positive
// range (a negative number is made with +/-); the other bases any pattern.
static uint64_t entry_limit(const calc_prog *c)
{
    if (c->is_signed && c->base == 10)
        return mask_of(c) >> 1;
    return mask_of(c);
}

static void key_digit(calc_prog *c, int key)
{
    int d = digit_value(key);
    if (d < 0 || d >= c->base)
        return;
    if (c->cur_state == 0 && last_is(c, TOK_RP))
        return;                         // no number straight after ")"
    uint64_t base_value = c->cur_state == 1 ? c->cur : 0;
    uint64_t v;
    if (__builtin_mul_overflow(base_value, (uint64_t)c->base, &v)
        || __builtin_add_overflow(v, (uint64_t)d, &v) || v > entry_limit(c))
        return;                         // a digit past the width is refused
    c->cur = v;
    c->cur_state = 1;
}

static void key_binary(calc_prog *c, int key)
{
    if (c->cur_state != 0) {
        if (!room(c, 2))
            return;
        push(c, TOK_NUM, 0, c->cur);
        push(c, TOK_OP, key, 0);
        c->cur_state = 0;
    } else if (last_is(c, TOK_RP)) {
        if (!room(c, 1))
            return;
        push(c, TOK_OP, key, 0);
    } else if (last_is(c, TOK_OP)) {
        c->toks[c->ntoks - 1].op = key;     // two operators in a row: replace
    } else if (c->ntoks == 0) {             // nothing typed yet: the shown value
        if (!room(c, 2))
            return;
        push(c, TOK_NUM, 0, c->cur);
        push(c, TOK_OP, key, 0);
    }
    // after "(" or NOT: an operator has no left operand: refused
}

static void key_not(calc_prog *c)
{
    if (c->cur_state != 0) {                // on the value: ~ of it
        c->cur = ~c->cur & mask_of(c);
        c->cur_state = 2;
    } else if (!last_is(c, TOK_RP) && room(c, 1)) {
        push(c, TOK_NOT, 0, 0);             // before an operand to come: NOT (2+3)
    }
}

static void key_lparen(calc_prog *c)
{
    if (c->cur_state != 0 || last_is(c, TOK_RP) || c->depth >= CALC_PROG_DEPTH || !room(c, 1))
        return;
    push(c, TOK_LP, 0, 0);
    c->depth++;
}

static void key_rparen(calc_prog *c)
{
    if (c->depth == 0)
        return;
    if (c->cur_state != 0) {
        if (!room(c, 2))
            return;
        push(c, TOK_NUM, 0, c->cur);
    } else if (!last_is(c, TOK_RP) || !room(c, 1)) {
        return;
    }
    push(c, TOK_RP, 0, 0);
    c->depth--;
    c->cur_state = 0;
}

static void key_equals(calc_prog *c)
{
    // The last operand: the typed value, or the shown one when an operator or
    // "(" came last ("2 + =" is 2 + 2). After ")" there is nothing to add.
    if ((c->cur_state != 0 || (c->ntoks > 0 && !last_is(c, TOK_RP))) && c->ntoks < CALC_PROG_TOKENS)
        push(c, TOK_NUM, 0, c->cur);
    uint64_t v = c->cur;
    if (c->ntoks > 0 && !evaluate(c, &v)) {
        // Drop the failed expression: CE then starts clean instead of
        // growing the same token list.
        c->error = true;
        c->ntoks = 0;
        c->depth = 0;
        return;
    }
    c->cur = v;
    c->cur_state = 2;
    c->ntoks = 0;
    c->depth = 0;
}

static void key_neg(calc_prog *c)
{
    if (c->cur_state == 0)
        return;
    c->cur = (0 - c->cur) & mask_of(c);
    c->cur_state = 2;
}

void calc_prog_key(calc_prog *c, int key)
{
    if (key == CK_CLEAR) {
        int bits = c->bits, base = c->base;
        bool is_signed = c->is_signed;
        calc_prog_init(c);
        c->bits = bits;
        c->base = base;
        c->is_signed = is_signed;
        return;
    }
    if (key == CK_CLEAR_ENTRY) {
        c->error = false;
        c->cur = 0;
        c->cur_state = last_is(c, TOK_RP) ? 0 : 1;
        return;
    }
    if (c->error)
        return;
    switch (key) {
    case CK_BACK:
        if (c->cur_state == 1)
            c->cur /= (uint64_t)c->base;
        break;
    case CK_NEG: key_neg(c); break;
    case CK_NOT: key_not(c); break;
    case CK_LPAREN: key_lparen(c); break;
    case CK_RPAREN: key_rparen(c); break;
    case CK_EQ: key_equals(c); break;
    case CK_ADD: case CK_SUB: case CK_MUL: case CK_DIV: case CK_PCT:
    case CK_AND: case CK_OR: case CK_XOR: case CK_SHL: case CK_SHR:
        key_binary(c, key);
        break;
    default:
        key_digit(c, key);
        break;
    }
}

// ---- Settings --------------------------------------------------------------------

void calc_prog_set_bits(calc_prog *c, int bits)
{
    if (bits != 8 && bits != 16 && bits != 32 && bits != 64)
        return;
    c->bits = bits;
    uint64_t m = mask_of(c);
    c->cur &= m;
    for (int i = 0; i < c->ntoks; i++)
        c->toks[i].val &= m;
}

void calc_prog_set_signed(calc_prog *c, bool is_signed)
{
    c->is_signed = is_signed;
}

void calc_prog_set_base(calc_prog *c, int base)
{
    if (base == 2 || base == 8 || base == 10 || base == 16)
        c->base = base;
}
