// ftp_job.c: see ftp_job.h.
#include "ftp_job.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define STACK 16384
#define PROGRESS_BYTES 16384
#define PROGRESS_MS 250

struct ftp_job {
    char *host, *user, *pass;
    int port;
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t wake;
    int msg_pipe[2];      // worker -> UI
    int cancel_pipe[2];   // UI -> worker: a byte aborts the request
    // under lock:
    bool busy, pending, quit, cancelled;
    fj_req req;           // a and b are malloc'd copies
    // the result, owned by the worker while busy:
    ftp_entry *entries;
    int n;
    char text[256];
    // worker only:
    ftp_t *ftp;
    int64_t last_done;
    int64_t last_ms;
};

static int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void send_msg(ftp_job *j, fj_kind k, int64_t done, int64_t total)
{
    fj_msg m = { k, done, total };
    ssize_t w;
    do w = write(j->msg_pipe[1], &m, sizeof m); while (w < 0 && errno == EINTR);
}

static bool is_cancelled(ftp_job *j)
{
    pthread_mutex_lock(&j->lock);
    bool c = j->cancelled;
    pthread_mutex_unlock(&j->lock);
    return c;
}

static int progress(int64_t done, int64_t total, void *ctx)
{
    ftp_job *j = ctx;
    if (is_cancelled(j)) return 1;
    int64_t t = now_ms();
    if (done - j->last_done >= PROGRESS_BYTES || t - j->last_ms >= PROGRESS_MS) {
        send_msg(j, FJ_PROGRESS, done, total);
        j->last_done = done;
        j->last_ms = t;
    }
    return 0;
}

static void drain_cancel(ftp_job *j)
{
    // poll first: a read on an empty pipe would block (no O_NONBLOCK reliance)
    char b[16];
    for (;;) {
        struct pollfd p = { .fd = j->cancel_pipe[0], .events = POLLIN };
        if (poll(&p, 1, 0) <= 0 || !(p.revents & POLLIN) || read(j->cancel_pipe[0], b, sizeof b) <= 0)
            break;
    }
}

static int login(ftp_job *j)
{
    char err[sizeof j->text];
    ftp_close(j->ftp);
    j->ftp = ftp_open(j->host, j->port, j->user, j->pass, 0, j->cancel_pipe[0], err, sizeof err);
    if (j->ftp == NULL) {
        int e = errno;
        snprintf(j->text, sizeof j->text, "%s", err);
        errno = e;
        return -1;
    }
    return 0;
}

// One attempt of the request on the current session.
static int attempt(ftp_job *j, const fj_req *r, int64_t *bytes)
{
    ftp_t *f = j->ftp;
    if (f == NULL) { errno = ENOTCONN; return -1; }
    switch (r->op) {
    case FJ_LIST: return ftp_list(f, r->a, &j->entries, &j->n, NULL);
    case FJ_GET: {
        off_t before = lseek(r->fd, 0, SEEK_CUR);
        int rc = ftp_get(f, r->a, r->fd, progress, j);
        off_t after = lseek(r->fd, 0, SEEK_CUR);
        *bytes = before >= 0 && after >= 0 ? after - before : -1;
        return rc;
    }
    case FJ_PUT: {
        off_t before = lseek(r->fd, 0, SEEK_CUR);
        int rc = ftp_put(f, r->a, r->fd, progress, j);
        off_t after = lseek(r->fd, 0, SEEK_CUR);
        *bytes = before >= 0 && after >= 0 ? after - before : -1;
        return rc;
    }
    case FJ_MKDIR: return ftp_mkdir(f, r->a);
    case FJ_RMDIR: return ftp_rmdir(f, r->a);
    case FJ_DELETE: return ftp_delete(f, r->a);
    case FJ_RENAME: return ftp_rename(f, r->a, r->b);
    case FJ_CONNECT: break;
    }
    errno = EINVAL;
    return -1;
}

static void run(ftp_job *j, const fj_req *r)
{
    int64_t bytes = -1;
    int rc;
    j->text[0] = 0;
    j->entries = NULL;
    j->n = 0;
    j->last_done = 0;
    j->last_ms = now_ms();
    if (r->op == FJ_CONNECT) {
        rc = login(j);
        if (rc == 0 && ftp_pwd(j->ftp, j->text, sizeof j->text) != 0) j->text[0] = 0;
    } else {
        rc = attempt(j, r, &bytes);
        // A session killed by an earlier cancel or a dropped link: log in again, once.
        if (rc != 0 && errno == ENOTCONN && !is_cancelled(j)) {
            if (login(j) == 0) rc = attempt(j, r, &bytes);
            else rc = -1;
        }
        if (rc != 0 && j->ftp != NULL && j->text[0] == 0)
            snprintf(j->text, sizeof j->text, "%s", ftp_error(j->ftp));
    }
    int e = errno;
    bool cancelled = rc != 0 && (e == ECANCELED || is_cancelled(j));
    if (rc != 0 && j->text[0] == 0) snprintf(j->text, sizeof j->text, "%s", strerror(e));
    if (cancelled) {
        ftp_entries_free(j->entries, j->n);
        j->entries = NULL;
        j->n = 0;
        j->text[0] = 0;
    }
    drain_cancel(j);
    pthread_mutex_lock(&j->lock);
    j->busy = false;
    j->cancelled = false;
    pthread_mutex_unlock(&j->lock);
    send_msg(j, rc == 0 ? FJ_DONE : cancelled ? FJ_CANCELLED : FJ_FAILED, bytes, bytes);
}

