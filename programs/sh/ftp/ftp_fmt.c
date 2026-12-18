#include "ftp_fmt.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int ftp_fmt_long(const ftp_entry *e, char *out, size_t size)
{
    char type = e->type == FTP_DIR ? 'd' : e->type == FTP_LINK ? 'l' : '-';
    char sz[24], date[32];
    if (e->size < 0)
        strcpy(sz, "-");
    else
        snprintf(sz, sizeof sz, "%lld", (long long)e->size);
    if (e->mtime == 0) {
        strcpy(date, "?");
    } else {
        struct tm tm;
        time_t t = e->mtime;
        localtime_r(&t, &tm);
        strftime(date, sizeof date, "%Y-%m-%d %H:%M", &tm);
    }
    int n = snprintf(out, size, "%c%11s  %-16s  %s", type, sz, date, e->name);
    return n < 0 || (size_t)n >= size ? -1 : 0;
}

int ftp_split_words(char *line, char **argv, int max)
{
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        line[--len] = '\0';
    int n = 0;
    char *p = line;
    for (;;) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            break;
        if (n >= max)
            return -1;
        char *w = p, *o = p;       // the word is rewritten in place: o never passes p
        int quoted = 0;
        for (;;) {
            char c = *p;
            if (c == '\0') {
                if (quoted)
                    return -1;
                break;
            }
            if (c == '"') { quoted = !quoted; p++; continue; }
            if (quoted && c == '\\' && p[1] == '"') { *o++ = '"'; p += 2; continue; }
            if (!quoted && (c == ' ' || c == '\t'))
                break;
            *o++ = c;
            p++;
        }
        int at_end = *p == '\0';
        *o = '\0';
        argv[n++] = w;
        if (at_end)
            break;
        p++;
    }
    if (n < max)
        argv[n] = NULL;
    return n;
}
