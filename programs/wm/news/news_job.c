// news_job.c: see news_job.h.
#include "news_job.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "http_client.h"

#define STACK 16384
#define PROGRESS_BYTES 16384
#define MAX_REDIRECTS 3

struct news_job {
    char *url;
    pthread_t thread;
    int msg_pipe[2];      // worker -> UI
    int cancel_pipe[2];   // UI -> worker: a byte stops the request
    // Written by the worker before its last message, read after the join:
    char *buf;
    size_t len, cap, last_progress;
    int status;
    char err[256];
};

static void send_msg(news_job *j, nj_kind k)
{
    nj_msg m = { k, j->len };
    ssize_t w;
    do
        w = write(j->msg_pipe[1], &m, sizeof m);
    while (w < 0 && errno == EINTR);
}

static int on_headers(void *user, const http_resp_t *r, const char *final_url, bool redirecting)
{
    news_job *j = user;
    (void)final_url;
    if (!redirecting)
        j->status = r->status;
    return 0;
}

static int on_body(void *user, const char *buf, size_t n)
{
    news_job *j = user;
    if (j->len + n > NEWS_MAX_ANSWER) {
        snprintf(j->err, sizeof j->err, "answer over 1 MB");
        return -1;   // http_run says ECANCELED with an empty message: ours stays
    }
    if (j->len + n + 1 > j->cap) {
        size_t cap = j->cap != 0 ? j->cap : 8192;
        while (cap < j->len + n + 1)
            cap *= 2;
        char *q = realloc(j->buf, cap);
        if (q == NULL) {
            snprintf(j->err, sizeof j->err, "out of memory");
            return -1;
        }
        j->buf = q;
        j->cap = cap;
    }
    memcpy(j->buf + j->len, buf, n);
    j->len += n;
    j->buf[j->len] = '\0';
    if (j->len - j->last_progress >= PROGRESS_BYTES) {
        j->last_progress = j->len;
        send_msg(j, NJ_PROGRESS);
    }
    return 0;
}

static void *worker(void *arg)
{
    news_job *j = arg;
    static const char *const headers[] = { "User-Agent: ace-news/1" };
    http_req rq = { .method = "GET", .url = j->url, .headers = headers, .nheaders = 1,
                    .max_redirects = MAX_REDIRECTS, .cancel_fd = j->cancel_pipe[0],
                    .on_headers = on_headers, .on_body = on_body, .user = j };
    char herr[256] = "";
    nj_kind kind = NJ_DONE;
    if (http_run(&rq, herr, sizeof herr) != 0) {
        int e = errno;
        if (e == ECANCELED && herr[0] == '\0' && j->err[0] != '\0') {
            kind = NJ_FAILED;   // our callback refused: j->err says why
        } else {
            kind = e == ECANCELED && strcmp(herr, "cancelled") == 0 ? NJ_CANCELLED : NJ_FAILED;
            snprintf(j->err, sizeof j->err, "%s", herr[0] != '\0' ? herr : strerror(e));
        }
    }
    send_msg(j, kind);
    return NULL;
}

static void close_pipes(news_job *j)
{
    for (int i = 0; i < 2; i++) {
        if (j->msg_pipe[i] >= 0)
            close(j->msg_pipe[i]);
        if (j->cancel_pipe[i] >= 0)
            close(j->cancel_pipe[i]);
    }
}

news_job *news_job_start(const char *url, int *msg_fd)
{
    news_job *j = calloc(1, sizeof *j);
    if (j == NULL) {
        errno = ENOMEM;   // the allocator may leave errno alone
        return NULL;
    }
    j->url = strdup(url);
    j->msg_pipe[0] = j->msg_pipe[1] = j->cancel_pipe[0] = j->cancel_pipe[1] = -1;
    int e;
    if (j->url == NULL) {
        e = ENOMEM;
    } else if (pipe(j->msg_pipe) != 0 || pipe(j->cancel_pipe) != 0) {
        e = errno;
    } else {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, STACK);
        e = pthread_create(&j->thread, &attr, worker, j);
        pthread_attr_destroy(&attr);
        if (e == 0) {
            *msg_fd = j->msg_pipe[0];
            return j;
        }
    }
    close_pipes(j);
    free(j->url);
    free(j);
    errno = e;
    return NULL;
}

void news_job_cancel(news_job *j)
{
    char c = 1;
    if (write(j->cancel_pipe[1], &c, 1) < 0)
        fprintf(stderr, "news: cancel: %s\n", strerror(errno));
}

void news_job_finish(news_job *j, char **body, size_t *len, int *status, char *err, size_t err_size)
{
    pthread_join(j->thread, NULL);
    close_pipes(j);
    int failed = j->err[0] != '\0';
    if (body != NULL) {
        *body = failed ? NULL : j->buf;
        if (!failed)
            j->buf = NULL;
    }
    if (len != NULL)
        *len = failed ? 0 : j->len;
    if (status != NULL)
        *status = j->status;
    if (err != NULL && err_size > 0)
        snprintf(err, err_size, "%s", j->err);
    free(j->buf);
    free(j->url);
    free(j);
}
