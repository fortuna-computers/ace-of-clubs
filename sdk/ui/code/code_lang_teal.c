// Teal scanner for the code editor's highlighting (5.4f): the Lua scanner with Teal's
// word tables (declarations in code_syntax.h).
#include "code_syntax.h"

#define COUNT(t) (sizeof t / sizeof t[0])

// Lua's keywords plus `as` and `is` (the operators); the sets are sorted.
static const char *const KEYWORDS[] = {
    "and", "as", "break", "do", "else", "elseif", "end", "false", "for", "function", "global",
    "goto", "if", "in", "is", "local", "nil", "not", "or", "repeat", "return", "then", "true",
    "until", "while",
};
// Keywords only where they can't be a name: see ctx_class in code_lang_lua.c.
static const char *const CONTEXT[] = { "enum", "interface", "macroexp", "record", "type", "where" };
static const char *const TYPES[] = {
    "any", "boolean", "integer", "number", "string", "thread", "userdata",
};
static const char *const BUILTINS[] = {
    "_G", "_VERSION", "assert", "collectgarbage", "coroutine", "debug", "dofile", "error",
    "getmetatable", "io", "ipairs", "load", "loadfile", "math", "next", "os", "package", "pairs",
    "pcall", "print", "rawequal", "rawget", "rawlen", "rawset", "require", "select",
    "setmetatable", "string", "table", "tonumber", "tostring", "utf8", "xpcall",
};

static const code_lua_words WORDS = {
    KEYWORDS, COUNT(KEYWORDS), BUILTINS, COUNT(BUILTINS), TYPES, COUNT(TYPES),
    CONTEXT, COUNT(CONTEXT),
};

static uint16_t scan(const char *s, size_t len, uint16_t in, code_span *sp, int *n, int max)
{
    return code_lua_scan(&WORDS, s, len, in, sp, n, max);
}

const code_lang code_lang_teal = { "teal", "-- ", scan };
