// gopher_job.c: see gopher_job.h.
#include "gopher_job.h"

#include <errno.h>
#include <fcntl.h>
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
    // File mode (path[0] != '\0'): the answer goes to this file, not to mem.
    char path[256];
    int file_fd;
    size_t written;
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

// The sink of file mode: writes every piece whole (binary bytes untouched).
static int file_sink(void *ctx, const char *data, size_t n)
{
    gopher_job *j = ctx;
    size_t done = 0;
    while (done < n) {
        ssize_t w = write(j->file_fd, data + done, n - done);
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0)
            return -1;
        done += (size_t)w;
    }
    j->written += n;
    progress(j, j->written);
    return 0;
}

static void *worker(void *arg)
{
    gopher_job *j = arg;
    int r;
    size_t total;
    if (j->path[0] != '\0') {
        r = gopher_fetch(&j->url, j->cancel_pipe[0], file_sink, j, j->err, sizeof j->err);
        if (close(j->file_fd) != 0 && r == 0) {
            r = -1;
            snprintf(j->err, sizeof j->err, "%.200s: %s", j->url.host, strerror(errno));
        }
        if (r != 0)
            unlink(j->path);   // no half file left behind
        total = j->written;
    } else {
        j->mem.progress = progress;
        j->mem.progress_ctx = j;
        r = gopher_fetch(&j->url, j->cancel_pipe[0], gopher_mem_sink, &j->mem, j->err, sizeof j->err);
        total = j->mem.len;
    }
    send_msg(j, r == 0 ? GJ_DONE : r > 0 ? GJ_CANCELLED : GJ_FAILED, total);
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

static gopher_job *start(const gopher_url_t *u, const char *path, int *msg_fd)
{
    if (path != NULL && strlen(path) >= sizeof ((gopher_job *)0)->path) {
        errno = ENAMETOOLONG;
        return NULL;
    }
    gopher_job *j = calloc(1, sizeof *j);
    if (j == NULL)
        return NULL;
    j->url = *u;
    j->file_fd = -1;
    j->msg_pipe[0] = j->msg_pipe[1] = j->cancel_pipe[0] = j->cancel_pipe[1] = -1;
    int e;
    if (path != NULL) {
        strcpy(j->path, path);
        j->file_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    }
    if (path != NULL && j->file_fd < 0) {
        e = errno;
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
    if (j->file_fd >= 0) {
        close(j->file_fd);
        unlink(path);
    }
    free(j);
    errno = e;
    return NULL;
}

gopher_job *gopher_job_start(const gopher_url_t *u, int *msg_fd)
{
    return start(u, NULL, msg_fd);
}

gopher_job *gopher_job_start_file(const gopher_url_t *u, const char *path, int *msg_fd)
{
    return start(u, path, msg_fd);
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
