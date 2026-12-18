// ftp_queue.c: see ftp_queue.h.
#include "ftp_queue.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

struct fq {
    fq_item *v;
    int head, n, cap;   // v[head .. head + n) wait
    int added, taken;
    int64_t bytes;
};

fq *fq_new(void) { return calloc(1, sizeof(fq)); }

void fq_item_free(fq_item *it)
{
    free(it->local);
    free(it->remote);
    it->local = it->remote = NULL;
}

void fq_clear(fq *q)
{
    for (int i = 0; i < q->n; i++)
        fq_item_free(&q->v[q->head + i]);
    q->head = q->n = 0;
}

void fq_free(fq *q)
{
    if (q == NULL) return;
    fq_clear(q);
    free(q->v);
    free(q);
}

int fq_add(fq *q, fq_kind kind, const char *local, const char *remote, int64_t size)
{
    if (q->head + q->n == q->cap) {
        if (q->head > 0) {
            memmove(q->v, q->v + q->head, (size_t)q->n * sizeof *q->v);
            q->head = 0;
        } else {
            int cap = q->cap == 0 ? 8 : q->cap * 2;
            fq_item *v = realloc(q->v, (size_t)cap * sizeof *v);
            if (v == NULL) { errno = ENOMEM; return -1; }
            q->v = v;
            q->cap = cap;
        }
    }
    fq_item *it = &q->v[q->head + q->n];
    it->kind = kind;
    it->local = strdup(local);
    it->remote = strdup(remote);
    it->size = size;
    if (it->local == NULL || it->remote == NULL) {
        fq_item_free(it);
        errno = ENOMEM;
        return -1;
    }
    q->n++;
    q->added++;
    if (size > 0) q->bytes += size;
    return 0;
}

bool fq_take(fq *q, fq_item *out)
{
    if (q->n == 0) return false;
    *out = q->v[q->head++];
    q->n--;
    q->taken++;
    return true;
}

int fq_pending(const fq *q) { return q->n; }
int fq_added(const fq *q) { return q->added; }
int fq_taken(const fq *q) { return q->taken; }
int64_t fq_bytes(const fq *q) { return q->bytes; }

void fq_reset(fq *q)
{
    if (q->n != 0) return;
    q->added = q->taken = 0;
    q->bytes = 0;
}
