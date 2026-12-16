// Lua 5.5 scanner for the code editor's highlighting (9.2.19b).
//
// State: kind << 4 | level. Kinds: 1 long comment, 2 long string (level = the
// number of '=' in its brackets, at most 15), 3 and 4 a ' or " string that
// continues on this line (a backslash at the end of the line, or \z).
#include "code_syntax.h"

#include <ctype.h>
#include <string.h>

enum { K_NONE, K_LONG_COMMENT, K_LONG_STRING, K_SQ, K_DQ };
#define MAKE(kind, level) ((uint16_t)((kind) << 4 | (level)))

static const char *const LUA_KEYWORDS[] = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "global", "goto",
    "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while",
};
static const char *const LUA_BUILTINS[] = {
    "_G", "_VERSION", "assert", "collectgarbage", "coroutine", "debug", "dofile", "error",
    "getmetatable", "io", "ipairs", "load", "loadfile", "math", "next", "os", "package", "pairs",
    "pcall", "print", "rawequal", "rawget", "rawlen", "rawset", "require", "select",
    "setmetatable", "string", "table", "tonumber", "tostring", "type", "utf8", "xpcall",
};
#define COUNT(t) (sizeof t / sizeof t[0])

static const code_lua_words LUA_WORDS = {
    LUA_KEYWORDS, COUNT(LUA_KEYWORDS), LUA_BUILTINS, COUNT(LUA_BUILTINS), NULL, 0, NULL, 0,
};

// At s[i] == '[': the level of a long bracket opening ("[==["), or -1.
static int long_open(const char *s, size_t len, size_t i, size_t *after)
{
    size_t j = i + 1;
    int level = 0;
    while (j < len && s[j] == '=') {
        level++;
        j++;
    }
    if (j >= len || s[j] != '[' || level > 15)
        return -1;
    *after = j + 1;
    return level;
}

// The end (after the closing bracket) of a long bracket of `level` from s[i],
// or -1 when this line doesn't close it.
static long long_close(const char *s, size_t len, size_t i, int level)
{
    for (; i < len; i++) {
        if (s[i] != ']')
            continue;
        size_t j = i + 1;
        int n = 0;
        while (j < len && s[j] == '=') {
            n++;
            j++;
        }
        if (n == level && j < len && s[j] == ']')
            return (long)(j + 1);
    }
    return -1;
}

// A quoted string whose body starts at s[i]; returns the index after it and
// sets *cont when it goes on in the next line.
static size_t string_body(const char *s, size_t len, size_t i, char q, bool *cont)
{
    *cont = false;
    while (i < len) {
        if (s[i] == q)
            return i + 1;
        if (s[i] == '\\') {
            if (i + 1 >= len) {
                *cont = true;
                return len;
            }
            if (s[i + 1] == 'z') {   // \z skips blanks, line breaks included
                size_t j = i + 2;
                while (j < len && (s[j] == ' ' || s[j] == '\t'))
                    j++;
                if (j >= len) {
                    *cont = true;
                    return len;
                }
                i = j;
                continue;
            }
            i += 2;
            continue;
        }
        i++;
    }
    return len;
}

static bool ident_start(char c)
{
    return isalpha((unsigned char)c) || c == '_';
}

// Teal's contextual keywords can be field or variable names. They are keywords unless
// they follow a '.' or ':' (a field, a method) or precede '=' or ':' (a table key, a
// typed name); `type(` is the built-in function.
static int ctx_class(const char *s, size_t len, size_t i, size_t e)
{
    size_t b = i;
    while (b > 0 && (s[b - 1] == ' ' || s[b - 1] == '\t'))
        b--;
    if (b > 0 && (s[b - 1] == '.' || s[b - 1] == ':'))
        return UI_CODE_NORMAL;
    size_t a = e;
    while (a < len && (s[a] == ' ' || s[a] == '\t'))
        a++;
    if (a < len && (s[a] == '=' || s[a] == ':') && !(s[a] == '=' && a + 1 < len && s[a + 1] == '='))
        return UI_CODE_NORMAL;
    if (a < len && s[a] == '(' && e - i == 4 && memcmp(s + i, "type", 4) == 0)
        return UI_CODE_BUILTIN;
    return UI_CODE_KEYWORD;
}

