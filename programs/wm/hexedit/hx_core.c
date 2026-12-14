#include "hx_core.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int hx_parse_find(const char *in, uint8_t *out, size_t size, size_t *n)
{
    while (*in == ' ' || *in == '\t')
        in++;
    size_t count = 0;
    if (*in == '"') {
        in++;
        const char *close = strchr(in, '"');
        if (close == NULL || close == in || close - in > (long)size)
            return -1;
        for (const char *p = in; p < close; p++)
            out[count++] = (uint8_t)*p;
        for (const char *p = close + 1; *p != '\0'; p++)
            if (*p != ' ' && *p != '\t')
                return -1;
        *n = count;
        return 0;
    }
    int hi = -1;
    for (; *in != '\0'; in++) {
        if (*in == ' ' || *in == '\t') {
            if (hi >= 0)
                return -1;          // a blank inside a pair
            continue;
        }
        int v = hexval((unsigned char)*in);
        if (v < 0)
            return -1;
        if (hi < 0) {
            hi = v;
        } else {
            if (count >= size)
                return -1;
            out[count++] = (uint8_t)(hi << 4 | v);
            hi = -1;
        }
    }
    if (hi >= 0 || count == 0)
        return -1;
    *n = count;
    return 0;
}

int hx_parse_offset(const char *in, size_t *off)
{
    while (*in == ' ' || *in == '\t')
        in++;
    if (in[0] == '0' && (in[1] == 'x' || in[1] == 'X'))
        in += 2;
    size_t v = 0;
    int digits = 0;
    for (; hexval((unsigned char)*in) >= 0; in++, digits++) {
        if (v >> (sizeof v * 8 - 4) != 0)
            return -1;              // overflow
        v = v << 4 | (size_t)hexval((unsigned char)*in);
    }
    if (digits == 0)
        return -1;
    while (*in == ' ' || *in == '\t')
        in++;
    if (*in != '\0')
        return -1;
    *off = v;
    return 0;
}

static long find_in(const uint8_t *hay, size_t from, size_t to, const uint8_t *pat, size_t m)
{
    for (size_t i = from; i < to; i++)
        if (memcmp(hay + i, pat, m) == 0)
            return (long)i;
    return -1;
}

long hx_find(const uint8_t *hay, size_t n, const uint8_t *pat, size_t m, size_t from)
{
    if (m == 0 || m > n)
        return -1;
    size_t last = n - m + 1;        // match starts are 0..last-1
    if (from > last)
        from = 0;
    long r = find_in(hay, from, last, pat, m);
    return r >= 0 ? r : find_in(hay, 0, from, pat, m);
}

void hx_status(char *out, size_t size, const uint8_t *data, size_t n,
               size_t cursor, size_t sel_len, bool insert)
{
    char byte[32] = "", sel[32] = "";
    if (cursor < n)
        snprintf(byte, sizeof byte, " | 0x%02X %u", data[cursor], data[cursor]);
    if (sel_len > 0)
        snprintf(sel, sizeof sel, " | Sel %zu", sel_len);
    snprintf(out, size, "Offset 0x%zX (%zu)%s%s | %s | %zu bytes", cursor, cursor, byte, sel,
             insert ? "INS" : "OVR", n);
}

void hx_title(char *out, size_t size, const char *path, bool modified)
{
    const char *name = "Untitled";
    if (path != NULL && path[0] != '\0') {
        const char *s = strrchr(path, '/');
        name = s != NULL ? s + 1 : path;
    }
    snprintf(out, size, "%s%s - Hex Editor", modified ? "*" : "", name);
}
