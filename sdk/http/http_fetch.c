// http_fetch.c: see http_fetch.h.
#include "http_fetch.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "http_client.h"

#define STACK 32768          // a TLS handshake runs on the worker
#define MAX_PARALLEL 4
#define MAX_REDIRECTS 5

typedef struct req req;
struct req {
    req *next;               // in the queue or the running list
    req *dnext;              // in the done list (also in the running list until taken)
    char *url;
    int tag;
    http_fetch_result res;
    http_fetcher *f;
    pthread_t thread;
    int has_thread;
    int cancel_pipe[2];
    int dropped;             // UI thread only: free the result instead of returning it
    // worker state while the request runs
    size_t cap;
    int cut;
    int oom;
};

struct http_fetcher {
    http_pool *pool;
    int parallel;
    size_t max_bytes;
    char *ua_header;         // "User-Agent: ..." or NULL
    int msg_pipe[2];         // workers write one byte per finished request
    pthread_mutex_t mu;      // guards done
    req *done, *done_tail;   // finished, not yet taken (FIFO)
    // UI thread only:
    req *queue, *queue_tail; // waiting to start (FIFO)
    req *running;            // started, not yet joined
    int nrunning;
};

static void req_free(req *q)
{
    if (q->cancel_pipe[0] >= 0)
        close(q->cancel_pipe[0]);
    if (q->cancel_pipe[1] >= 0)
        close(q->cancel_pipe[1]);
    free(q->url);
    free(q->res.body);
    free(q);
}

static int on_headers(void *u, const http_resp_t *r, const char *final_url, bool redirecting)
{
    (void)final_url;
    req *q = u;
    if (!redirecting)
        q->res.status = r->status;
    return 0;
}

static int on_body(void *u, const char *buf, size_t n)
{
    req *q = u;
    http_fetch_result *r = &q->res;
    size_t max = q->f->max_bytes;
    if (n > max - r->len) {
        n = max - r->len;
        q->cut = 1;
    }
    if (r->len + n + 1 > q->cap) {
        size_t want = q->cap == 0 ? 4096 : q->cap;
        while (want < r->len + n + 1)
            want *= 2;
        char *p = realloc(r->body, want);
        if (p == NULL) {
            q->cut = 0;
            q->oom = 1;
            return -1;
        }
        r->body = p;
        q->cap = want;
    }
    memcpy(r->body + r->len, buf, n);
    r->len += n;
    return q->cut ? -1 : 0;
}

static void finish(req *q)
{
    http_fetcher *f = q->f;
    pthread_mutex_lock(&f->mu);
    q->dnext = NULL;
    if (f->done_tail != NULL)
        f->done_tail->dnext = q;
    else
        f->done = q;
    f->done_tail = q;
    pthread_mutex_unlock(&f->mu);
    ssize_t w;
    do
        w = write(f->msg_pipe[1], "x", 1);
    while (w < 0 && errno == EINTR);
}

static void *worker(void *arg)
{
    req *q = arg;
    const char *hdr[1];
    int nh = 0;
    if (q->f->ua_header != NULL)
        hdr[nh++] = q->f->ua_header;
    http_req rq = { .method = "GET", .url = q->url, .max_redirects = MAX_REDIRECTS,
                    .cancel_fd = q->cancel_pipe[0], .pool = q->f->pool, .gzip = true,
                    .headers = hdr, .nheaders = nh,
                    .on_headers = on_headers, .on_body = on_body, .user = q };
    char err[sizeof q->res.err];
    err[0] = '\0';
    int r = http_run(&rq, err, sizeof err);
    if (r != 0 && !q->cut) {
        q->res.status = 0;
        free(q->res.body);
        q->res.body = NULL;
        q->res.len = 0;
        snprintf(q->res.err, sizeof q->res.err, "%s", err[0] != '\0' ? err : q->oom ? "out of memory" : "request aborted");
    } else {                 // done, or stopped on purpose at max_bytes
        q->res.truncated = q->cut;
        if (q->res.body != NULL)
            q->res.body[q->res.len] = '\0';
    }
    if (q->res.len == 0) {
        free(q->res.body);
        q->res.body = NULL;
    }
    finish(q);
    return NULL;
}

// Starts queued requests while fewer than `parallel` run.
static void start_more(http_fetcher *f)
{
    while (f->queue != NULL && f->nrunning < f->parallel) {
        req *q = f->queue;
        f->queue = q->next;
        if (f->queue == NULL)
            f->queue_tail = NULL;
        q->next = f->running;
        f->running = q;
        f->nrunning++;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, STACK);
        int e = pthread_create(&q->thread, &attr, worker, q);
        pthread_attr_destroy(&attr);
        if (e == 0) {
            q->has_thread = 1;
        } else {             // a result like any other, so the caller sees it
            snprintf(q->res.err, sizeof q->res.err, "cannot start a request thread");
            finish(q);
        }
    }
}

