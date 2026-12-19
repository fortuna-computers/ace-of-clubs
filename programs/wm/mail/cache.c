// cache: see cache.h.
#include "cache.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAGIC "MAILIDX1"

int cache_path(char *path, size_t n, const char *root, const char *user, const char *folder_raw)
{
    if (user == NULL || user[0] == '\0' || folder_raw == NULL || folder_raw[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    size_t k = (size_t)snprintf(path, n, "%s/", root);
    for (int part = 0; part < 2; part++) {
        const char *s = part == 0 ? user : folder_raw;
        for (size_t i = 0; s[i] != '\0'; i++) {
            unsigned char ch = (unsigned char)s[i];
            int plain = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                        ch == '.' || ch == '_' || ch == '@' || ch == '+' || ch == '-';
            if (ch == '.' && i == 0)
                plain = 0;
            size_t need = plain ? 1 : 3;
            if (k + need + 6 >= n) {   // room for "/" or ".idx" and the NUL
                errno = ENAMETOOLONG;
                return -1;
            }
            if (plain)
                path[k++] = (char)ch;
            else
                k += (size_t)snprintf(path + k, 4, "%%%02X", ch);
        }
        path[k++] = part == 0 ? '/' : '\0';
        if (part == 0 && k >= n) {
            errno = ENAMETOOLONG;
            return -1;
        }
    }
    k--;
    if (k + 5 > n) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(path + k, ".idx", 5);
    return 0;
}

static int grow(cache_t *c, size_t need)
{
    if (need <= c->cap)
        return 0;
    size_t cap = c->cap != 0 ? c->cap : 32;
    while (cap < need)
        cap *= 2;
    cache_msg_t *m = realloc(c->msg, cap * sizeof *m);
    if (m == NULL)
        return -1;
    c->msg = m;
    c->cap = cap;
    return 0;
}

// Copies s into dst (size n), tabs and line breaks becoming spaces, cut at a UTF-8 boundary.
static void clean_copy(char *dst, size_t n, const char *s)
{
    size_t k = 0;
    for (; s[k] != '\0' && k < n - 1; k++)
        dst[k] = (s[k] == '\t' || s[k] == '\r' || s[k] == '\n') ? ' ' : s[k];
    if (s[k] != '\0')
        while (k > 0 && ((unsigned char)dst[k] & 0xC0) == 0x80)   // cut inside a sequence: step back
            k--;
    dst[k] = '\0';
}

void cache_free(cache_t *c)
{
    free(c->msg);
    memset(c, 0, sizeof *c);
}

void cache_reset(cache_t *c, uint32_t uidvalidity)
{
    c->n = 0;
    c->uidvalidity = uidvalidity;
}

uint32_t cache_top_uid(const cache_t *c)
{
    return c->n != 0 ? c->msg[c->n - 1].uid : 0;
}

static void corrupt(const char *path, int line, const char *why)
{
    fprintf(stderr, "mail cache: %s line %d: %s; reading as empty\n", path, line, why);
}

int cache_load(const char *path, cache_t *c)
{
    memset(c, 0, sizeof *c);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno != ENOENT)
            fprintf(stderr, "mail cache: %s: %s; reading as empty\n", path, strerror(errno));
        return 0;
    }
    char line[1024];
    int ln = 0;
    int bad = 0;
    uint32_t last = 0;
    while (!bad && fgets(line, sizeof line, f) != NULL) {
        ln++;
        size_t len = strlen(line);
        if (len == 0 || line[len - 1] != '\n') {
            corrupt(path, ln, "line too long or cut short");
            bad = 1;
            break;
        }
        line[len - 1] = '\0';
        if (ln == 1) {
            char *tab = strchr(line, '\t');
            char *end;
            if (tab == NULL || (size_t)(tab - line) != strlen(MAGIC) || strncmp(line, MAGIC, strlen(MAGIC)) != 0) {
                corrupt(path, ln, "not a header cache");
                bad = 1;
                break;
            }
            c->uidvalidity = (uint32_t)strtoul(tab + 1, &end, 10);
            if (end == tab + 1 || *end != '\0') {
                corrupt(path, ln, "bad UIDVALIDITY");
                bad = 1;
            }
            continue;
        }
        char *fld[5];
        char *p = line;
        int i;
        for (i = 0; i < 5; i++) {
            fld[i] = p;
            if (i < 4) {
                p = strchr(p, '\t');
                if (p == NULL)
                    break;
                *p++ = '\0';
            }
        }
        char *e1 = "", *e2 = "", *e3 = "";
        unsigned long uid = i == 5 ? strtoul(fld[0], &e1, 10) : 0;
        unsigned long flags = i == 5 ? strtoul(fld[1], &e2, 10) : 0;
        long long date = i == 5 ? strtoll(fld[2], &e3, 10) : 0;
        if (i != 5 || uid == 0 || uid <= last || *fld[0] == '\0' || *e1 != '\0' || *fld[1] == '\0' || *e2 != '\0' ||
            *fld[2] == '\0' || *e3 != '\0') {
            corrupt(path, ln, "bad message line");
            bad = 1;
            break;
        }
        if (grow(c, c->n + 1) != 0) {
            fclose(f);
            cache_free(c);
            return -1;
        }
        cache_msg_t *m = &c->msg[c->n++];
        m->uid = (uint32_t)uid;
        m->flags = (uint32_t)flags;
        m->date = date;
        clean_copy(m->from, sizeof m->from, fld[3]);
        clean_copy(m->subject, sizeof m->subject, fld[4]);
        last = m->uid;
    }
    if (!bad && ln == 0)
        corrupt(path, 0, "empty file"), bad = 1;
    fclose(f);
    if (bad)
        cache_reset(c, 0);
    return 0;
}

