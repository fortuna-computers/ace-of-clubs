// rss_read: the read state of the RSS reader (17.14c). See rss_read.h.
#include "rss_read.h"

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint64_t feed, item;
} entry;

struct rss_read {
    entry *e;        // oldest first
    size_t n, cap;
    bool dirty;
};

static uint64_t fnv1a(const char *s)
{
    uint64_t h = 14695981039346656037ULL;
    for (; *s != '\0'; s++)
        h = (h ^ (unsigned char)*s) * 1099511628211ULL;
    return h;
}

rss_read *rss_read_new(void)
{
    return calloc(1, sizeof(rss_read));
}

void rss_read_free(rss_read *r)
{
    if (r != NULL)
        free(r->e);
    free(r);
}

bool rss_read_dirty(const rss_read *r)
{
    return r->dirty;
}

static ssize_t find(const rss_read *r, uint64_t feed, uint64_t item)
{
    for (size_t i = 0; i < r->n; i++)
        if (r->e[i].feed == feed && r->e[i].item == item)
            return (ssize_t)i;
    return -1;
}

static void remove_at(rss_read *r, size_t i)
{
    memmove(&r->e[i], &r->e[i + 1], (r->n - i - 1) * sizeof *r->e);
    r->n--;
}

static int append(rss_read *r, uint64_t feed, uint64_t item)
{
    if (r->n == r->cap) {
        size_t cap = r->cap != 0 ? r->cap * 2 : 64;
        entry *e = realloc(r->e, cap * sizeof *e);
        if (e == NULL)
            return -1;
        r->e = e;
        r->cap = cap;
    }
    r->e[r->n++] = (entry){ feed, item };
    // Keep the newest RSS_READ_PER_FEED of this feed.
    size_t count = 0, oldest = 0;
    for (size_t i = r->n; i-- > 0;)
        if (r->e[i].feed == feed) {
            count++;
            oldest = i;
        }
    if (count > RSS_READ_PER_FEED)
        remove_at(r, oldest);
    return 0;
}

bool rss_read_is(const rss_read *r, const char *feed_url, const char *key)
{
    if (key[0] == '\0')
        return false;
    return find(r, fnv1a(feed_url), fnv1a(key)) >= 0;
}

int rss_read_set(rss_read *r, const char *feed_url, const char *key, bool read)
{
    if (key[0] == '\0')
        return 0;
    uint64_t f = fnv1a(feed_url), k = fnv1a(key);
    ssize_t at = find(r, f, k);
    if (read && at < 0) {
        if (append(r, f, k) != 0)
            return -1;
        r->dirty = true;
    } else if (!read && at >= 0) {
        remove_at(r, (size_t)at);
        r->dirty = true;
    }
    return 0;
}

// Exactly 16 hex digits at s.
static bool hex16(const char *s, uint64_t *out)
{
    uint64_t v = 0;
    for (int i = 0; i < 16; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0)
            return false;
        v = v << 4 | (uint64_t)d;
    }
    *out = v;
    return true;
}

int rss_read_load(rss_read *r, const char *path)
{
    r->n = 0;
    r->dirty = false;
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
        return errno == ENOENT ? 0 : -1;
    char line[64];
    int rc = 0;
    while (fgets(line, sizeof line, fp) != NULL) {
        uint64_t f, k;
        if (strlen(line) < 33 || !hex16(line, &f) || line[16] != ' ' || !hex16(line + 17, &k))
            continue;
        // append() trims a feed over its limit; a duplicate line is skipped.
        if (find(r, f, k) < 0 && append(r, f, k) != 0) {
            rc = -1;
            break;
        }
    }
    fclose(fp);
    r->dirty = false;
    return rc;
}

int rss_read_save(rss_read *r, const char *path)
{
    char tmp[4096];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *fp = fopen(tmp, "w");
    if (fp == NULL)
        return -1;
    for (size_t i = 0; i < r->n; i++)
        fprintf(fp, "%016" PRIx64 " %016" PRIx64 "\n", r->e[i].feed, r->e[i].item);
    int err = ferror(fp) ? EIO : 0;
    if (fclose(fp) != 0 && err == 0)
        err = errno;
    if (err == 0 && rename(tmp, path) != 0)
        err = errno;
    if (err != 0) {
        remove(tmp);
        errno = err;
        return -1;
    }
    r->dirty = false;
    return 0;
}
