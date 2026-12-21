// newsrc: see newsrc.h.
#include "newsrc.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct nr_entry {
    char *raw;                  // a line kept as it is; NULL for a group
    nr_group_t g;
};

static int add_range(nr_group_t *g, size_t at, long lo, long hi)
{
    if (g->n == g->cap) {
        size_t cap = g->cap != 0 ? g->cap * 2 : 4;
        nr_range_t *p = realloc(g->r, cap * sizeof *p);
        if (p == NULL) {
            errno = ENOMEM;
            return -1;
        }
        g->r = p;
        g->cap = cap;
    }
    memmove(&g->r[at + 1], &g->r[at], (g->n - at) * sizeof *g->r);
    g->r[at].lo = lo;
    g->r[at].hi = hi;
    g->n++;
    return 0;
}

static void drop_range(nr_group_t *g, size_t at, size_t count)
{
    memmove(&g->r[at], &g->r[at + count], (g->n - at - count) * sizeof *g->r);
    g->n -= count;
}

// Adds lo..hi, joining every range it overlaps or touches.
static int insert(nr_group_t *g, long lo, long hi)
{
    size_t i = 0;
    while (i < g->n && g->r[i].hi < lo - 1)
        i++;
    size_t j = i;
    while (j < g->n && g->r[j].lo <= hi + 1) {
        if (g->r[j].lo < lo)
            lo = g->r[j].lo;
        if (g->r[j].hi > hi)
            hi = g->r[j].hi;
        j++;
    }
    if (j > i) {
        g->r[i].lo = lo;
        g->r[i].hi = hi;
        drop_range(g, i + 1, j - i - 1);
        return 0;
    }
    return add_range(g, i, lo, hi);
}

bool newsrc_is_read(const nr_group_t *g, long num)
{
    if (g == NULL)
        return false;
    for (size_t i = 0; i < g->n; i++)
        if (num >= g->r[i].lo && num <= g->r[i].hi)
            return true;
    return false;
}

int newsrc_mark(nr_group_t *g, long num, bool read)
{
    if (num < 1)
        return 0;
    if (read)
        return insert(g, num, num);
    for (size_t i = 0; i < g->n; i++) {
        nr_range_t *r = &g->r[i];
        if (num < r->lo || num > r->hi)
            continue;
        if (r->lo == r->hi)
            drop_range(g, i, 1);
        else if (num == r->lo)
            r->lo++;
        else if (num == r->hi)
            r->hi--;
        else {
            long hi = r->hi;
            r->hi = num - 1;
            return add_range(g, i + 1, num + 1, hi);
        }
        break;
    }
    return 0;
}

int newsrc_mark_upto(nr_group_t *g, long num)
{
    return num < 1 ? 0 : insert(g, 1, num);
}

long newsrc_unread(const nr_group_t *g, long low, long high)
{
    if (high < low)
        return 0;
    long n = high - low + 1;
    for (size_t i = 0; g != NULL && i < g->n; i++) {
        long a = g->r[i].lo > low ? g->r[i].lo : low;
        long b = g->r[i].hi < high ? g->r[i].hi : high;
        if (b >= a)
            n -= b - a + 1;
    }
    return n;
}

// ---- the list of lines ------------------------------------------------------------------

static struct nr_entry *new_entry(newsrc_t *nr)
{
    if (nr->n == nr->cap) {
        size_t cap = nr->cap != 0 ? nr->cap * 2 : 16;
        struct nr_entry *p = realloc(nr->e, cap * sizeof *p);
        if (p == NULL) {
            errno = ENOMEM;
            return NULL;
        }
        nr->e = p;
        nr->cap = cap;
    }
    struct nr_entry *e = &nr->e[nr->n++];
    memset(e, 0, sizeof *e);
    return e;
}

static void free_entry(struct nr_entry *e)
{
    free(e->raw);
    free(e->g.name);
    free(e->g.r);
}

void newsrc_free(newsrc_t *nr)
{
    for (size_t i = 0; i < nr->n; i++)
        free_entry(&nr->e[i]);
    free(nr->e);
    memset(nr, 0, sizeof *nr);
}

nr_group_t *newsrc_find(const newsrc_t *nr, const char *name)
{
    for (size_t i = 0; i < nr->n; i++)
        if (nr->e[i].raw == NULL && strcmp(nr->e[i].g.name, name) == 0)
            return &nr->e[i].g;
    return NULL;
}

nr_group_t *newsrc_group_at(const newsrc_t *nr, size_t k)
{
    for (size_t i = 0; i < nr->n; i++)
        if (nr->e[i].raw == NULL && k-- == 0)
            return &nr->e[i].g;
    return NULL;
}

nr_group_t *newsrc_subscribe(newsrc_t *nr, const char *name)
{
    if (name[0] == '\0' || strpbrk(name, " \t\r\n:!") != NULL) {
        errno = EINVAL;
        return NULL;
    }
    nr_group_t *g = newsrc_find(nr, name);
    if (g == NULL) {
        struct nr_entry *e = new_entry(nr);
        if (e == NULL)
            return NULL;
        e->g.name = strdup(name);
        if (e->g.name == NULL) {
            nr->n--;
            errno = ENOMEM;
            return NULL;
        }
        g = &e->g;
    }
    g->subscribed = true;
    return g;
}

