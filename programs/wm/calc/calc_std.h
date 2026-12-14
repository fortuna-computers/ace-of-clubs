// The Standard calculator: a pocket calculator over `double` (task 9.4c-a).
// Immediate evaluation, left to right, no precedence: 2 + 3 * 4 = is 20.
// Pure C, no GUI; keys are calc_keys.h's codes.
#pragma once

#include <stdbool.h>

typedef struct calc_std {       // plain data: the caller allocates it; fields are private
    char entry[24];             // the digits being typed
    bool entering;              // entry is the operand being typed
    bool operand_ready;         // an operand exists (typed, or a unary result in cur)
    bool after_eq;              // cur is the result of "="
    bool error;
    double cur;                 // the value shown when not entering
    double acc;                 // the first operand of the pending operation
    int op;                     // the pending operation (CK_ADD...), 0: none
    int last_op;                // for "=" repeated
    double last_operand;
    char disp[32];
} calc_std;

void calc_std_init(calc_std *c);
// Unknown keys are ignored.
void calc_std_key(calc_std *c, int key);
// The main display text, at most 24 bytes; "Error" after a failed operation.
const char *calc_std_display(const calc_std *c);