static int mkdir_parents(const char *path)
{
    char tmp[512];
    size_t len = strlen(path);
    if (len >= sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(tmp, path, len + 1);
    char *slash = strrchr(tmp, '/');
    if (slash == NULL || slash == tmp)
        return 0;
    *slash = '\0';
    for (char *p = tmp + 1; ; p++) {
        if (*p == '/' || *p == '\0') {
            char saved = *p;
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                return -1;
            *p = saved;
            if (saved == '\0')
                break;
        }
    }
    return 0;
}

int cache_save(const char *path, const cache_t *c)
{
    char tmp[512];
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.tmp", path) >= sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (mkdir_parents(path) != 0)
        return -1;
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    int ok = fprintf(f, "%s\t%lu\n", MAGIC, (unsigned long)c->uidvalidity) > 0;
    for (size_t i = 0; ok && i < c->n; i++) {
        const cache_msg_t *m = &c->msg[i];
        ok = fprintf(f, "%lu\t%lu\t%lld\t%s\t%s\n", (unsigned long)m->uid, (unsigned long)m->flags,
                     (long long)m->date, m->from, m->subject) > 0;
    }
    if (fflush(f) != 0)
        ok = 0;
    int err = ok ? 0 : errno;
    if (fclose(f) != 0 && ok) {
        ok = 0;
        err = errno;
    }
    if (!ok || rename(tmp, path) != 0) {
        err = ok ? errno : err;
        remove(tmp);
        errno = err;
        return -1;
    }
    return 0;
}

static int cmp_msg(const void *a, const void *b)
{
    uint32_t x = ((const cache_msg_t *)a)->uid, y = ((const cache_msg_t *)b)->uid;
    return x < y ? -1 : x > y;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

int cache_merge_headers(cache_t *c, const cache_msg_t *msgs, size_t n)
{
    size_t old = c->n;
    if (grow(c, c->n + n) != 0)
        return -1;
    int added = 0;
    for (size_t i = 0; i < n; i++) {
        if (msgs[i].uid == 0 || bsearch(&msgs[i], c->msg, old, sizeof *c->msg, cmp_msg) != NULL)
            continue;
        cache_msg_t *m = &c->msg[c->n++];
        *m = msgs[i];
        clean_copy(m->from, sizeof m->from, msgs[i].from);
        clean_copy(m->subject, sizeof m->subject, msgs[i].subject);
        added++;
    }
    // sort, then remove duplicates among the new ones (the cached part is already unique)
    qsort(c->msg, c->n, sizeof *c->msg, cmp_msg);
    size_t k = 0;
    for (size_t i = 0; i < c->n; i++)
        if (k == 0 || c->msg[i].uid != c->msg[k - 1].uid)
            c->msg[k++] = c->msg[i];
    added -= (int)(c->n - k);
    c->n = k;
    if (c->n > CACHE_MAX_MSGS) {
        size_t drop = c->n - CACHE_MAX_MSGS;
        memmove(c->msg, c->msg + drop, CACHE_MAX_MSGS * sizeof *c->msg);
        c->n = CACHE_MAX_MSGS;
    }
    return added;
}

int cache_set_flags(cache_t *c, uint32_t uid, uint32_t flags)
{
    cache_msg_t key = { .uid = uid };
    cache_msg_t *m = bsearch(&key, c->msg, c->n, sizeof *c->msg, cmp_msg);
    if (m == NULL) {
        errno = ENOENT;
        return -1;
    }
    m->flags = flags;
    return 0;
}

int cache_remove(cache_t *c, uint32_t uid)
{
    for (size_t i = 0; i < c->n; i++)
        if (c->msg[i].uid == uid) {
            memmove(&c->msg[i], &c->msg[i + 1], (c->n - i - 1) * sizeof c->msg[0]);
            c->n--;
            return 0;
        }
    errno = ENOENT;
    return -1;
}

size_t cache_drop_missing(cache_t *c, const uint32_t *uids, size_t n)
{
    uint32_t *sorted = malloc((n != 0 ? n : 1) * sizeof *sorted);
    if (sorted == NULL)
        return 0;   // keeping a stale header is harmless; the next sync retries
    memcpy(sorted, uids, n * sizeof *sorted);
    qsort(sorted, n, sizeof *sorted, cmp_u32);
    size_t k = 0;
    for (size_t i = 0; i < c->n; i++)
        if (bsearch(&c->msg[i].uid, sorted, n, sizeof *sorted, cmp_u32) != NULL)
            c->msg[k++] = c->msg[i];
    size_t dropped = c->n - k;
    c->n = k;
    free(sorted);
    return dropped;
}