void newsrc_unsubscribe(newsrc_t *nr, const char *name)
{
    nr_group_t *g = newsrc_find(nr, name);
    if (g != NULL)
        g->subscribed = false;
}

// ---- file -------------------------------------------------------------------------------

// Parses "1-5,7" into g; tokens that do not parse are dropped.
static int parse_ranges(nr_group_t *g, const char *s)
{
    while (*s != '\0') {
        while (*s == ',' || isspace((unsigned char)*s))
            s++;
        if (*s == '\0')
            break;
        char *end;
        long a = strtol(s, &end, 10);
        long b = a;
        bool ok = end != s;
        if (ok && *end == '-') {
            const char *q = end + 1;
            b = strtol(q, &end, 10);
            ok = end != q;
        }
        ok = ok && a >= 1 && b >= a && (*end == ',' || *end == '\0' || isspace((unsigned char)*end));
        if (ok && insert(g, a, b) != 0)
            return -1;
        if (!ok) {
            while (*end != '\0' && *end != ',')
                end++;
        }
        s = end;
    }
    return 0;
}

static int add_line(newsrc_t *nr, char *line)
{
    struct nr_entry *e = new_entry(nr);
    if (e == NULL)
        return -1;
    char *sep = strpbrk(line, ":! \t");
    bool group = sep != NULL && sep != line && (*sep == ':' || *sep == '!') && strncmp(line, "options ", 8) != 0;
    if (!group) {
        e->raw = strdup(line);
        if (e->raw == NULL) {
            nr->n--;
            errno = ENOMEM;
            return -1;
        }
        return 0;
    }
    size_t nlen = (size_t)(sep - line);     // the SDK's libc has no strndup
    e->g.name = malloc(nlen + 1);
    if (e->g.name != NULL) {
        memcpy(e->g.name, line, nlen);
        e->g.name[nlen] = '\0';
    }
    if (e->g.name == NULL) {
        nr->n--;
        errno = ENOMEM;
        return -1;
    }
    e->g.subscribed = *sep == ':';
    return parse_ranges(&e->g, sep + 1);
}

int newsrc_load(newsrc_t *nr, const char *path)
{
    memset(nr, 0, sizeof *nr);
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return errno == ENOENT ? 0 : -1;
    // The whole file in memory (the SDK's libc has no getline; a group's line can be long).
    char *buf = NULL;
    size_t len = 0, cap = 0;
    int rc = 0;
    for (;;) {
        if (len + 1 >= cap) {
            char *grown = realloc(buf, cap == 0 ? 4096 : cap * 2);
            if (grown == NULL) {
                errno = ENOMEM;
                rc = -1;
                break;
            }
            buf = grown;
            cap = cap == 0 ? 4096 : cap * 2;
        }
        size_t got = fread(buf + len, 1, cap - len - 1, f);
        if (got == 0)
            break;
        len += got;
    }
    if (rc == 0) {
        buf[len] = '\0';
        for (char *line = buf; *line != '\0' && rc == 0;) {
            char *nl = strchr(line, '\n');
            size_t ll = nl != NULL ? (size_t)(nl - line) : strlen(line);
            char keep = line[ll];
            line[ll] = '\0';
            if (ll > 0 && line[ll - 1] == '\r')
                line[ll - 1] = '\0';
            rc = add_line(nr, line) != 0 ? -1 : 0;
            line += ll + (keep == '\n' ? 1 : 0);
        }
    }
    free(buf);
    int err = errno;
    if (ferror(f))
        rc = -1;
    fclose(f);
    if (rc != 0) {
        newsrc_free(nr);
        errno = err != 0 ? err : EIO;
    }
    return rc;
}

int newsrc_save(const newsrc_t *nr, const char *path)
{
    char tmp[512];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    for (size_t i = 0; i < nr->n; i++) {
        const struct nr_entry *e = &nr->e[i];
        if (e->raw != NULL) {
            fprintf(f, "%s\n", e->raw);
            continue;
        }
        fprintf(f, "%s%c", e->g.name, e->g.subscribed ? ':' : '!');
        for (size_t k = 0; k < e->g.n; k++) {
            const nr_range_t *r = &e->g.r[k];
            if (r->lo == r->hi)
                fprintf(f, "%c%ld", k == 0 ? ' ' : ',', r->lo);
            else
                fprintf(f, "%c%ld-%ld", k == 0 ? ' ' : ',', r->lo, r->hi);
        }
        fputc('\n', f);
    }
    int bad = ferror(f);
    if (fclose(f) != 0 || bad) {
        int err = errno != 0 ? errno : EIO;
        remove(tmp);
        errno = err;
        return -1;
    }
    if (rename(tmp, path) != 0) {
        int err = errno;
        remove(tmp);
        errno = err;
        return -1;
    }
    return 0;
}
