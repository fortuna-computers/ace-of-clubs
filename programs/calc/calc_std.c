// The Standard calculator engine: see calc_std.h.
#include "calc_std.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_keys.h"

#define MAX_DIGITS 16

void calc_std_init(calc_std *c)
{
    memset(c, 0, sizeof *c);
}

static double operand(const calc_std *c)
{
    return c->entering ? strtod(c->entry, NULL) : c->cur;
}

static void set_error(calc_std *c)
{
    c->error = true;
    c->entering = false;
    c->op = 0;
}

// a op b; false (and nothing stored) when it fails.
static bool apply(int op, double a, double b, double *out)
{
    double r;
    switch (op) {
    case CK_ADD: r = a + b; break;
    case CK_SUB: r = a - b; break;
    case CK_MUL: r = a * b; break;
    case CK_DIV:
        if (b == 0)
            return false;
        r = a / b;
        break;
    default: return false;
    }
    if (r != r || r > DBL_MAX || r < -DBL_MAX)    // NaN or infinity
        return false;
    *out = r;
    return true;
}

static int digit_count(const char *s)
{
    int n = 0;
    for (; *s != '\0'; s++)
        if (*s >= '0' && *s <= '9')
            n++;
    return n;
}

static void new_calculation(calc_std *c)
{
    c->cur = 0;
    c->acc = 0;
    c->op = 0;
    c->last_op = 0;
    c->after_eq = false;
}

// Start a fresh entry unless one is being typed.
static void begin_entry(calc_std *c)
{
    if (c->after_eq)
        new_calculation(c);
    if (!c->entering) {
        c->entry[0] = '\0';
        c->entering = true;
    }
    c->operand_ready = true;
}

static void key_digit(calc_std *c, int key)
{
    begin_entry(c);
    if (strcmp(c->entry, "0") == 0 || strcmp(c->entry, "-0") == 0) {
        if (key == '0')
            return;
        c->entry[strlen(c->entry) - 1] = '\0';     // leading zeros collapse
    }
    if (digit_count(c->entry) >= MAX_DIGITS)
        return;
    size_t n = strlen(c->entry);
    c->entry[n] = (char)key;
    c->entry[n + 1] = '\0';
}

static void key_dot(calc_std *c)
{
    begin_entry(c);
    if (strchr(c->entry, '.') != NULL)
        return;
    if (c->entry[0] == '\0' || strcmp(c->entry, "-") == 0)
        strcat(c->entry, "0");
    strcat(c->entry, ".");
}

static void key_operator(calc_std *c, int key)
{
    if (c->op != 0 && !c->operand_ready) {      // two operators in a row
        c->op = key;
        return;
    }
    double x = operand(c);
    if (c->op != 0) {
        double r;
        if (!apply(c->op, c->acc, x, &r)) {
            set_error(c);
            return;
        }
        c->acc = r;
    } else {
        c->acc = x;
    }
    c->cur = c->acc;
    c->op = key;
    c->entering = false;
    c->operand_ready = false;
    c->after_eq = false;
}

static void key_equals(calc_std *c)
{
    double r;
    if (c->op != 0) {
        double x = c->operand_ready ? operand(c) : c->cur;
        if (!apply(c->op, c->acc, x, &r)) {
            set_error(c);
            return;
        }
        c->last_op = c->op;
        c->last_operand = x;
    } else if (c->after_eq && c->last_op != 0) {   // repeat the last operation
        if (!apply(c->last_op, c->cur, c->last_operand, &r)) {
            set_error(c);
            return;
        }
    } else {
        r = operand(c);
    }
    c->cur = r;
    c->acc = r;
    c->op = 0;
    c->entering = false;
    c->operand_ready = false;
    c->after_eq = true;
}

// A result of a unary key takes the place of the operand.
static void set_operand(calc_std *c, double v)
{
    c->cur = v;
    c->entering = false;
    c->operand_ready = true;
}

static void key_neg(calc_std *c)
{
    if (c->entering) {
        if (strtod(c->entry, NULL) == 0 && strchr(c->entry, '.') == NULL)
            return;
        if (c->entry[0] == '-')
            memmove(c->entry, c->entry + 1, strlen(c->entry));
        else if (strlen(c->entry) + 1 < sizeof c->entry) {
            memmove(c->entry + 1, c->entry, strlen(c->entry) + 1);
            c->entry[0] = '-';
        }
        return;
    }
    set_operand(c, -c->cur);
}

static void key_percent(calc_std *c)
{
    double x = operand(c);
    if (c->op == CK_ADD || c->op == CK_SUB)
        set_operand(c, c->acc * x / 100);
    else
        set_operand(c, x / 100);
}

static void key_back(calc_std *c)
{
    if (!c->entering)
        return;
    size_t n = strlen(c->entry);
    if (n > 0)
        c->entry[n - 1] = '\0';
    if (strcmp(c->entry, "-") == 0)
        c->entry[0] = '\0';
}

void calc_std_key(calc_std *c, int key)
{
    if (key == CK_CLEAR) {
        calc_std_init(c);
        return;
    }
    if (key == CK_CLEAR_ENTRY) {
        if (c->error || c->after_eq) {
            calc_std_init(c);
            return;
        }
        c->entry[0] = '\0';
        c->entering = true;
        c->operand_ready = true;
        return;
    }
    if (c->error)
        return;
    switch (key) {
    case CK_0: case CK_1: case CK_2: case CK_3: case CK_4:
    case CK_5: case CK_6: case CK_7: case CK_8: case CK_9:
        key_digit(c, key);
        break;
    case CK_DOT: key_dot(c); break;
    case CK_ADD: case CK_SUB: case CK_MUL: case CK_DIV: key_operator(c, key); break;
    case CK_EQ: key_equals(c); break;
    case CK_NEG: key_neg(c); break;
    case CK_PCT: key_percent(c); break;
    case CK_BACK: key_back(c); break;
    case CK_SQRT: {
        double x = operand(c);
        if (x < 0)
            set_error(c);
        else
            set_operand(c, sqrt(x));
        break;
    }
    case CK_RECIP: {
        double x = operand(c);
        if (x == 0)
            set_error(c);
        else
            set_operand(c, 1 / x);
        break;
    }
    default:
        break;                      // unknown keys are ignored
    }
}

const char *calc_std_display(const calc_std *c)
{
    calc_std *m = (calc_std *)c;    // the text is kept in the struct, not part of its value
    if (c->error)
        return "Error";
    if (c->entering) {
        snprintf(m->disp, sizeof m->disp, "%s", c->entry[0] == '\0' ? "0" : c->entry);
        return c->disp;
    }
    double v = c->cur == 0 ? 0 : c->cur;       // -0 shows as 0
    snprintf(m->disp, sizeof m->disp, "%.15g", v);
    return c->disp;
}
