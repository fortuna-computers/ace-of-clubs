// threads: see threads.h.
#include "threads.h"

#include <ctype.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ---- date -------------------------------------------------------------------------------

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

static int zone_offset(const char *z)
{
    static const struct { const char *name; int hours; } names[] = {
        { "UT", 0 }, { "UTC", 0 }, { "GMT", 0 }, { "Z", 0 },
        { "EST", -5 }, { "EDT", -4 }, { "CST", -6 }, { "CDT", -5 },
        { "MST", -7 }, { "MDT", -6 }, { "PST", -8 }, { "PDT", -7 },
    };
    if (*z == '+' || *z == '-') {
        int v = atoi(z + 1);
        int off = (v / 100) * 3600 + (v % 100) * 60;
        return *z == '-' ? -off : off;
    }
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        size_t l = strlen(names[i].name);
        if (strncasecmp(z, names[i].name, l) == 0 && !isalpha((unsigned char)z[l]))
            return names[i].hours * 3600;
    }
    return 0;
}

int64_t threads_parse_date(const char *s)
{
    static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    while (isspace((unsigned char)*s))
        s++;
    const char *comma = strchr(s, ',');
    if (comma != NULL && comma - s <= 4)            // "Tue,"
        s = comma + 1;
    int d, y, hh, mm, ss = 0, used = 0;
    char mon[4] = "";
    if (sscanf(s, " %d %3[A-Za-z] %d %d:%d%n", &d, mon, &y, &hh, &mm, &used) != 5)
        return 0;
    s += used;
    if (*s == ':') {
        int n2 = 0;
        if (sscanf(s, ":%d%n", &ss, &n2) == 1)
            s += n2;
    }
    int m = 0;
    for (int i = 0; i < 12; i++)
        if (strncasecmp(mon, months[i], 3) == 0)
            m = i + 1;
    if (m == 0 || d < 1 || d > 31 || hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 60)
        return 0;
    if (y < 50)
        y += 2000;
    else if (y < 1000)
        y += 1900;
    while (isspace((unsigned char)*s))
        s++;
    return days_from_civil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss - zone_offset(s);
}

// ---- tree -------------------------------------------------------------------------------

typedef struct { const char *id; size_t len; int idx; } id_t_;

static int cmp_id(const void *a, const void *b)
{
    const id_t_ *x = a, *y = b;
    size_t l = x->len < y->len ? x->len : y->len;
    int c = memcmp(x->id, y->id, l);
    if (c != 0)
        return c;
    if (x->len != y->len)
        return x->len < y->len ? -1 : 1;
    return x->idx - y->idx;
}

typedef struct { int parent; int64_t key; int idx; } sib_t;

static int cmp_sib(const void *a, const void *b)
{
    const sib_t *x = a, *y = b;
    if (x->parent != y->parent)
        return x->parent < y->parent ? -1 : 1;
    if (x->key != y->key)
        return x->key < y->key ? -1 : 1;
    return x->idx - y->idx;
}

// The next "<...>" id of *s; false at the end.
static bool next_id(const char **s, const char **id, size_t *len)
{
    const char *a = strchr(*s, '<');
    if (a == NULL)
        return false;
    const char *b = strchr(a, '>');
    if (b == NULL)
        return false;
    *id = a;
    *len = (size_t)(b - a) + 1;
    *s = b + 1;
    return true;
}

static int find_id(const id_t_ *ids, size_t n, const char *id, size_t len)
{
    size_t lo = 0, hi = n;
    id_t_ key = { id, len, -1 };
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = cmp_id(&ids[mid], &key);
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    // the first of equal ids has the smallest idx, so it sorts first
    if (lo < n && ids[lo].len == len && memcmp(ids[lo].id, id, len) == 0)
        return ids[lo].idx;
    return -1;
}

int threads_build(const thr_in_t *in, size_t n, int *parent, thr_row_t *rows)
{
    if (n == 0)
        return 0;
    id_t_ *ids = malloc(n * sizeof *ids);
    sib_t *sib = malloc(n * sizeof *sib);
    int64_t *newest = malloc(n * sizeof *newest);
    unsigned char *color = calloc(n, 1);
    int *first = malloc(n * sizeof *first), *stack = malloc(n * sizeof *stack);
    int *depth = malloc(n * sizeof *depth);
    int rc = -1;
    if (!ids || !sib || !newest || !color || !first || !stack || !depth) {
        errno = ENOMEM;
        goto done;
    }
    size_t nid = 0;
    for (size_t i = 0; i < n; i++) {
        const char *s = in[i].msgid;
        const char *id;
        size_t len;
        if (next_id(&s, &id, &len))
            ids[nid++] = (id_t_){ id, len, (int)i };
    }
    qsort(ids, nid, sizeof *ids, cmp_id);

    for (size_t i = 0; i < n; i++) {
        parent[i] = -1;
        const char *s = in[i].refs, *id;
        size_t len;
        while (next_id(&s, &id, &len)) {            // the last one present wins
            int p = find_id(ids, nid, id, len);
            if (p >= 0 && p != (int)i)
                parent[i] = p;
        }
    }

    // Break cycles: walk up from each article; meeting a node of the same walk closes a cycle.
    for (size_t i = 0; i < n; i++) {
        if (color[i] != 0)
            continue;
        int v = (int)i;
        while (v >= 0 && color[v] == 0) {
            color[v] = 1;                           // on this walk
            v = parent[v];
        }
        if (v >= 0 && color[v] == 1) {              // back on this walk: a cycle through v
            int c = v;
            do {
                int next = parent[c];
                parent[c] = -1;
                c = next;
            } while (c != v);
        }
        for (int w = (int)i; w >= 0 && color[w] == 1; w = parent[w])
            color[w] = 2;
    }

    for (size_t i = 0; i < n; i++)
        newest[i] = in[i].date;
    for (size_t i = 0; i < n; i++)                  // every ancestor is as new as its newest descendant
        for (int a = parent[i]; a >= 0; a = parent[a])
            if (newest[a] < in[i].date)
                newest[a] = in[i].date;

    for (size_t i = 0; i < n; i++) {
        sib[i].parent = parent[i];
        sib[i].idx = (int)i;
        sib[i].key = parent[i] < 0 ? -newest[i] : (int64_t)in[i].date;
    }
    qsort(sib, n, sizeof *sib, cmp_sib);
    for (size_t i = 0; i < n; i++)
        first[i] = -1;                              // first[p]: where p's children start in sib
    for (size_t i = 0; i < n; i++)
        if (sib[i].parent >= 0 && first[sib[i].parent] < 0)
            first[sib[i].parent] = (int)i;

    // Depth first, pushing children newest-last so the oldest pops first.
    size_t nrows = 0, sp = 0;
    size_t nroots = 0;
    while (nroots < n && sib[nroots].parent < 0)
        nroots++;
    for (size_t r = 0; r < nroots; r++) {
        int root = sib[r].idx;
        depth[root] = 0;
        stack[sp++] = root;
        while (sp > 0) {
            int v = stack[--sp];
            rows[nrows].idx = v;
            rows[nrows].depth = depth[v];
            nrows++;
            if (first[v] < 0)
                continue;
            size_t end = (size_t)first[v];
            while (end < n && sib[end].parent == v)
                end++;
            for (size_t k = end; k-- > (size_t)first[v];) {
                depth[sib[k].idx] = depth[v] + 1;
                stack[sp++] = sib[k].idx;
            }
        }
    }
    rc = 0;
done:
    free(ids);
    free(sib);
    free(newest);
    free(color);
    free(first);
    free(stack);
    free(depth);
    return rc;
}
