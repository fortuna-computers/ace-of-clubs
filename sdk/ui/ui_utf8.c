// UTF-8 helpers (ui_internal.h) for the text widgets. Strict: overlong
// forms, surrogates and code points past U+10FFFF are invalid.
#include "ui_internal.h"

// Length of the valid sequence at s (1-4), or 0 when s doesn't start one.
static int seq_len(const unsigned char *s)
{
    if (s[0] < 0x80)
        return 1;
    int n;
    unsigned cp;
    if (s[0] >= 0xC2 && s[0] <= 0xDF) {
        n = 2;
        cp = s[0] & 0x1F;
    } else if (s[0] >= 0xE0 && s[0] <= 0xEF) {
        n = 3;
        cp = s[0] & 0x0F;
    } else if (s[0] >= 0xF0 && s[0] <= 0xF4) {
        n = 4;
        cp = s[0] & 0x07;
    } else {
        return 0;
    }
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80)   // also stops at the NUL
            return 0;
        cp = cp << 6 | (s[i] & 0x3F);
    }
    if ((n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) || cp > 0x10FFFF
        || (cp >= 0xD800 && cp <= 0xDFFF))
        return 0;
    return n;
}

bool ui__utf8_valid(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p != '\0') {
        int n = seq_len(p);
        if (n == 0)
            return false;
        p += n;
    }
    return true;
}

size_t ui__utf8_next(const char *s, size_t i)
{
    if (s[i] == '\0')
        return i;
    int n = seq_len((const unsigned char *)s + i);
    return i + (n > 0 ? (size_t)n : 1);
}

size_t ui__utf8_count(const char *s)
{
    size_t n = 0;
    for (size_t i = 0; s[i] != '\0'; i = ui__utf8_next(s, i))
        n++;
    return n;
}

size_t ui__utf8_prev(const char *s, size_t i)
{
    if (i == 0)
        return 0;
    // The start of the sequence that ends at i, if it is a valid one;
    // else the single byte before i.
    for (size_t back = 1; back <= 4 && back <= i; back++) {
        size_t start = i - back;
        if (((unsigned char)s[start] & 0xC0) == 0x80)
            continue;
        return ui__utf8_next(s, start) == i ? start : i - 1;
    }
    return i - 1;
}
