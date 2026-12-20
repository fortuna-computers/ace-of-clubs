#include "term_settings.h"

#include <stdio.h>
#include <string.h>

const char *const ts_shape_names[] = { "block", "underline", "bar", NULL };
const char *const ts_yesno_names[] = { "yes", "no", NULL };

// Only digits, at most max; 0 and *out set, or -1 (*out untouched).
static int parse_number(const char *text, long max, int *out)
{
    if (text == NULL || text[0] == '\0')
        return -1;
    long v = 0;
    for (const char *p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        v = v * 10 + (*p - '0');
        if (v > max)
            return -1;
    }
    *out = (int)v;
    return 0;
}

int ts_parse_scrollback(const char *text, int *lines)
{
    return parse_number(text, TS_SCROLLBACK_MAX, lines);
}

void ts_format_int(int v, char *buf, size_t size)
{
    snprintf(buf, size, "%d", v);
}

void ts_theme_key(const char *cmd, char *out, size_t size)
{
    const char *base = cmd;
    if (cmd != NULL && strrchr(cmd, '/') != NULL)
        base = strrchr(cmd, '/') + 1;
    size_t n = 0;
    for (; base != NULL && base[n] != '\0' && n < 31 && n + 1 < size; n++) {
        char ch = base[n];
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        out[n] = ok ? ch : (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : '_';
    }
    out[n] = '\0';
    if (n == 0)
        snprintf(out, size, "term");
}
