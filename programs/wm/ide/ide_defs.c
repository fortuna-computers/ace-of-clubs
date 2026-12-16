// ide_defs.c -- parse the helper's output and find the reference at a position (task 5.4g3).
#include "ide_defs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ide_defs_init(ide_defs *d)
{
    d->v = NULL;
    d->n = d->cap = 0;
}

void ide_defs_free(ide_defs *d)
{
    for (int i = 0; i < d->n; i++)
        free(d->v[i].path);
    free(d->v);
    ide_defs_init(d);
}

static char *dup_n(const char *s, size_t n)
{
    char *r = malloc(n + 1);
    if (r != NULL) {
        memcpy(r, s, n);
        r[n] = '\0';
    }
    return r;
}

static int number(const char **p, int *out)
{
    char *end;
    errno = 0;
    long v = strtol(*p, &end, 10);
    if (end == *p || errno != 0 || v < 1 || v > 1000000)
        return -1;
    *out = (int)v;
    *p = end;
    return 0;
}

int ide_defs_add_line(ide_defs *d, const char *line)
{
    int l, c, len, dl, dc;
    const char *p = line;
    if (number(&p, &l) != 0 || *p++ != ':' || number(&p, &c) != 0 || *p++ != ':'
        || number(&p, &len) != 0 || *p++ != ' ')
        goto bad;
    // The path may hold ':' and blanks: the last two ':'-separated numbers are the definition.
    const char *tail = strrchr(p, ':');
    if (tail == NULL || tail == p)
        goto bad;
    const char *mid = tail - 1;
    while (mid > p && *mid != ':')
        mid--;
    if (mid == p || *mid != ':')
        goto bad;
    const char *q = mid + 1;
    if (number(&q, &dl) != 0 || q != tail)
        goto bad;
    q = tail + 1;
    if (number(&q, &dc) != 0 || *q != '\0')
        goto bad;
    if (d->n == d->cap) {
        int cap = d->cap == 0 ? 64 : d->cap * 2;
        ide_def_ref *v = realloc(d->v, (size_t)cap * sizeof *v);
        if (v == NULL)
            return -1;
        d->v = v;
        d->cap = cap;
    }
    char *path = dup_n(p, (size_t)(mid - p));
    if (path == NULL)
        return -1;
    d->v[d->n++] = (ide_def_ref){ l - 1, c - 1, len, path, dl - 1, dc - 1 };
    return 0;
bad:
    errno = EINVAL;
    return -1;
}

int ide_defs_parse(ide_defs *d, const char *text, size_t len)
{
    int added = 0;
    size_t i = 0;
    while (i < len) {
        size_t e = i;
        while (e < len && text[e] != '\n')
            e++;
        size_t n = e - i;
        if (n > 0 && text[e - 1] == '\r')
            n--;
        if (n > 0) {
            char *line = dup_n(text + i, n);
            if (line == NULL)
                return -1;
            if (ide_defs_add_line(d, line) == 0) {
                added++;
            } else if (errno == EINVAL) {
                fprintf(stderr, "ide: skipped a malformed reference line: %.60s\n", line);
            } else {
                free(line);
                return -1;
            }
            free(line);
        }
        i = e + 1;
    }
    return added;
}

const ide_def_ref *ide_defs_find(const ide_defs *d, int line, int col)
{
    for (int i = 0; i < d->n; i++) {
        const ide_def_ref *r = &d->v[i];
        if (r->line == line && col >= r->col && col < r->col + r->len)
            return r;
    }
    return NULL;
}
