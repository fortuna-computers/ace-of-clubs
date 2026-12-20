// rss_job.c: see rss_job.h.
#include "rss_job.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "http_client.h"

#define STACK 16384
#define PROGRESS_BYTES 16384
#define MAX_REDIRECTS 5

struct rss_job {
    char *url;
    pthread_t thread;
    int msg_pipe[2];      // worker -> UI
    int cancel_pipe[2];   // UI -> worker: a byte stops the fetch
    // Written by the worker before its last message, read after the join:
    rss_parser *parser;
    rss_doc *doc;
    size_t total, last_progress;
    char err[256];
};

static void send_msg(rss_job *j, rj_kind k, size_t total)
{
    rj_msg m = { k, total };
    ssize_t w;
    do
        w = write(j->msg_pipe[1], &m, sizeof m);
    while (w < 0 && errno == EINTR);
}

static int on_headers(void *user, const http_resp_t *r, const char *final_url, bool redirecting)
{
    rss_job *j = user;
    (void)final_url;
    if (redirecting)
        return 0;
    if (r->status < 200 || r->status > 299) {
        snprintf(j->err, sizeof j->err, "HTTP %d", r->status);
        return -1;   // http_run says ECANCELED with an empty message: ours stays
    }
    return 0;
}

static int on_body(void *user, const char *buf, size_t n)
{
    rss_job *j = user;
    if (rss_feed(j->parser, buf, n) != 0) {
        snprintf(j->err, sizeof j->err, "out of memory");
        return -1;
    }
    j->total += n;
    if (j->total - j->last_progress >= PROGRESS_BYTES) {
        j->last_progress = j->total;
        send_msg(j, RJ_PROGRESS, j->total);
    }
    return 0;
}

static void *worker(void *arg)
{
    rss_job *j = arg;
    http_req rq = { .method = "GET", .url = j->url, .max_redirects = MAX_REDIRECTS,
                    .cancel_fd = j->cancel_pipe[0], .on_headers = on_headers, .on_body = on_body,
                    .user = j };
    char herr[256] = "";
    j->parser = rss_new();
    rj_kind kind;
    if (j->parser == NULL) {
        snprintf(j->err, sizeof j->err, "out of memory");
        kind = RJ_FAILED;
    } else if (http_run(&rq, herr, sizeof herr) != 0) {
        int e = errno;
        if (e == ECANCELED && herr[0] == '\0' && j->err[0] != '\0') {
            kind = RJ_FAILED;   // our callback refused: j->err says why
        } else {
            kind = e == ECANCELED && strcmp(herr, "cancelled") == 0 ? RJ_CANCELLED : RJ_FAILED;
            snprintf(j->err, sizeof j->err, "%s", herr[0] != '\0' ? herr : strerror(e));
        }
    } else {
        char perr[200];
        j->doc = rss_end(j->parser, perr, sizeof perr);
        j->parser = NULL;
        if (j->doc == NULL) {
            snprintf(j->err, sizeof j->err, "%s", perr);
            kind = RJ_FAILED;
        } else {
            kind = RJ_DONE;
        }
    }
    if (j->parser != NULL) {
        rss_free(rss_end(j->parser, NULL, 0));   // a parser that never got to the end
        j->parser = NULL;
    }
    send_msg(j, kind, j->total);
    return NULL;
}

static void close_pipes(rss_job *j)
{
    for (int i = 0; i < 2; i++) {
        if (j->msg_pipe[i] >= 0)
            close(j->msg_pipe[i]);
        if (j->cancel_pipe[i] >= 0)
            close(j->cancel_pipe[i]);
    }
}

rss_job *rss_job_start(const char *url, int *msg_fd)
{
    rss_job *j = calloc(1, sizeof *j);
    if (j == NULL)
        return NULL;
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

void rss_job_cancel(rss_job *j)
{
    char c = 1;
    if (write(j->cancel_pipe[1], &c, 1) < 0)
        fprintf(stderr, "rss: cancel: %s\n", strerror(errno));
}

void rss_job_finish(rss_job *j, rss_doc **doc, char *err, size_t err_size)
{
    pthread_join(j->thread, NULL);
    close_pipes(j);
    if (doc != NULL)
        *doc = j->doc;
    else
        rss_free(j->doc);
    if (err != NULL && err_size > 0)
        snprintf(err, err_size, "%s", j->err);
    free(j->url);
    free(j);
}
