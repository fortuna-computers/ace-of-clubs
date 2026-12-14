#include "np_text.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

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
