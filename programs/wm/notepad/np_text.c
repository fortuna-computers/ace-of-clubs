#include "np_text.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int np_check(const char *buf, size_t n, size_t *bad)
{
    const uint8_t *s = (const uint8_t *)buf;
    size_t i = 0;
    while (i < n) {
        uint8_t c = s[i];
        size_t len;
        uint32_t min, cp;
        if (c == 0)
            goto fail;
        if (c < 0x80) { i++; continue; }
        if (c >= 0xC2 && c <= 0xDF) { len = 2; min = 0x80; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { len = 3; min = 0x800; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { len = 4; min = 0x10000; cp = c & 0x07; }
        else goto fail;
        if (i + len > n)
            goto fail;
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xC0) != 0x80)
                goto fail;
            cp = (cp << 6) | (s[i + k] & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            goto fail;
        i += len;
    }
    return 0;
fail:
    if (bad != NULL)
        *bad = i;
    return -1;
}

bool np_is_crlf(const char *buf, size_t n)
{
    const char *nl = memchr(buf, '\n', n);
    return nl != NULL && nl > buf && nl[-1] == '\r';
}

size_t np_strip_cr(char *buf, size_t n)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        if (buf[i] == '\r' && i + 1 < n && buf[i + 1] == '\n')
            continue;
        buf[o++] = buf[i];
    }
    return o;
}

char *np_to_crlf(const char *text, size_t *n)
{
    size_t len = strlen(text), lines = 0;
    for (size_t i = 0; i < len; i++)
        if (text[i] == '\n')
            lines++;
    char *out = malloc(len + lines + 1);
    if (out == NULL)
        return NULL;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\n')
            out[o++] = '\r';
        out[o++] = text[i];
    }
    out[o] = '\0';
    *n = o;
    return out;
}

void np_line_col(const char *text, size_t off, unsigned *ln, unsigned *col)
{
    unsigned l = 1, c = 1;
    for (size_t i = 0; i < off && text[i] != '\0'; i++) {
        if (text[i] == '\n') {
            l++;
            c = 1;
        } else if (((uint8_t)text[i] & 0xC0) != 0x80) {
            c++;                          // a code point's first byte
        }
    }
    *ln = l;
    *col = c;
}

size_t np_line_start(const char *text, unsigned ln)
{
    size_t off = 0;
    for (unsigned l = 1; l < ln; l++) {
        const char *nl = strchr(text + off, '\n');
        if (nl == NULL)
            return SIZE_MAX;
        off = (size_t)(nl - text) + 1;
    }
    return off;
}

void np_title(char *out, size_t size, const char *path, bool modified)
{
    const char *name = "Untitled";
    if (path != NULL && path[0] != '\0') {
        const char *s = strrchr(path, '/');
        name = s != NULL ? s + 1 : path;
    }
    snprintf(out, size, "%s%s - Notepad", modified ? "*" : "", name);
}

static bool is_word(uint8_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || c == '_' || c >= 0x80;
}

static uint8_t fold(uint8_t c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

// Does what (wl bytes) match text at i?
static bool match_at(const char *text, size_t len, size_t i, const char *what, size_t wl,
                     unsigned flags)
{
    if (i + wl > len)
        return false;
    for (size_t k = 0; k < wl; k++) {
        uint8_t a = (uint8_t)text[i + k], b = (uint8_t)what[k];
        if (flags & NP_FIND_CASE ? a != b : fold(a) != fold(b))
            return false;
    }
    if (flags & NP_FIND_WORD) {
        if (i > 0 && is_word((uint8_t)text[i - 1]))
            return false;
        if (i + wl < len && is_word((uint8_t)text[i + wl]))
            return false;
    }
    return true;
}

bool np_find(const char *text, size_t len, size_t off, const char *what,
             unsigned flags, size_t *s, size_t *e)
{
    size_t wl = strlen(what);
    if (wl == 0 || wl > len)
        return false;
    if (off > len)
        off = len;
    size_t last = len - wl;           // the last possible start
    if (flags & NP_FIND_UP) {
        // Starts i with i + wl <= off, going down; then (wrap) from the end.
        for (size_t i = off >= wl ? off - wl + 1 : 0; i-- > 0;)
            if (match_at(text, len, i, what, wl, flags))
                { *s = i; *e = i + wl; return true; }
        if (flags & NP_FIND_WRAP)
            for (size_t i = last + 1; i-- > 0;)
                if (match_at(text, len, i, what, wl, flags))
                    { *s = i; *e = i + wl; return true; }
        return false;
    }
    for (size_t i = off; i <= last; i++)
        if (match_at(text, len, i, what, wl, flags))
            { *s = i; *e = i + wl; return true; }
    if (flags & NP_FIND_WRAP)
        for (size_t i = 0; i <= last && i < off + wl; i++)
            if (match_at(text, len, i, what, wl, flags))
                { *s = i; *e = i + wl; return true; }
    return false;
}

char *np_replace_all(const char *text, const char *what, const char *with,
                     unsigned flags, size_t *count)
{
    size_t len = strlen(text), wl = strlen(what), rl = strlen(with), n = 0;
    flags &= NP_FIND_CASE | NP_FIND_WORD;
    if (wl > 0)
        for (size_t i = 0; i < len;) {
            if (match_at(text, len, i, what, wl, flags)) { n++; i += wl; }
            else i++;
        }
    *count = n;
    char *out = malloc(len - n * wl + n * rl + 1);
    if (out == NULL)
        return NULL;
    size_t o = 0;
    for (size_t i = 0; i < len;) {
        if (wl > 0 && match_at(text, len, i, what, wl, flags)) {
            memcpy(out + o, with, rl);
            o += rl;
            i += wl;
        } else {
            out[o++] = text[i++];
        }
    }
    out[o] = '\0';
    return out;
}

void np_time_date(char *out, size_t size, time_t t)
{
    struct tm tm;
    localtime_r(&t, &tm);
    if (strftime(out, size, "%H:%M %Y-%m-%d", &tm) == 0 && size > 0)
        out[0] = '\0';
}
