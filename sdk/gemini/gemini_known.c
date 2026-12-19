// gemini: known hosts store.
#include "gemini_known.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hexv(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// "HOST:PORT\tHEX\tNUMBER" into e; 0 or -1.
static int parse_line(char *line, gemini_known_t *e)
{
    char *t1 = strchr(line, '\t');
    if (t1 == NULL)
        return -1;
    char *t2 = strchr(t1 + 1, '\t');
    if (t2 == NULL)
        return -1;
    size_t hl = (size_t)(t1 - line);
    if (hl == 0 || hl >= sizeof e->hostport || memchr(line, ':', hl) == NULL)
        return -1;
    if ((size_t)(t2 - t1 - 1) != 64)
        return -1;
    for (int i = 0; i < 32; i++) {
        int h = hexv(t1[1 + 2 * i]), l = hexv(t1[2 + 2 * i]);
        if (h < 0 || l < 0)
            return -1;
        e->sha[i] = (uint8_t)(h * 16 + l);
    }
    char *endp;
    errno = 0;
    long long na = strtoll(t2 + 1, &endp, 10);
    if (endp == t2 + 1 || errno != 0 || (*endp != '\0' && *endp != '\n' && *endp != '\r'))
        return -1;
    e->not_after = na;
    memcpy(e->hostport, line, hl);
    e->hostport[hl] = '\0';
    return 0;
}

int gemini_known_load(gemini_known_list *l, const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return errno == ENOENT ? 0 : -1;
    char line[512];
    int lineno = 0, rc = 0;
    while (fgets(line, sizeof line, f) != NULL) {
        lineno++;
        const char *s = line;
        while (*s == ' ' || *s == '\r' || *s == '\n')
            s++;
        if (*s == '\0')
            continue;
        gemini_known_t e;
        if (strchr(line, '\n') == NULL && !feof(f)) {   // a line longer than the buffer
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n')
                ;
            fprintf(stderr, "gemini: %s:%d: bad line\n", path, lineno);
            continue;
        }
        if (parse_line(line, &e) != 0) {
            fprintf(stderr, "gemini: %s:%d: bad line\n", path, lineno);
            continue;
        }
        if (gemini_known_set(l, e.hostport, e.sha, e.not_after) != 0) {
            rc = -1;
            break;
        }
    }
    int saved = errno;
    fclose(f);
    errno = saved;
    return rc;
}

int gemini_known_save(const gemini_known_list *l, const char *path)
{
    char tmp[512];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    for (size_t i = 0; i < l->n; i++) {
        const gemini_known_t *e = &l->v[i];
        fprintf(f, "%s\t", e->hostport);
        for (int k = 0; k < 32; k++)
            fprintf(f, "%02x", e->sha[k]);
        fprintf(f, "\t%lld\n", (long long)e->not_after);
    }
    int bad = ferror(f);
    if (fclose(f) != 0 || bad) {
        int saved = errno ? errno : EIO;
        remove(tmp);
        errno = saved;
        return -1;
    }
    if (rename(tmp, path) != 0) {
        int saved = errno;
        remove(tmp);
        errno = saved;
        return -1;
    }
    return 0;
}

static const gemini_known_t *find(const gemini_known_list *l, const char *hostport)
{
    for (size_t i = 0; i < l->n; i++)
        if (strcmp(l->v[i].hostport, hostport) == 0)
            return &l->v[i];
    return NULL;
}

gk_verdict gemini_known_check(const gemini_known_list *l, const char *hostport, const uint8_t sha[32], int64_t now)
{
    const gemini_known_t *e = find(l, hostport);
    if (e == NULL)
        return GK_NEW;
    if (memcmp(e->sha, sha, 32) == 0)
        return GK_KNOWN;
    return e->not_after < now ? GK_EXPIRED_REPLACED : GK_CHANGED;
}

int gemini_known_set(gemini_known_list *l, const char *hostport, const uint8_t sha[32], int64_t not_after)
{
    if (strlen(hostport) >= sizeof l->v[0].hostport) {
        errno = EINVAL;
        return -1;
    }
    gemini_known_t *e = (gemini_known_t *)find(l, hostport);
    if (e == NULL) {
        if (l->n == l->cap) {
            size_t cap = l->cap ? l->cap * 2 : 16;
            gemini_known_t *v = realloc(l->v, cap * sizeof *v);
            if (v == NULL) {
                errno = ENOMEM;
                return -1;
            }
            l->v = v;
            l->cap = cap;
        }
        e = &l->v[l->n++];
        strcpy(e->hostport, hostport);
    }
    memcpy(e->sha, sha, 32);
    e->not_after = not_after;
    return 0;
}

void gemini_known_free(gemini_known_list *l)
{
    free(l->v);
    l->v = NULL;
    l->n = l->cap = 0;
}
