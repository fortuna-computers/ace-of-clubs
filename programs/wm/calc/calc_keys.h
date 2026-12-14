// Key codes shared by the calculator engines (calc_std, calc_prog). The
// window maps the keyboard and the buttons to these; values only need to be
// distinct. The clear keys use lower-case letters so they never clash with the
// hex digits A-F.
#pragma once

enum calc_key {
    CK_0 = '0', CK_1 = '1', CK_2 = '2', CK_3 = '3', CK_4 = '4',
    CK_5 = '5', CK_6 = '6', CK_7 = '7', CK_8 = '8', CK_9 = '9',
    CK_A = 'A', CK_B = 'B', CK_C = 'C', CK_D = 'D', CK_E = 'E', CK_F = 'F',
    CK_DOT = '.',
    CK_ADD = '+', CK_SUB = '-', CK_MUL = '*', CK_DIV = '/',
    CK_EQ = '=',
    CK_PCT = '%',                       // Standard: percent; Programmer: remainder
    CK_LPAREN = '(', CK_RPAREN = ')',
    CK_AND = '&', CK_OR = '|', CK_XOR = '^', CK_NOT = '~',
    CK_SHL = '<', CK_SHR = '>',
    CK_NEG = 'n',                       // +/-
    CK_SQRT = 'r', CK_RECIP = 'i',      // Standard only
    CK_CLEAR = 'c', CK_CLEAR_ENTRY = 'e', CK_BACK = 'b',
};
