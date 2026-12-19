// Keep-alive pool: see http_pool.h.
#include "http_pool.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "url.h"

typedef struct {
    int fd;                     // -1: free slot
    char scheme[16];
    char host[URL_HOST_MAX];
    int port;
    bool insecure;
    long long last_used;       // ms, CLOCK_MONOTONIC
} entry_t;

struct http_pool {
    pthread_mutex_t mu;
    entry_t *e;
    int max_idle;
    int idle_secs;
};

static long long now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void drop(entry_t *e)
{
    close(e->fd);
    e->fd = -1;
}

// Closes the entries idle for too long. Called with the lock held.
static void expire(http_pool *p)
{
    long long t = now();
    for (int i = 0; i < p->max_idle; i++)
        if (p->e[i].fd >= 0 && t - p->e[i].last_used >= (long long)p->idle_secs * 1000)
            drop(&p->e[i]);
}

http_pool *http_pool_new(int max_idle, int idle_secs)
{
    if (max_idle < 1 || idle_secs < 1) {
        errno = EINVAL;
        return NULL;
    }
    http_pool *p = calloc(1, sizeof *p);
    if (p != NULL)
        p->e = calloc((size_t)max_idle, sizeof *p->e);
    if (p == NULL || p->e == NULL) {
        free(p);
        errno = ENOMEM;
        return NULL;
    }
    for (int i = 0; i < max_idle; i++)
        p->e[i].fd = -1;
    p->max_idle = max_idle;
    p->idle_secs = idle_secs;
    pthread_mutex_init(&p->mu, NULL);
    return p;
}

void http_pool_free(http_pool *p)
{
    if (p == NULL)
        return;
    for (int i = 0; i < p->max_idle; i++)
        if (p->e[i].fd >= 0)
            drop(&p->e[i]);
    pthread_mutex_destroy(&p->mu);
    free(p->e);
    free(p);
}

int http_pool_idle(http_pool *p)
{
    int n = 0;
    pthread_mutex_lock(&p->mu);
    expire(p);
    for (int i = 0; i < p->max_idle; i++)
        n += p->e[i].fd >= 0;
    pthread_mutex_unlock(&p->mu);
    return n;
}

int http_pool_take(http_pool *p, const char *scheme, const char *host, int port, bool insecure)
{
    int fd = -1;
    pthread_mutex_lock(&p->mu);
    expire(p);
    // the most recently used match: the likeliest to be still open
    entry_t *best = NULL;
    for (int i = 0; i < p->max_idle; i++) {
        entry_t *e = &p->e[i];
        if (e->fd >= 0 && e->port == port && e->insecure == insecure && strcmp(e->scheme, scheme) == 0 &&
            strcmp(e->host, host) == 0 && (best == NULL || e->last_used >= best->last_used))
            best = e;
    }
    if (best != NULL) {
        fd = best->fd;
        best->fd = -1;
    }
    pthread_mutex_unlock(&p->mu);
    return fd;
}

void http_pool_give(http_pool *p, const char *scheme, const char *host, int port, bool insecure, int fd)
{
    pthread_mutex_lock(&p->mu);
    expire(p);
    entry_t *slot = NULL;
    for (int i = 0; i < p->max_idle && slot == NULL; i++)
        if (p->e[i].fd < 0)
            slot = &p->e[i];
    if (slot == NULL) {                 // full: the oldest goes
        slot = &p->e[0];
        for (int i = 1; i < p->max_idle; i++)
            if (p->e[i].last_used < slot->last_used)
                slot = &p->e[i];
        drop(slot);
    }
    slot->fd = fd;
    snprintf(slot->scheme, sizeof slot->scheme, "%s", scheme);
    snprintf(slot->host, sizeof slot->host, "%s", host);
    slot->port = port;
    slot->insecure = insecure;
    slot->last_used = now();
    pthread_mutex_unlock(&p->mu);
}
