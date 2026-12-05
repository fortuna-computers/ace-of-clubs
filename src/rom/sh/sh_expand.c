// Word expansion (variables and quotes), assignments, and the prompt.
#include <stdlib.h>
#include <string.h>

#include "sh.h"

// A growing malloc'd string.
typedef struct {
    char *s;
    size_t len, cap;
    bool failed;   // out of memory
} buf_t;

static void put(buf_t *b, const char *text, size_t len)
{
    if (b->failed)
        return;
    if (b->len + len + 1 > b->cap) {
        size_t cap = (b->len + len + 1) * 2;
        char *grown = realloc(b->s, cap);
        if (grown == NULL) {
            b->failed = true;
            return;
        }
        b->s = grown;
        b->cap = cap;
    }
    memcpy(b->s + b->len, text, len);
    b->len += len;
    b->s[b->len] = '\0';
}

static bool is_name_start(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool is_name_char(char c)
{
    return is_name_start(c) || (c >= '0' && c <= '9');
}

static void put_value(buf_t *b, const char *name, size_t len, sh_lookup_t lookup, void *ctx)
{
    char copy[64];
    if (len >= sizeof copy)
        return;   // no variable has so long a name
    memcpy(copy, name, len);
    copy[len] = '\0';
    const char *value = lookup(copy, ctx);
    if (value != NULL)
        put(b, value, strlen(value));
}

// Expand the $ at *p; returns the character after what it used. A $ that
// starts no variable is kept.
static const char *expand_dollar(buf_t *b, const char *p, sh_lookup_t lookup, void *ctx)
{
    p++;   // the $
    if (*p == '?') {
        put_value(b, "?", 1, lookup, ctx);
        return p + 1;
    }
    if (*p == '{') {
        const char *end = strchr(p + 1, '}');
        if (end == NULL || end == p + 1) {
            put(b, "$", 1);
            return p;
        }
        put_value(b, p + 1, (size_t)(end - p - 1), lookup, ctx);
        return end + 1;
    }
    if (!is_name_start(*p)) {
        put(b, "$", 1);
        return p;
    }
    const char *start = p;
    while (is_name_char(*p))
        p++;
    put_value(b, start, (size_t)(p - start), lookup, ctx);
    return p;
}

char *sh_expand(const char *raw, sh_lookup_t lookup, void *ctx, bool *drop)
{
    buf_t b = { 0 };
    put(&b, "", 0);   // an empty word is "", not NULL
    bool quoted = false;
    const char *p = raw;
    while (*p != '\0') {
        if (*p == '\'') {
            quoted = true;
            const char *end = strchr(p + 1, '\'');
            if (end == NULL)
                end = p + strlen(p);   // the parser rejects this; be safe
            put(&b, p + 1, (size_t)(end - p - 1));
            p = *end != '\0' ? end + 1 : end;
        } else if (*p == '"') {
            quoted = true;
            p++;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && (p[1] == '"' || p[1] == '\\' || p[1] == '$')) {
                    put(&b, p + 1, 1);
                    p += 2;
                } else if (*p == '$') {
                    p = expand_dollar(&b, p, lookup, ctx);
                } else {
                    put(&b, p++, 1);
                }
            }
            if (*p == '"')
                p++;
        } else if (*p == '\\' && p[1] != '\0') {
            quoted = true;
            put(&b, p + 1, 1);
            p += 2;
        } else if (*p == '$') {
            p = expand_dollar(&b, p, lookup, ctx);
        } else {
            put(&b, p++, 1);
        }
    }
    if (b.failed) {
        free(b.s);
        return NULL;
    }
    *drop = !quoted && b.len == 0;
    return b.s;
}

size_t sh_assignment(const char *raw)
{
    if (!is_name_start(raw[0]))
        return 0;
    size_t len = 1;
    while (is_name_char(raw[len]))
        len++;
    return raw[len] == '=' ? len : 0;
}

void sh_prompt(const char *ps1, const char *cwd, char *out, size_t size)
{
    if (size == 0)
        return;
    size_t len = 0;
    for (const char *p = ps1; *p != '\0' && len + 1 < size; p++) {
        const char *add = p;
        size_t add_len = 1;
        if (*p == '\\' && p[1] != '\0') {
            p++;
            if (*p == 'w') {
                add = cwd;
                add_len = strlen(cwd);
            } else if (*p == '$' || *p == '\\') {
                add = p;
            } else {
                add = p - 1;   // unknown: kept as typed
                add_len = 2;
            }
        }
        if (len + add_len >= size)
            add_len = size - 1 - len;
        memcpy(out + len, add, add_len);
        len += add_len;
    }
    out[len] = '\0';
}
