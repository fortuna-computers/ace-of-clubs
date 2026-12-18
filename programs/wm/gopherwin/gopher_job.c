// gopher_job.c: see gopher_job.h.
#include "gopher_job.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gopher_net.h"

#define STACK 16384
#define PROGRESS_BYTES 16384

struct gopher_job {
    gopher_url_t url;
    pthread_t thread;
    int msg_pipe[2];      // worker -> UI
    int cancel_pipe[2];   // UI -> worker: a byte stops the fetch
    // Written by the worker before its last message, read after the join:
    gopher_mem_t mem;
    size_t last_progress;
    char err[256];
};

static void send_msg(gopher_job *j, gj_kind k, size_t total)
{
    gj_msg m = { k, total };
    ssize_t w;
    do
        w = write(j->msg_pipe[1], &m, sizeof m);
    while (w < 0 && errno == EINTR);
}

static void progress(void *ctx, size_t total)
{
    gopher_job *j = ctx;
    if (total - j->last_progress >= PROGRESS_BYTES) {
        j->last_progress = total;
        send_msg(j, GJ_PROGRESS, total);
    }
}

static void *worker(void *arg)
{
    gopher_job *j = arg;
    j->mem.progress = progress;
    j->mem.progress_ctx = j;
    int r = gopher_fetch(&j->url, j->cancel_pipe[0], gopher_mem_sink, &j->mem, j->err, sizeof j->err);
    send_msg(j, r == 0 ? GJ_DONE : r > 0 ? GJ_CANCELLED : GJ_FAILED, j->mem.len);
    return NULL;
}

static void close_pipes(gopher_job *j)
{
    for (int i = 0; i < 2; i++) {
        if (j->msg_pipe[i] >= 0)
            close(j->msg_pipe[i]);
        if (j->cancel_pipe[i] >= 0)
            close(j->cancel_pipe[i]);
    }
}

gopher_job *gopher_job_start(const gopher_url_t *u, int *msg_fd)
{
    gopher_job *j = calloc(1, sizeof *j);
    if (j == NULL)
        return NULL;
    j->url = *u;
    j->msg_pipe[0] = j->msg_pipe[1] = j->cancel_pipe[0] = j->cancel_pipe[1] = -1;
    int e;
    if (pipe(j->msg_pipe) != 0 || pipe(j->cancel_pipe) != 0) {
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
    free(j);
    errno = e;
    return NULL;
}

void gopher_job_cancel(gopher_job *j)
{
    char c = 1;
    if (write(j->cancel_pipe[1], &c, 1) < 0) {
        // The pipe is ours and empty but for this byte: nothing to do but log.
        fprintf(stderr, "gopherwin: cancel: %s\n", strerror(errno));
    }
}

void gopher_job_finish(gopher_job *j, char **data, size_t *len, int *truncated, char *err, size_t err_size)
{
    pthread_join(j->thread, NULL);
    close_pipes(j);
    if (data != NULL) {
        *data = j->mem.p;
        j->mem.p = NULL;
    }
    if (len != NULL)
        *len = j->mem.len;
    if (truncated != NULL)
        *truncated = j->mem.truncated;
    if (err != NULL && err_size > 0)
        snprintf(err, err_size, "%s", j->err);
    free(j->mem.p);
    free(j);
}
