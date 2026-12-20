// rss: RFC 822 and RFC 3339 dates (feeds use both), to UTC.
#include <ctype.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>

#include "rss_internal.h"

// Days since 1970-01-01 of a proleptic Gregorian date (Howard Hinnant's days_from_civil).
// There is no timegm in the ABI.
static long long days_from_civil(long y, unsigned m, unsigned d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (long long)era * 146097 + (long long)doe - 719468;
}

static int days_in_month(long y, int m)
{
    static const char dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)))
        return 29;
    return dim[m - 1];
}

// Read 1..maxd digits; -1 when there are none.
static int num(const char **s, int maxd)
{
    int v = 0, n = 0;
    while (n < maxd && isdigit((unsigned char)**s)) {
        v = v * 10 + (**s - '0');
        (*s)++;
        n++;
    }
    return n ? v : -1;
}

static void skip_blanks(const char **s)
{
    while (**s == ' ' || **s == '\t' || **s == '\r' || **s == '\n')
        (*s)++;
}

// Zone offset in seconds east of UTC; false when unknown. s is at the zone (maybe empty).
static bool zone(const char *s, int *off)
{
    static const struct { const char *name; int hours; } z[] = {
        {"GMT", 0}, {"UTC", 0}, {"UT", 0}, {"Z", 0}, {"EST", -5}, {"EDT", -4}, {"CST", -6},
        {"CDT", -5}, {"MST", -7}, {"MDT", -6}, {"PST", -8}, {"PDT", -7},
    };
    skip_blanks(&s);
    if (*s == 0) {
        *off = 0;
        return true;
    }
    if (*s == '+' || *s == '-') {
        int sign = *s++ == '-' ? -1 : 1;
        int hh = num(&s, 2);
        if (hh < 0 || hh > 23)
            return false;
        if (*s == ':')
            s++;
        int mm = 0;
        if (isdigit((unsigned char)*s)) {
            mm = num(&s, 2);
            if (mm < 0 || mm > 59)
                return false;
        }
        *off = sign * (hh * 3600 + mm * 60);
        return true;
    }
    size_t len = 0;
    while (isalpha((unsigned char)s[len]))
        len++;
    if (len == 0)
        return false;
    for (size_t i = 0; i < sizeof z / sizeof z[0]; i++)
        if (strlen(z[i].name) == len && strncasecmp(s, z[i].name, len) == 0) {
            *off = z[i].hours * 3600;
            return true;
        }
    if (len == 1) {     // military zones: RFC 822 got the signs wrong, so everyone reads them as UTC
        *off = 0;
        return true;
    }
    return false;
}

static int finish(long y, int mo, int d, int h, int mi, int sec, const char *zs, time_t *out)
{
    int off;
    if (mo < 1 || mo > 12 || d < 1 || d > days_in_month(y, mo) || h < 0 || h > 23 || mi < 0 || mi > 59 || sec < 0 || sec > 60)
        return -1;
    if (!zone(zs, &off))
        return -1;
    *out = (time_t)(days_from_civil(y, (unsigned)mo, (unsigned)d) * 86400LL + h * 3600 + mi * 60 + sec - off);
    return 0;
}

static int rfc3339(const char *s, time_t *out)
{
    long y = num(&s, 4);
    if (y < 0 || *s++ != '-')
        return -1;
    int mo = num(&s, 2);
    if (mo < 0 || *s++ != '-')
        return -1;
    int d = num(&s, 2);
    if (d < 0)
        return -1;
    int h = 0, mi = 0, sec = 0;
    if (*s == 'T' || *s == 't' || *s == ' ') {
        s++;
        h = num(&s, 2);
        if (h < 0 || *s++ != ':')
            return -1;
        mi = num(&s, 2);
        if (mi < 0)
            return -1;
        if (*s == ':') {
            s++;
            sec = num(&s, 2);
            if (sec < 0)
                return -1;
            if (*s == '.' || *s == ',') {
                s++;
                while (isdigit((unsigned char)*s))
                    s++;
            }
        }
    }
    return finish(y, mo, d, h, mi, sec, s, out);
}

static int rfc822(const char *s, time_t *out)
{
    int d = num(&s, 2);
    if (d < 0)
        return -1;
    skip_blanks(&s);
    static const char names[] = "janfebmaraprmayjunjulaugsepoctnovdec";
    int mo = 0;
    if (isalpha((unsigned char)s[0]) && isalpha((unsigned char)s[1]) && isalpha((unsigned char)s[2])) {
        char m[3] = {(char)tolower((unsigned char)s[0]), (char)tolower((unsigned char)s[1]), (char)tolower((unsigned char)s[2])};
        for (int i = 0; i < 12; i++)
            if (memcmp(m, names + 3 * i, 3) == 0)
                mo = i + 1;
        s += 3;
        while (isalpha((unsigned char)*s))      // "December"
            s++;
    }
    if (mo == 0)
        return -1;
    skip_blanks(&s);
    const char *ys = s;
    long y = num(&s, 4);
    if (y < 0)
        return -1;
    if (s - ys == 2)
        y += y < 50 ? 2000 : 1900;
    else if (s - ys == 3)
        y += 1900;
    skip_blanks(&s);
    int h = 0, mi = 0, sec = 0;
    if (isdigit((unsigned char)*s)) {
        h = num(&s, 2);
        if (h < 0 || *s++ != ':')
            return -1;
        mi = num(&s, 2);
        if (mi < 0)
            return -1;
        if (*s == ':') {
            s++;
            sec = num(&s, 2);
            if (sec < 0)
                return -1;
        }
    }
    return finish(y, mo, d, h, mi, sec, s, out);
}

int rss__date(const char *s, time_t *out)
{
    skip_blanks(&s);
    if (isdigit((unsigned char)s[0]) && isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3]) && s[4] == '-')
        return rfc3339(s, out);
    if (isalpha((unsigned char)*s)) {       // the weekday: "Sat," or "Saturday,"
        const char *c = strchr(s, ',');
        if (!c)
            return -1;
        s = c + 1;
        skip_blanks(&s);
    }
    return rfc822(s, out);
}
