#include "clock_parse.h"

#include <stdbool.h>
#include <stdio.h>

static const char *skip_spaces(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

// Read a number of min_digits..max_digits decimal digits at *s and move *s
// past it. False if there are too few or too many digits.
static bool read_number(const char **s, int min_digits, int max_digits, int *value)
{
    int digits = 0, n = 0;
    while (**s >= '0' && **s <= '9') {
        if (++digits > max_digits)
            return false;
        n = n * 10 + (**s - '0');
        (*s)++;
    }
    if (digits < min_digits)
        return false;
    *value = n;
    return true;
}

static bool read_char(const char **s, char c)
{
    if (**s != c)
        return false;
    (*s)++;
    return true;
}

static bool at_end(const char *s)
{
    return *skip_spaces(s) == '\0';
}

static int days_in_month(int year, int month)   // month 1..12
{
    static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : days[month - 1];
}

const char *clock_parse_date(const char *text, struct tm *t)
{
    const char *s = skip_spaces(text);
    int year, month, day;
    if (!read_number(&s, 4, 4, &year) || !read_char(&s, '-') || !read_number(&s, 1, 2, &month)
        || !read_char(&s, '-') || !read_number(&s, 1, 2, &day) || !at_end(s))
        return "expected YYYY-MM-DD, e.g. 2026-12-04";
    if (year < CLOCK_YEAR_MIN || year > CLOCK_YEAR_MAX)
        return "the year must be 2000 to 2099";
    if (month < 1 || month > 12)
        return "the month must be 1 to 12";
    if (day < 1 || day > days_in_month(year, month))
        return "that month has no such day";

    t->tm_year = year - 1900;
    t->tm_mon = month - 1;
    t->tm_mday = day;
    return NULL;
}

const char *clock_parse_time(const char *text, struct tm *t)
{
    const char *s = skip_spaces(text);
    int hour, min, sec = 0;
    if (!read_number(&s, 1, 2, &hour) || !read_char(&s, ':') || !read_number(&s, 1, 2, &min))
        return "expected HH:MM or HH:MM:SS, e.g. 14:30";
    if (read_char(&s, ':') && !read_number(&s, 1, 2, &sec))
        return "expected HH:MM or HH:MM:SS, e.g. 14:30";
    if (!at_end(s))
        return "expected HH:MM or HH:MM:SS, e.g. 14:30";
    if (hour > 23)
        return "the hour must be 0 to 23";
    if (min > 59)
        return "the minutes must be 0 to 59";
    if (sec > 59)
        return "the seconds must be 0 to 59";

    t->tm_hour = hour;
    t->tm_min = min;
    t->tm_sec = sec;
    return NULL;
}

const char *clock_parse_utc_offset(const char *text, int *minutes)
{
    const char *s = text;
    if (*s != '+' && *s != '-')
        return "expected +HH:MM or -HH:MM";
    int sign = *s++ == '-' ? -1 : 1;
    int hours, mins;
    if (!read_number(&s, 2, 2, &hours) || !read_char(&s, ':') || !read_number(&s, 2, 2, &mins)
        || *s != '\0')
        return "expected +HH:MM or -HH:MM";
    if (mins > 59)
        return "minutes must be 00 to 59";
    int total = sign * (hours * 60 + mins);
    if (total < -12 * 60 || total > 14 * 60)
        return "offset must be from -12:00 to +14:00";
    *minutes = total;
    return NULL;
}
