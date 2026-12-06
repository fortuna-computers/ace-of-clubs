#include "tty_report.h"

#define ESC 0x1b
#define SIZE_MAX_VALUE 9999

// Read decimal digits at *i; returns false if there are none or too many.
static bool read_number(const char *bytes, size_t len, size_t *i, unsigned *value)
{
    size_t start = *i;
    unsigned v = 0;
    while (*i < len && bytes[*i] >= '0' && bytes[*i] <= '9') {
        if (*i - start == 5)
            return false;
        v = v * 10 + (unsigned)(bytes[*i] - '0');
        (*i)++;
    }
    *value = v;
    return *i > start;
}

size_t tty_report_size(const char *bytes, size_t len, unsigned *rows, unsigned *cols)
{
    static const char prefix[] = { ESC, '[', '8', ';' };
    if (len < sizeof prefix)
        return 0;
    for (size_t k = 0; k < sizeof prefix; k++)
        if (bytes[k] != prefix[k])
            return 0;
    size_t i = sizeof prefix;
    unsigned r, c;
    if (!read_number(bytes, len, &i, &r) || i >= len || bytes[i++] != ';')
        return 0;
    if (!read_number(bytes, len, &i, &c) || i >= len || bytes[i++] != 't')
        return 0;
    if (r >= 1 && r <= SIZE_MAX_VALUE && c >= 1 && c <= SIZE_MAX_VALUE) {
        *rows = r;
        *cols = c;
    }
    return i;
}

bool tty_report_incomplete(const char *bytes, size_t len)
{
    // Look at the last ESC only: anything before it is either finished or
    // was cut by a new sequence.
    size_t i = len;
    while (i > 0 && bytes[i - 1] != ESC)
        i--;
    if (i == 0)
        return false;
    if (i == len)
        return true;   // ESC is the last byte
    if (bytes[i] != '[' && bytes[i] != 'O')
        return false;  // ESC plus a key (Alt+key): complete
    for (size_t k = i + 1; k < len; k++)
        if (bytes[k] >= 0x40 && bytes[k] <= 0x7e)
            return false;   // final byte
    return true;
}
