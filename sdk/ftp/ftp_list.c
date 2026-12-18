// FTP listings (see ftp_list.h).
#include "ftp_list.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void ftp_entries_free(ftp_entry *v, int n)
{
    if (!v) return;
    for (int i = 0; i < n; i++) free(v[i].name);
    free(v);
}

// Days since 1970-01-01 of a civil date (H. Hinnant's algorithm); no timegm, which the C
// library of the board may lack.
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + doe - 719468;
}

static time_t utc_time(int y, int mo, int d, int h, int mi, int s)
{
    return (time_t)(days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s);
}

static bool valid_date(int mo, int d, int h, int mi)
{
    return mo >= 1 && mo <= 12 && d >= 1 && d <= 31 && h >= 0 && h <= 23 && mi >= 0 && mi <= 59;
}

static bool skip_name(const char *name)
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

// Fill e with a copy of name[0..n). 1, or -1 with ENOMEM.
static int set_name(ftp_entry *e, const char *name, size_t n)
{
    char *d = malloc(n + 1);
    if (!d) { errno = ENOMEM; return -1; }
    memcpy(d, name, n);
    d[n] = 0;
    e->name = d;
    return 1;
}

// Digits of s[0..n) as a number; -1 if empty or not all digits.
static long number(const char *s, size_t n)
{
    if (n == 0 || n > 12) return -1;
    long v = 0;
    for (size_t i = 0; i < n; i++) {
        if (!isdigit((unsigned char)s[i])) return -1;
        v = v * 10 + (s[i] - '0');
    }
    return v;
}

int ftp_list_parse_mlsd(const char *line, ftp_entry *e)
{
    memset(e, 0, sizeof *e);
    e->size = -1;
    const char *sp = strchr(line, ' ');
    if (!sp || sp == line || sp[-1] != ';') return -1;
    const char *name = sp + 1;
    if (!*name) return -1;

    bool have_type = false, skip = false;
    int64_t size = -1, sizd = -1;
    const char *f = line;
    while (f < sp) {
        const char *semi = memchr(f, ';', (size_t)(sp - f));
        size_t flen = (size_t)(semi - f);
        const char *eq = memchr(f, '=', flen);
        if (eq) {
            size_t klen = (size_t)(eq - f), vlen = flen - klen - 1;
            const char *v = eq + 1;
            if (klen == 4 && strncasecmp(f, "type", 4) == 0) {
                have_type = true;
                if (vlen == 4 && strncasecmp(v, "file", 4) == 0) e->type = FTP_FILE;
                else if (vlen == 3 && strncasecmp(v, "dir", 3) == 0) e->type = FTP_DIR;
                else if ((vlen == 4 && (strncasecmp(v, "cdir", 4) == 0 || strncasecmp(v, "pdir", 4) == 0)))
                    skip = true;
                else if (vlen >= 14 && strncasecmp(v, "OS.unix=slink", 13) == 0) e->type = FTP_LINK;
                else if (vlen >= 15 && strncasecmp(v, "OS.unix=symlink", 15) == 0) e->type = FTP_LINK;
                else e->type = FTP_OTHER;
            } else if (klen == 4 && strncasecmp(f, "size", 4) == 0) {
                size = number(v, vlen);
            } else if (klen == 4 && strncasecmp(f, "sizd", 4) == 0) {
                sizd = number(v, vlen);
            } else if (klen == 6 && strncasecmp(f, "modify", 6) == 0 && vlen >= 14) {
                long y = number(v, 4), mo = number(v + 4, 2), d = number(v + 6, 2);
                long h = number(v + 8, 2), mi = number(v + 10, 2), s = number(v + 12, 2);
                if (y >= 0 && mo >= 0 && d >= 0 && h >= 0 && mi >= 0 && s >= 0 &&
                    valid_date((int)mo, (int)d, (int)h, (int)mi))
                    e->mtime = utc_time((int)y, (int)mo, (int)d, (int)h, (int)mi, (int)s);
            }
        }
        f = semi + 1;
    }
    if (!have_type) return -1;
    if (skip || skip_name(name)) return 0;
    e->size = size >= 0 ? size : sizd;
    return set_name(e, name, strlen(name));
}

static const char *const MONTHS = "janfebmaraprmayjunjulaugsepoctnovdec";

static int month_of(const char *s, size_t n)
{
    if (n != 3) return 0;
    for (int m = 0; m < 12; m++)
        if (strncasecmp(s, MONTHS + m * 3, 3) == 0) return m + 1;
    return 0;
}

// Whitespace-separated tokens of line: start and length of up to max of them.
static int tokens(const char *line, const char **start, size_t *len, int max)
{
    int n = 0;
    const char *p = line;
    while (n < max) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        start[n] = s;
        len[n] = (size_t)(p - s);
        n++;
    }
    return n;
}

