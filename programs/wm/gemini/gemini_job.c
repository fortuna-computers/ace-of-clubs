// gemini_job.c: see gemini_job.h.
#include "gemini_job.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define STACK 16384
#define PROGRESS_BYTES 16384
#define HOSTPORT_SIZE 270

struct gemini_job {
    gemini_url_t url;
    pthread_t thread;
    int msg_pipe[2];      // worker -> UI
    int cancel_pipe[2];   // UI -> worker: a byte stops the fetch
    gemini_known_list known;   // our copy: the worker reads it, the UI's list may change meanwhile
    // Written by the worker before its last message, read after the join:
    gemini_mem_t mem;
    gemini_resp_t resp;
    int verdict;
    char hostport[HOSTPORT_SIZE];
    size_t last_progress;
    char err[256];
    // File mode (path[0] != '\0'): the body goes to this file, not to mem.
    char path[256];
    int file_fd;
    size_t written;
};

static void send_msg(gemini_job *j, gj_kind k, size_t total)
{
    gj_msg m = { k, total };
    ssize_t w;
    do
        w = write(j->msg_pipe[1], &m, sizeof m);
    while (w < 0 && errno == EINTR);
}

static void progress(void *ctx, size_t total)
{
    gemini_job *j = ctx;
    if (total - j->last_progress >= PROGRESS_BYTES) {
        j->last_progress = total;
        send_msg(j, GJ_PROGRESS, total);
    }
}

// The sink of file mode: writes every piece whole (binary bytes untouched).
static int file_sink(void *ctx, const char *data, size_t n)
{
    gemini_job *j = ctx;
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

// Runs in the worker, once the handshake is done: only a changed certificate stops the fetch.
// The store is saved by the UI afterwards (the verdict tells it what to write).
static int trust(void *ctx, const char *hostport, const ace_tls_info_t *info)
{
    gemini_job *j = ctx;
    snprintf(j->hostport, sizeof j->hostport, "%s", hostport);
    j->verdict = gemini_known_check(&j->known, hostport, info->fingerprint, (int64_t)time(NULL));
    return j->verdict == GK_CHANGED ? -1 : 0;
}

static void *worker(void *arg)
{
    gemini_job *j = arg;
    int r;
    size_t total;
    if (j->path[0] != '\0') {
        r = gemini_fetch(&j->url, j->cancel_pipe[0], trust, j, file_sink, j, &j->resp, j->err, sizeof j->err);
        if (close(j->file_fd) != 0 && r == GEMINI_OK) {
            r = -1;
            snprintf(j->err, sizeof j->err, "%.200s: %s", j->url.host, strerror(errno));
        }
        // A header that is not 2x has no body: no file for it either.
        if (r != GEMINI_OK || j->resp.status < 20 || j->resp.status > 29)
            unlink(j->path);
        total = j->written;
    } else {
        j->mem.progress = progress;
        j->mem.progress_ctx = j;
        r = gemini_fetch(&j->url, j->cancel_pipe[0], trust, j, gemini_mem_sink, &j->mem, &j->resp, j->err,
                         sizeof j->err);
        total = j->mem.len;
    }
    send_msg(j, r == GEMINI_OK ? GJ_DONE : r == GEMINI_CANCELLED ? GJ_CANCELLED : r == GEMINI_UNTRUSTED ? GJ_UNTRUSTED : GJ_FAILED,
             total);
    return NULL;
}

static void close_pipes(gemini_job *j)
{
    for (int i = 0; i < 2; i++) {
        if (j->msg_pipe[i] >= 0)
            close(j->msg_pipe[i]);
        if (j->cancel_pipe[i] >= 0)
            close(j->cancel_pipe[i]);
    }
}

static gemini_job *start(const gemini_url_t *u, const gemini_known_list *known, const char *path, int *msg_fd)
{
    if (path != NULL && strlen(path) >= sizeof ((gemini_job *)0)->path) {
        errno = ENAMETOOLONG;
        return NULL;
    }
    gemini_job *j = calloc(1, sizeof *j);
    if (j == NULL)
        return NULL;
    j->url = *u;
    j->verdict = -1;
    j->file_fd = -1;
    j->msg_pipe[0] = j->msg_pipe[1] = j->cancel_pipe[0] = j->cancel_pipe[1] = -1;
    int e = 0;
    if (known != NULL && known->n > 0) {
        j->known.v = malloc(known->n * sizeof *known->v);
        if (j->known.v == NULL) {
            free(j);
            errno = ENOMEM;
            return NULL;
        }
        memcpy(j->known.v, known->v, known->n * sizeof *known->v);
        j->known.n = j->known.cap = known->n;
    }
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
    gemini_known_free(&j->known);
    free(j);
    errno = e;
    return NULL;
}

gemini_job *gemini_job_start(const gemini_url_t *u, const gemini_known_list *known, int *msg_fd)
{
    return start(u, known, NULL, msg_fd);
}

gemini_job *gemini_job_start_file(const gemini_url_t *u, const gemini_known_list *known, const char *path,
                                  int *msg_fd)
{
    return start(u, known, path, msg_fd);
}

void gemini_job_cancel(gemini_job *j)
{
    char c = 1;
    if (write(j->cancel_pipe[1], &c, 1) < 0) {
        // The pipe is ours and empty but for this byte: nothing to do but log.
        fprintf(stderr, "gemini: cancel: %s\n", strerror(errno));
    }
}

void gemini_job_finish(gemini_job *j, char **data, size_t *len, int *truncated, gemini_resp_t *resp,
                       int *verdict, char *hostport, char *err, size_t err_size)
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
    if (resp != NULL)
        *resp = j->resp;
    if (verdict != NULL)
        *verdict = j->verdict;
    if (hostport != NULL)
        snprintf(hostport, HOSTPORT_SIZE, "%s", j->verdict >= 0 ? j->hostport : "");
    if (err != NULL && err_size > 0)
        snprintf(err, err_size, "%s", j->err);
    free(j->mem.p);
    gemini_known_free(&j->known);
    free(j);
}
