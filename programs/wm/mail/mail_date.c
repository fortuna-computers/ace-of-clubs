// mail_date: see mail_date.h.
#include "mail_date.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Days from 1970-01-01 to y-m-d (proleptic Gregorian; H. Hinnant's algorithm).
static int64_t days_from_civil(int64_t y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

int64_t mail_parse_internaldate(const char *s)
{
    static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    while (*s == ' ')
        s++;
    int d, y, hh, mm, ss, off = 0;
    char mon[4] = "";
    if (sscanf(s, "%d-%3[A-Za-z]-%d %d:%d:%d", &d, mon, &y, &hh, &mm, &ss) != 6)
        return 0;
    int m = 0;
    for (int i = 0; i < 12; i++)
        if (strncasecmp(mon, months[i], 3) == 0)
            m = i + 1;
    if (m == 0 || d < 1 || d > 31 || hh > 23 || mm > 59 || ss > 60)
        return 0;
    const char *z = strchr(s, ' ');
    z = z != NULL ? strchr(z + 1, ' ') : NULL;
    if (z != NULL && (z[1] == '+' || z[1] == '-')) {
        int v = atoi(z + 2);
        off = (v / 100) * 3600 + (v % 100) * 60;
        if (z[1] == '-')
            off = -off;
    }
    return days_from_civil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss - off;
}