// The text after the k-th token of line, without the blanks in front of it.
static const char *after_token(const char *line, int k)
{
    const char *p = line;
    for (int i = 0; i <= k; i++) {
        while (*p == ' ' || *p == '\t') p++;
        while (*p && *p != ' ' && *p != '\t') p++;
    }
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

static int parse_unix(const char *line, time_t now, ftp_entry *e)
{
    const char *tk[16];
    size_t tl[16];
    int nt = tokens(line, tk, tl, 16);
    // perms links [owner [group]] size month day time|year name
    for (int i = 2; i + 3 < nt; i++) {
        int mo = month_of(tk[i], tl[i]);
        long size = number(tk[i - 1], tl[i - 1]);
        long day = number(tk[i + 1], tl[i + 1]);
        if (!mo || size < 0 || day < 1 || day > 31) continue;
        const char *t = tk[i + 2];
        size_t n = tl[i + 2];
        int year = 0, hour = 0, min = 0;
        bool has_time = false;
        if (n == 4 && number(t, 4) >= 0) {
            year = (int)number(t, 4);
        } else if ((n == 5 || n == 4) && memchr(t, ':', n)) {
            const char *c = memchr(t, ':', n);
            long h = number(t, (size_t)(c - t)), m = number(c + 1, n - (size_t)(c - t) - 1);
            if (h < 0 || m < 0 || h > 23 || m > 59) continue;
            hour = (int)h;
            min = (int)m;
            has_time = true;
        } else {
            continue;
        }
        if (has_time) {
            struct tm tm;
            time_t nn = now;
            gmtime_r(&nn, &tm);
            year = tm.tm_year + 1900;
            // A date with no year is in the past: more than a day ahead means last year.
            if (utc_time(year, mo, (int)day, hour, min, 0) > now + 86400) year--;
        }
        e->mtime = utc_time(year, mo, (int)day, hour, min, 0);
        e->size = size;
        char c0 = line[0];
        e->type = c0 == 'd' ? FTP_DIR : c0 == 'l' ? FTP_LINK : c0 == '-' ? FTP_FILE : FTP_OTHER;
        if (e->type != FTP_FILE && e->type != FTP_DIR) e->size = e->type == FTP_LINK ? size : -1;
        const char *name = after_token(line, i + 2);
        size_t nlen = strlen(name);
        if (e->type == FTP_LINK) {
            const char *arrow = strstr(name, " -> ");
            if (arrow) nlen = (size_t)(arrow - name);
        }
        if (nlen == 0) return -1;
        char *tmp = strndup(name, nlen);
        if (!tmp) { errno = ENOMEM; return -1; }
        bool skip = skip_name(tmp);
        free(tmp);
        if (skip) return 0;
        return set_name(e, name, nlen);
    }
    return -1;
}

static int parse_dos(const char *line, ftp_entry *e)
{
    const char *tk[4];
    size_t tl[4];
    if (tokens(line, tk, tl, 4) < 4) return -1;
    // mm-dd-yy[yy]
    const char *d = tk[0];
    const char *d1 = memchr(d, '-', tl[0]);
    const char *d2 = d1 ? memchr(d1 + 1, '-', tl[0] - (size_t)(d1 - d) - 1) : NULL;
    if (!d1 || !d2) return -1;
    long mo = number(d, (size_t)(d1 - d)), dd = number(d1 + 1, (size_t)(d2 - d1 - 1));
    size_t ylen = tl[0] - (size_t)(d2 - d) - 1;
    long y = number(d2 + 1, ylen);
    if (y < 0 || (ylen != 2 && ylen != 4)) return -1;
    if (ylen == 2) y += y >= 70 ? 1900 : 2000;
    // hh:mm[AM|PM]
    const char *t = tk[1];
    const char *c = memchr(t, ':', tl[1]);
    if (!c || tl[1] < 5) return -1;
    long h = number(t, (size_t)(c - t)), mi = number(c + 1, 2);
    if (h < 0 || mi < 0) return -1;
    if (tl[1] >= 7) {
        bool pm = toupper((unsigned char)t[5]) == 'P';
        if (!pm && toupper((unsigned char)t[5]) != 'A') return -1;
        if (h < 1 || h > 12) return -1;
        h = h % 12 + (pm ? 12 : 0);
    }
    if (mo < 1 || dd < 1 || !valid_date((int)mo, (int)dd, (int)h, (int)mi)) return -1;
    if (tl[2] == 5 && strncasecmp(tk[2], "<DIR>", 5) == 0) {
        e->type = FTP_DIR;
        e->size = -1;
    } else {
        long size = number(tk[2], tl[2]);
        if (size < 0) return -1;
        e->type = FTP_FILE;
        e->size = size;
    }
    e->mtime = utc_time((int)y, (int)mo, (int)dd, (int)h, (int)mi, 0);
    const char *name = after_token(line, 2);
    size_t nlen = strlen(name);
    if (nlen == 0) return -1;
    if (nlen == 1 ? name[0] == '.' : (nlen == 2 && name[0] == '.' && name[1] == '.')) return 0;
    return set_name(e, name, nlen);
}

int ftp_list_parse_line(const char *line, time_t now, ftp_entry *e)
{
    memset(e, 0, sizeof *e);
    e->size = -1;
    while (*line == ' ') line++;
    if (!*line) return 0;
    if (strncasecmp(line, "total ", 6) == 0 && isdigit((unsigned char)line[6])) return 0;
    if (strchr("dlcbps-", line[0]) && strlen(line) > 10 && strchr("-rwxsStTl", line[1]))
        return parse_unix(line, now, e);
    if (isdigit((unsigned char)line[0])) return parse_dos(line, e);
    return -1;
}
