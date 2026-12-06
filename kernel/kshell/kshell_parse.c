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

// A decimal number of at most 4 digits at *p, which moves past it; -1 if
// there are no digits.
static int decimal(const char **p)
{
    int value = 0, digits = 0;
    while (isdigit((unsigned char)**p) && digits < 5) {
        value = value * 10 + (**p - '0');
        (*p)++;
        digits++;
    }
    return digits == 0 || digits > 4 ? -1 : value;
}

bool kshell_parse_size_report(const char *seq, size_t len, unsigned *rows, unsigned *cols)
{
    char text[24];
    if (len < 8 || len >= sizeof text || seq[0] != '\033')
        return false;
    memcpy(text, seq, len);
    text[len] = '\0';
    const char *p = text + 1;
    if (strncmp(p, "[8;", 3) != 0)
        return false;
    p += 3;
    int r = decimal(&p);
    if (r <= 0 || *p++ != ';')
        return false;
    int c = decimal(&p);
    if (c <= 0 || *p++ != 't' || *p != '\0')
        return false;
    *rows = (unsigned)r;
    *cols = (unsigned)c;
    return true;
}

static bool leap(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

const char *kshell_parse_datetime(const char *date, const char *time, struct tm *t)
{
    const char *p = date;
    int year = decimal(&p);
    int month = *p == '-' ? (p++, decimal(&p)) : -1;
    int day = *p == '-' ? (p++, decimal(&p)) : -1;
    if (year < 0 || month < 0 || day < 0 || *p != '\0')
        return "bad date (expected YYYY-MM-DD)";
    if (year < 2000 || year > 2099)
        return "the year must be 2000..2099";
    static const int days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12)
        return "the month must be 1..12";
    int month_days = days[month - 1] + (month == 2 && leap(year));
    if (day < 1 || day > month_days)
        return "no such day in that month";

    p = time;
    int hour = decimal(&p);
    int minute = *p == ':' ? (p++, decimal(&p)) : -1;
    int second = 0;
    if (*p == ':') {
        p++;
        second = decimal(&p);
    }
    if (hour < 0 || minute < 0 || second < 0 || *p != '\0')
        return "bad time (expected HH:MM or HH:MM:SS)";
    if (hour > 23 || minute > 59 || second > 59)
        return "the time must be 00:00:00..23:59:59";

    memset(t, 0, sizeof *t);
    t->tm_year = year - 1900;
    t->tm_mon = month - 1;
    t->tm_mday = day;
    t->tm_hour = hour;
    t->tm_min = minute;
    t->tm_sec = second;
    return NULL;
}