uint16_t code_lua_scan(const code_lua_words *w, const char *s, size_t len, uint16_t in,
                       code_span *sp, int *n, int max)
{
    *n = 0;
    size_t i = 0;
    int kind = in >> 4, level = in & 15;
    if (kind == K_LONG_COMMENT || kind == K_LONG_STRING) {
        long e = long_close(s, len, 0, level);
        int cls = kind == K_LONG_COMMENT ? UI_CODE_COMMENT : UI_CODE_STRING;
        if (e < 0) {
            code_span_add(sp, n, max, 0, (int)len, cls);
            return in;
        }
        code_span_add(sp, n, max, 0, (int)e, cls);
        i = (size_t)e;
    } else if (kind == K_SQ || kind == K_DQ) {
        bool cont;
        size_t e = string_body(s, len, 0, kind == K_SQ ? '\'' : '"', &cont);
        code_span_add(sp, n, max, 0, (int)e, UI_CODE_STRING);
        if (cont)
            return in;
        i = e;
    }
    while (i < len) {
        char c = s[i];
        size_t after;
        int lvl;
        if (c == ' ' || c == '\t') {
            i++;
        } else if (c == '-' && i + 1 < len && s[i + 1] == '-') {
            int lv = i + 2 < len && s[i + 2] == '[' ? long_open(s, len, i + 2, &after) : -1;
            if (lv < 0) {
                code_span_add(sp, n, max, (int)i, (int)(len - i), UI_CODE_COMMENT);
                return 0;
            }
            long e = long_close(s, len, after, lv);
            if (e < 0) {
                code_span_add(sp, n, max, (int)i, (int)(len - i), UI_CODE_COMMENT);
                return MAKE(K_LONG_COMMENT, lv);
            }
            code_span_add(sp, n, max, (int)i, (int)e - (int)i, UI_CODE_COMMENT);
            i = (size_t)e;
        } else if (c == '[' && (lvl = long_open(s, len, i, &after)) >= 0) {
            int lv = lvl;
            long e = long_close(s, len, after, lv);
            if (e < 0) {
                code_span_add(sp, n, max, (int)i, (int)(len - i), UI_CODE_STRING);
                return MAKE(K_LONG_STRING, lv);
            }
            code_span_add(sp, n, max, (int)i, (int)e - (int)i, UI_CODE_STRING);
            i = (size_t)e;
        } else if (c == '"' || c == '\'') {
            bool cont;
            size_t e = string_body(s, len, i + 1, c, &cont);
            code_span_add(sp, n, max, (int)i, (int)(e - i), UI_CODE_STRING);
            if (cont)
                return MAKE(c == '\'' ? K_SQ : K_DQ, 0);
            i = e;
        } else if (isdigit((unsigned char)c) || (c == '.' && i + 1 < len && isdigit((unsigned char)s[i + 1])
                                     && (i == 0 || s[i - 1] != '.'))) {
            size_t e = code_scan_number(s, len, i);
            code_span_add(sp, n, max, (int)i, (int)(e - i), UI_CODE_NUMBER);
            i = e;
        } else if (ident_start(c)) {
            size_t e = i + 1;
            while (e < len && (ident_start(s[e]) || isdigit((unsigned char)s[e])))
                e++;
            int cls = UI_CODE_NORMAL;
            bool field = i > 0 && s[i - 1] == '.' && (i < 2 || s[i - 2] != '.');
            if (code_word_in(w->keywords, w->nkeywords, s + i, e - i))
                cls = UI_CODE_KEYWORD;
            else if (code_word_in(w->context, w->ncontext, s + i, e - i))
                cls = ctx_class(s, len, i, e);
            else if (code_word_in(w->types, w->ntypes, s + i, e - i)
                     && !(e < len && (s[e] == '.' || s[e] == ':')) && !field)
                cls = UI_CODE_TYPE;
            else if (code_word_in(w->builtins, w->nbuiltins, s + i, e - i))
                cls = UI_CODE_BUILTIN;
            if (cls != UI_CODE_NORMAL)
                code_span_add(sp, n, max, (int)i, (int)(e - i), cls);
            i = e;
        } else if (c == '<' && i + 7 <= len
                   && (memcmp(s + i, "<const>", 7) == 0 || memcmp(s + i, "<close>", 7) == 0)) {
            code_span_add(sp, n, max, (int)i, 7, UI_CODE_KEYWORD);
            i += 7;
        } else if (strchr("+-*/%^#&~|<>=.:,;{}()[]", c) != NULL) {
            code_span_add(sp, n, max, (int)i, 1, UI_CODE_OPERATOR);
            i++;
        } else {
            i++;
        }
    }
    return 0;
}

static uint16_t scan(const char *s, size_t len, uint16_t in, code_span *sp, int *n, int max)
{
    return code_lua_scan(&LUA_WORDS, s, len, in, sp, n, max);
}

const code_lang code_lang_lua = { "lua", "-- ", scan };
