#include "kshell_parse.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

int kshell_split(char *line, char *argv[], int max)
{
    int argc = 0;
    char *p = line;
    for (;;) {
        while (isspace((unsigned char)*p))
            p++;
        if (*p == '\0')
            return argc;
        if (argc == max)
            return -1;
        argv[argc++] = p;
        while (*p != '\0' && !isspace((unsigned char)*p))
            p++;
        if (*p != '\0')
            *p++ = '\0';
    }
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Parse the hex digits in text[0..len).
static bool parse_hex_n(const char *text, size_t len, uint32_t *value)
{
    if (len >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
        len -= 2;
    }
    if (len == 0)
        return false;
    uint32_t v = 0;
    for (size_t i = 0; i < len; i++) {
        int d = hex_digit(text[i]);
        if (d < 0 || v > (UINT32_MAX >> 4))
            return false;
        v = (v << 4) | (uint32_t)d;
    }
    *value = v;
    return true;
}

bool kshell_parse_hex(const char *text, uint32_t *value)
{
    return parse_hex_n(text, strlen(text), value);
}

const char *kshell_parse_range(const char *text, uint32_t *start, uint32_t *end)
{
    const char *dots = strstr(text, "..");
    if (dots == NULL) {
        if (!kshell_parse_hex(text, start))
            return "bad address (expected hex, e.g. 3FC88000)";
        uint32_t room = UINT32_MAX - *start;
        *end = *start + (room < KSHELL_DEFAULT_DUMP_LEN - 1 ? room : KSHELL_DEFAULT_DUMP_LEN - 1);
        return NULL;
    }
    if (!parse_hex_n(text, (size_t)(dots - text), start))
        return "bad start address (expected hex, e.g. 3FC88000..3FC880FF)";
    if (!kshell_parse_hex(dots + 2, end))
        return "bad end address (expected hex, e.g. 3FC88000..3FC880FF)";
    if (*end < *start)
        return "end address is below start address";
    return NULL;
}
