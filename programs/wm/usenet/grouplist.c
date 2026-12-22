// grouplist: see grouplist.h.
#include "grouplist.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool wanted(const char *name)
{
    size_t len = strlen(name);
    if (len == 0 || len >= GLIST_NAME_MAX || name[0] == '.' || name[len - 1] == '.'
        || strstr(name, "..") != NULL || strstr(name, "binaries") != NULL)
        return false;
    for (const unsigned char *p = (const unsigned char *)name; *p != '\0'; p++)
        if (*p <= ' ' || *p == 0x7f || *p == ':' || *p == '!')
            return false;
    return true;
}

// Room for one more offset.
static int grow_off(glist_t *l)
{
    if (l->n < l->offcap)
        return 0;
    size_t cap = l->offcap != 0 ? l->offcap * 2 : 256;
    size_t *off = realloc(l->off, cap * sizeof *off);
    if (off == NULL)
        return -1;
    l->off = off;
    l->offcap = cap;
    return 0;
}

int glist_add(glist_t *l, const char *name)
{
    if (!wanted(name))
        return 0;
    size_t need = strlen(name) + 1;
    if (l->len + need > l->cap) {
        size_t cap = l->cap != 0 ? l->cap * 2 : 4096;
        while (cap < l->len + need)
            cap *= 2;
        char *buf = realloc(l->buf, cap);
        if (buf == NULL) {
            errno = ENOMEM;
            return -1;
        }
        l->buf = buf;
        l->cap = cap;
    }
    if (grow_off(l) < 0) {
        errno = ENOMEM;
        return -1;
    }
    l->off[l->n++] = l->len;
    memcpy(l->buf + l->len, name, need);
    l->len += need;
    return 0;
}

// '.' sorts before every other character, so a branch and all that is under it stay together
// ("comp.lang", "comp.lang.c", then "comp.lang-x").
static int rank(char c)
{
    return c == '\0' ? 0 : c == '.' ? 1 : (unsigned char)c + 2;
}

static int name_cmp(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    while (*x != '\0' && *x == *y) {
        x++;
        y++;
    }
    return rank(*x) - rank(*y);
}

int glist_finish(glist_t *l)
{
    l->names = malloc((l->n != 0 ? l->n : 1) * sizeof *l->names);
    if (l->names == NULL) {
        errno = ENOMEM;
        return -1;
    }
    for (size_t i = 0; i < l->n; i++)
        l->names[i] = l->buf + l->off[i];
    free(l->off);
    l->off = NULL;
    l->offcap = 0;
    // A saved file is in order already: sorting it again would cost seconds on the board.
    for (size_t i = 1; i < l->n; i++)
        if (name_cmp(&l->names[i - 1], &l->names[i]) > 0) {
            qsort(l->names, l->n, sizeof *l->names, name_cmp);
            break;
        }
    size_t kept = 0;
    for (size_t i = 0; i < l->n; i++)
        if (kept == 0 || strcmp(l->names[kept - 1], l->names[i]) != 0)
            l->names[kept++] = l->names[i];
    l->n = kept;
    return 0;
}

// The whole file, NUL-terminated. NULL with errno.
static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return NULL;
    char *p = NULL;
    size_t n = 0, cap = 0;
    int err = 0;
    for (;;) {
        if (cap - n < 4096) {
            cap = cap != 0 ? cap * 2 : 16384;
            char *grown = realloc(p, cap);
            if (grown == NULL) {
                err = ENOMEM;
                break;
            }
            p = grown;
        }
        size_t got = fread(p + n, 1, cap - n - 1, f);
        n += got;
        if (got == 0) {
            if (ferror(f))
                err = errno != 0 ? errno : EIO;
            break;
        }
    }
    fclose(f);
    if (err != 0) {
        free(p);
        errno = err;
        return NULL;
    }
    p[n] = '\0';
    *len = n;
    return p;
}

int glist_load(glist_t *l, const char *path)
{
    memset(l, 0, sizeof *l);
    size_t len;
    char *text = read_all(path, &len);
    if (text == NULL)
        return -1;
    l->buf = text;                      // the lines are split in place
    l->len = l->cap = len;
    int err = 0;
    for (char *p = text, *end = text + len; p < end && err == 0;) {
        char *nl = memchr(p, '\n', (size_t)(end - p));
        char *next = nl != NULL ? nl + 1 : end;
        if (nl != NULL)
            *nl = '\0';
        if (p == text) {
            if (strncmp(p, "# ", 2) != 0)
                err = EINVAL;
            else
                snprintf(l->server, sizeof l->server, "%s", p + 2);
        } else if (wanted(p)) {
            if (grow_off(l) < 0)
                err = ENOMEM;
            else
                l->off[l->n++] = (size_t)(p - text);
        }
        p = next;
    }
    if (err == 0 && len == 0)
        err = EINVAL;
    if (err == 0 && glist_finish(l) < 0)
        err = ENOMEM;
    if (err != 0) {
        glist_free(l);
        errno = err;
        return -1;
    }
    return 0;
}

