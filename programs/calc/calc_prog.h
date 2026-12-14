// The Programmer calculator: a 64-bit integer engine with a chosen width
// (8/16/32/64), signed or unsigned, an input base (2/8/10/16) and whole
// expressions with C's precedence and parentheses (task 9.4c-a). Pure C, no
// GUI; keys are calc_keys.h's codes.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CALC_PROG_TOKENS 64
#define CALC_PROG_DEPTH 16

typedef struct {                // private
    uint8_t kind;               // a CALC_TOK_* value
    int op;                     // for operators: the key code
    uint64_t val;               // for numbers: the bit pattern
} calc_tok;

typedef struct calc_prog {      // plain data: the caller allocates it; fields are private
    int bits;                   // 8, 16, 32, 64
    bool is_signed;
    int base;                   // 2, 8, 10, 16
    uint64_t cur;               // the value shown (a bit pattern, masked to the width)
    int cur_state;              // 0 waiting for an operand, 1 typing it, 2 a finished value
    calc_tok toks[CALC_PROG_TOKENS];
    int ntoks;
    int depth;                  // open parentheses
    bool error;
    char disp[96];
    char expr[256];
} calc_prog;

void calc_prog_init(calc_prog *c);                       // 64 bits, signed, DEC
// Unknown keys, and keys the state refuses, are ignored.
void calc_prog_key(calc_prog *c, int key);
// The stored numbers keep their bit pattern, cut to the new width.
void calc_prog_set_bits(calc_prog *c, int bits);         // 8, 16, 32, 64; others ignored
void calc_prog_set_signed(calc_prog *c, bool is_signed);
void calc_prog_set_base(calc_prog *c, int base);         // 2, 8, 10, 16; others ignored
// false for a digit that is not valid in the current base.
bool calc_prog_key_enabled(const calc_prog *c, int key);
// The main display, in the current base ("Error" after a division by zero).
const char *calc_prog_display(const calc_prog *c);
// The expression line: the tokens so far, joined by spaces (the tail when long).
const char *calc_prog_expr(const calc_prog *c);
// The current value in base 2, 8, 10 or 16, NUL-ended, never more than n
// bytes (a longer text is cut). BIN is grouped by 4 with spaces; HEX upper case.
void calc_prog_text(const calc_prog *c, int base, char *buf, size_t n);
