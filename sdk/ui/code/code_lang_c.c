// C scanner for the code editor's highlighting (9.2.19b).
//
// State bits: 1 inside a /* */ comment, 2 the line continues a preprocessor
// directive (the one before ended in a backslash).
#include "code_syntax.h"

#include <ctype.h>
#include <string.h>

#define IN_COMMENT 1
#define IN_DIRECTIVE 2

static const char *const KEYWORDS[] = {
    "NULL", "_Bool", "auto", "bool", "break", "case", "char", "const", "continue", "default", "do",
    "double", "else", "enum", "extern", "false", "float", "for", "goto", "if", "inline", "int",
    "long", "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct",
    "switch", "true", "typedef", "union", "unsigned", "void", "volatile", "while",
};
static const char *const BUILTINS[] = {
    "FILE", "int16_t", "int32_t", "int64_t", "int8_t", "intptr_t", "ptrdiff_t", "size_t",
    "ssize_t", "uint16_t", "uint32_t", "uint64_t", "uint8_t", "uintptr_t",
};
#define COUNT(t) (sizeof t / sizeof t[0])

static bool ident_start(char c)
{
    return isalpha((unsigned char)c) || c == '_';
}

static size_t quoted(const char *s, size_t len, size_t i, char q)
{
    for (i++; i < len; i++) {
        if (s[i] == '\\')
            i++;
        else if (s[i] == q)
            return i + 1;
    }
    return len;
}

static uint16_t scan(const char *s, size_t len, uint16_t in, code_span *sp, int *n, int max)
{
    *n = 0;
    size_t i = 0;
    bool directive = in & IN_DIRECTIVE;
    if (in & IN_COMMENT) {
        size_t e = 0;
        while (e + 1 < len && !(s[e] == '*' && s[e + 1] == '/'))
            e++;
        if (e + 1 >= len) {
            code_span_add(sp, n, max, 0, (int)len, UI_CODE_COMMENT);
            return IN_COMMENT;
        }
        code_span_add(sp, n, max, 0, (int)e + 2, UI_CODE_COMMENT);
        i = e + 2;
    } else if (directive) {
        // a continued directive: its text is code again, only the line is part of it
    } else {
        size_t j = 0;
        while (j < len && (s[j] == ' ' || s[j] == '\t'))
            j++;
        if (j < len && s[j] == '#') {
            directive = true;
            size_t e = j + 1;
            while (e < len && (s[e] == ' ' || s[e] == '\t'))
                e++;
            size_t name = e;
            while (e < len && ident_start(s[e]))
                e++;
            code_span_add(sp, n, max, (int)j, (int)(e - j), UI_CODE_KEYWORD);
            size_t k = e;
            while (k < len && (s[k] == ' ' || s[k] == '\t'))
                k++;
            if (k < len && s[k] == '<' && (e - name == 7 || e - name == 12)
                && strncmp(s + name, "include", 7) == 0) {
                size_t close = k + 1;
                while (close < len && s[close] != '>')
                    close++;
                if (close < len)
                    close++;
                code_span_add(sp, n, max, (int)k, (int)(close - k), UI_CODE_STRING);
                e = close;
            }
            i = e;
        }
    }
    while (i < len) {
        char c = s[i];
        if (c == '/' && i + 1 < len && s[i + 1] == '/') {
            code_span_add(sp, n, max, (int)i, (int)(len - i), UI_CODE_COMMENT);
            // a // comment ending in a backslash continues too, but only
            // inside a directive does that matter here
            break;
        } else if (c == '/' && i + 1 < len && s[i + 1] == '*') {
            size_t e = i + 2;
            while (e + 1 < len && !(s[e] == '*' && s[e + 1] == '/'))
                e++;
            if (e + 1 >= len) {
                code_span_add(sp, n, max, (int)i, (int)(len - i), UI_CODE_COMMENT);
                return IN_COMMENT;
            }
            code_span_add(sp, n, max, (int)i, (int)(e + 2 - i), UI_CODE_COMMENT);
            i = e + 2;
        } else if (c == '"' || c == '\'') {
            size_t e = quoted(s, len, i, c);
            code_span_add(sp, n, max, (int)i, (int)(e - i), UI_CODE_STRING);
            i = e;
        } else if (isdigit((unsigned char)c) || (c == '.' && i + 1 < len && isdigit((unsigned char)s[i + 1]))) {
            size_t e = code_scan_number(s, len, i);
            code_span_add(sp, n, max, (int)i, (int)(e - i), UI_CODE_NUMBER);
            i = e;
        } else if (ident_start(c)) {
            size_t e = i + 1;
            while (e < len && (ident_start(s[e]) || isdigit((unsigned char)s[e])))
                e++;
            if (code_word_in(KEYWORDS, COUNT(KEYWORDS), s + i, e - i))
                code_span_add(sp, n, max, (int)i, (int)(e - i), UI_CODE_KEYWORD);
            else if (code_word_in(BUILTINS, COUNT(BUILTINS), s + i, e - i))
                code_span_add(sp, n, max, (int)i, (int)(e - i), UI_CODE_BUILTIN);
            i = e;
        } else if (strchr("+-*/%^&|~!<>=?:.,;{}()[]", c) != NULL) {
            code_span_add(sp, n, max, (int)i, 1, UI_CODE_OPERATOR);
            i++;
        } else {
            i++;
        }
    }
    return directive && len > 0 && s[len - 1] == '\\' ? IN_DIRECTIVE : 0;
}

const code_lang code_lang_c = { "c", "// ", scan };