int glist_save(const glist_t *l, const char *path)
{
    char tmp[256];
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.tmp", path) >= sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    bool ok = fprintf(f, "# %s\n", l->server) >= 0;
    for (size_t i = 0; ok && i < l->n; i++)
        ok = fputs(l->names[i], f) >= 0 && fputc('\n', f) != EOF;
    int err = ok ? 0 : errno;
    if (fclose(f) != 0 && err == 0)
        err = errno;
    if (err == 0 && rename(tmp, path) != 0)
        err = errno;
    if (err != 0) {
        remove(tmp);
        errno = err;
        return -1;
    }
    return 0;
}

void glist_free(glist_t *l)
{
    free(l->buf);
    free(l->off);
    free(l->names);
    memset(l, 0, sizeof *l);
}

static bool matches(const char *name, const char *filter)
{
    if (filter[0] == '\0')
        return true;
    for (; *name != '\0'; name++) {
        size_t i = 0;
        while (filter[i] != '\0' && tolower((unsigned char)name[i]) == tolower((unsigned char)filter[i]))
            i++;
        if (filter[i] == '\0')
            return true;
    }
    return false;
}

// The first name under "prefix." (every name there starts with it, and they are together).
static size_t first_under(const glist_t *l, const char *prefix, size_t plen)
{
    size_t lo = 0, hi = l->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *s = l->names[mid];
        size_t i = 0;
        while (i < plen && s[i] == prefix[i])
            i++;
        int d = i < plen ? rank(s[i]) - rank(prefix[i]) : rank(s[plen]) - rank('.');
        if (d < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

int glist_children(const glist_t *l, const char *prefix, size_t plen, const char *filter,
                   glist_child_cb cb, void *arg)
{
    glist_child_t c = { 0 };
    size_t start = plen != 0 ? plen + 1 : 0;
    for (size_t i = plen != 0 ? first_under(l, prefix, plen) : 0; i < l->n; i++) {
        const char *s = l->names[i];
        if (plen != 0 && (strncmp(s, prefix, plen) != 0 || s[plen] != '.'))
            break;
        if (!matches(s, filter))
            continue;
        size_t len = start + strcspn(s + start, ".");
        if (c.name == NULL || len != c.len || memcmp(s, c.name, len) != 0) {
            if (c.name != NULL) {
                int rc = cb(&c, arg);
                if (rc != 0)
                    return rc;
            }
            c = (glist_child_t){ .name = s, .len = len };
        }
        if (s[len] == '\0')
            c.group = true;
        else
            c.below++;
    }
    return c.name != NULL ? cb(&c, arg) : 0;
}

size_t glist_count(const glist_t *l, const char *filter)
{
    size_t n = 0;
    for (size_t i = 0; i < l->n; i++)
        n += matches(l->names[i], filter);
    return n;
}

int glist_parse_major(const char *val, char out[][GLIST_NAME_MAX], int max)
{
    static const char sep[] = " ,\t";
    int n = 0;
    for (const char *p = val + strspn(val, sep); *p != '\0'; p += strspn(p, sep)) {
        size_t len = strcspn(p, sep);
        const char *word = p;
        p += len;
        char name[GLIST_NAME_MAX];
        bool fits = len < sizeof name;
        if (fits) {
            memcpy(name, word, len);
            name[len] = '\0';
        }
        if (!fits || !wanted(name) || strchr(name, '.') != NULL) {
            fprintf(stderr, "usenet: [usenet] major: \"%.*s\" is not a top-level hierarchy: left out\n",
                    (int)len, word);
            continue;
        }
        int i = 0;
        while (i < n && strcmp(out[i], name) != 0)
            i++;
        if (i < n)
            continue;
        if (n == max) {
            fprintf(stderr, "usenet: [usenet] major: only the first %d names are used\n", max);
            break;
        }
        memcpy(out[n++], name, len + 1);
    }
    return n;
}

size_t glist_order_major(glist_child_t *c, size_t n, char major[][GLIST_NAME_MAX], int nmajor)
{
    size_t done = 0;
    for (int i = 0; i < nmajor; i++) {
        size_t len = strlen(major[i]);
        for (size_t k = done; k < n; k++) {
            if (c[k].len != len || memcmp(c[k].name, major[i], len) != 0)
                continue;
            glist_child_t found = c[k];
            memmove(&c[done + 1], &c[done], (k - done) * sizeof *c);
            c[done++] = found;
            break;
        }
    }
    return done;
}