static void unlink_running(http_fetcher *f, req *q)
{
    for (req **p = &f->running; *p != NULL; p = &(*p)->next)
        if (*p == q) {
            *p = q->next;
            break;
        }
    f->nrunning--;
}

http_fetcher *http_fetcher_new(http_pool *pool, int parallel, size_t max_bytes,
                               const char *user_agent, int *msg_fd)
{
    if (parallel < 1 || parallel > MAX_PARALLEL || max_bytes == 0 || msg_fd == NULL) {
        errno = EINVAL;
        return NULL;
    }
    http_fetcher *f = calloc(1, sizeof *f);
    if (f == NULL)
        return NULL;
    f->pool = pool;
    f->parallel = parallel;
    f->max_bytes = max_bytes;
    if (user_agent != NULL) {
        size_t n = strlen(user_agent) + 13;
        f->ua_header = malloc(n);
        if (f->ua_header == NULL)
            goto fail;
        snprintf(f->ua_header, n, "User-Agent: %s", user_agent);
    }
    if (pipe(f->msg_pipe) != 0)
        goto fail;
    if (fcntl(f->msg_pipe[0], F_SETFL, fcntl(f->msg_pipe[0], F_GETFL) | O_NONBLOCK) != 0) {
        int e = errno;
        close(f->msg_pipe[0]);
        close(f->msg_pipe[1]);
        errno = e;
        goto fail;
    }
    pthread_mutex_init(&f->mu, NULL);
    *msg_fd = f->msg_pipe[0];
    return f;
fail:;
    int e = errno;
    free(f->ua_header);
    free(f);
    errno = e;
    return NULL;
}

int http_fetch_add(http_fetcher *f, const char *url, int tag)
{
    if (f == NULL || url == NULL || url[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    req *q = calloc(1, sizeof *q);
    if (q == NULL)
        return -1;
    q->cancel_pipe[0] = q->cancel_pipe[1] = -1;
    q->url = strdup(url);
    if (q->url == NULL) {
        free(q);
        errno = ENOMEM;
        return -1;
    }
    if (pipe(q->cancel_pipe) != 0) {
        int e = errno;
        q->cancel_pipe[0] = q->cancel_pipe[1] = -1;
        req_free(q);
        errno = e;
        return -1;
    }
    q->tag = tag;
    q->res.tag = tag;
    q->f = f;
    if (f->queue_tail != NULL)
        f->queue_tail->next = q;
    else
        f->queue = q;
    f->queue_tail = q;
    start_more(f);
    return 0;
}

int http_fetch_next(http_fetcher *f, http_fetch_result *r)
{
    char b;
    while (read(f->msg_pipe[0], &b, 1) == 1) {
        pthread_mutex_lock(&f->mu);
        req *q = f->done;
        if (q != NULL) {
            f->done = q->dnext;
            if (f->done == NULL)
                f->done_tail = NULL;
        }
        pthread_mutex_unlock(&f->mu);
        if (q == NULL)       // its result was dropped by http_fetch_clear
            continue;
        if (q->has_thread)
            pthread_join(q->thread, NULL);
        unlink_running(f, q);
        start_more(f);
        if (q->dropped) {
            req_free(q);
            continue;
        }
        *r = q->res;
        q->res.body = NULL;  // now the caller's
        req_free(q);
        return 1;
    }
    return 0;
}

void http_fetch_clear(http_fetcher *f)
{
    while (f->queue != NULL) {
        req *q = f->queue;
        f->queue = q->next;
        req_free(q);
    }
    f->queue_tail = NULL;
    // Finished, not taken: gone now (their bytes in the pipe find an empty list).
    pthread_mutex_lock(&f->mu);
    req *d = f->done;
    f->done = f->done_tail = NULL;
    pthread_mutex_unlock(&f->mu);
    while (d != NULL) {
        req *q = d;
        d = d->dnext;
        if (q->has_thread)
            pthread_join(q->thread, NULL);
        unlink_running(f, q);
        req_free(q);
    }
    // Still running: cancel; next frees each when it finishes.
    for (req *q = f->running; q != NULL; q = q->next) {
        q->dropped = 1;
        (void)!write(q->cancel_pipe[1], "x", 1);
    }
}

void http_fetcher_free(http_fetcher *f)
{
    if (f == NULL)
        return;
    http_fetch_clear(f);
    while (f->running != NULL) {     // also the ones that finished meanwhile
        req *q = f->running;
        if (q->has_thread)
            pthread_join(q->thread, NULL);
        f->running = q->next;
        req_free(q);
    }
    close(f->msg_pipe[0]);
    close(f->msg_pipe[1]);
    pthread_mutex_destroy(&f->mu);
    free(f->ua_header);
    free(f);
}
