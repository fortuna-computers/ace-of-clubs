// gopher: display helpers for the terminal, pure.
#include "gopher_text.h"

#include <string.h>

static int is_cont(char c)
{
    return ((unsigned char)c & 0xC0) == 0x80;
}

size_t gopher_chars(const char *s)
{
    size_t n = 0;
    for (; *s != '\0'; s++)
        n += !is_cont(*s);
    return n;
}

size_t gopher_clip(const char *s, int cols)
{
    size_t i = 0;
    int seen = 0;
    for (; s[i] != '\0'; i++) {
        if (!is_cont(s[i])) {
            if (seen == cols)
                break;
            seen++;
        }
    }
    return i;
}

const char *gopher_tail(const char *s, int cols)
{
    size_t chars = gopher_chars(s);
    if (chars <= (size_t)cols)
        return s;
    size_t skip = chars - (size_t)cols;
    while (skip > 0 || is_cont(*s)) {
        if (!is_cont(*s))
            skip--;
        s++;
    }
    return s;
}

size_t gopher_wrap_next(const char *line, size_t off, int cols)
{
    return off + gopher_clip(line + off, cols < 1 ? 1 : cols);
}

int gopher_find(const char *text, const char *needle)
{
    size_t n = strlen(needle);
    for (; *text != '\0'; text++) {
        size_t i = 0;
        for (; i < n; i++) {
            char a = text[i], b = needle[i];
            if (a >= 'A' && a <= 'Z')
                a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z')
                b = (char)(b + 32);
            if (a != b)
                break;
        }
        if (i == n)
            return 1;
        if (text[i] == '\0')
            return 0;
    }
    return n == 0;
}