static void *worker(void *arg)
{
    ftp_job *j = arg;
    for (;;) {
        pthread_mutex_lock(&j->lock);
        while (!j->quit && !j->pending)
            pthread_cond_wait(&j->wake, &j->lock);
        if (j->quit) { pthread_mutex_unlock(&j->lock); break; }
        fj_req r = j->req;
        j->pending = false;
        pthread_mutex_unlock(&j->lock);
        run(j, &r);
        free((char *)r.a);
        free((char *)r.b);
    }
    return NULL;
}

ftp_job *ftp_job_new(const char *host, int port, const char *user, const char *pass, int *msg_fd)
{
    ftp_job *j = calloc(1, sizeof *j);
    if (j == NULL) return NULL;
    j->host = strdup(host);
    j->user = user != NULL ? strdup(user) : NULL;
    j->pass = pass != NULL ? strdup(pass) : NULL;
    j->port = port;
    j->msg_pipe[0] = j->msg_pipe[1] = j->cancel_pipe[0] = j->cancel_pipe[1] = -1;
    pthread_attr_t attr;
    bool ok = j->host != NULL && (user == NULL || j->user != NULL) && (pass == NULL || j->pass != NULL)
              && pipe(j->msg_pipe) == 0 && pipe(j->cancel_pipe) == 0;
    int e = ENOMEM;
    if (ok) {
        pthread_mutex_init(&j->lock, NULL);
        pthread_cond_init(&j->wake, NULL);
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, STACK);
        e = pthread_create(&j->thread, &attr, worker, j);
        pthread_attr_destroy(&attr);
        if (e == 0) {
            *msg_fd = j->msg_pipe[0];
            return j;
        }
    } else {
        e = errno != 0 ? errno : ENOMEM;
    }
    for (int i = 0; i < 2; i++) {
        if (j->msg_pipe[i] >= 0) close(j->msg_pipe[i]);
        if (j->cancel_pipe[i] >= 0) close(j->cancel_pipe[i]);
    }
    free(j->host);
    free(j->user);
    free(j->pass);
    free(j);
    errno = e;
    return NULL;
}

int ftp_job_submit(ftp_job *j, const fj_req *r)
{
    if (r->op < FJ_CONNECT || r->op > FJ_RENAME || (r->op >= FJ_GET && r->a == NULL)
        || (r->op == FJ_RENAME && r->b == NULL) || ((r->op == FJ_GET || r->op == FJ_PUT) && r->fd < 0)) {
        errno = EINVAL;
        return -1;
    }
    char *a = r->a != NULL ? strdup(r->a) : NULL;
    char *b = r->b != NULL ? strdup(r->b) : NULL;
    if ((r->a != NULL && a == NULL) || (r->b != NULL && b == NULL)) {
        free(a);
        free(b);
        errno = ENOMEM;
        return -1;
    }
    pthread_mutex_lock(&j->lock);
    if (j->busy) {
        pthread_mutex_unlock(&j->lock);
        free(a);
        free(b);
        errno = EBUSY;
        return -1;
    }
    j->req = *r;
    j->req.a = a;
    j->req.b = b;
    j->busy = j->pending = true;
    j->cancelled = false;
    drain_cancel(j);
    pthread_cond_signal(&j->wake);
    pthread_mutex_unlock(&j->lock);
    return 0;
}

void ftp_job_cancel(ftp_job *j)
{
    pthread_mutex_lock(&j->lock);
    if (j->busy) {
        j->cancelled = true;
        char c = 1;
        if (write(j->cancel_pipe[1], &c, 1) < 0) { /* the flag still stops a transfer */ }
    }
    pthread_mutex_unlock(&j->lock);
}

void ftp_job_result(ftp_job *j, ftp_entry **entries, int *n, char *text, size_t text_size)
{
    if (entries != NULL) { *entries = j->entries; j->entries = NULL; }
    else { ftp_entries_free(j->entries, j->n); j->entries = NULL; }
    if (n != NULL) *n = j->n;
    j->n = 0;
    if (text != NULL && text_size > 0) snprintf(text, text_size, "%s", j->text);
}

void ftp_job_free(ftp_job *j)
{
    if (j == NULL) return;
    ftp_job_cancel(j);
    pthread_mutex_lock(&j->lock);
    j->quit = true;
    pthread_cond_signal(&j->wake);
    pthread_mutex_unlock(&j->lock);
    pthread_join(j->thread, NULL);
    ftp_close(j->ftp);
    ftp_entries_free(j->entries, j->n);
    for (int i = 0; i < 2; i++) { close(j->msg_pipe[i]); close(j->cancel_pipe[i]); }
    free(j->host);
    free(j->user);
    free(j->pass);
    pthread_mutex_destroy(&j->lock);
    pthread_cond_destroy(&j->wake);
    free(j);
}
