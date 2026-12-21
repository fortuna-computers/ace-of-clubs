// The document view's worker thread (view_worker.h). A mutex guards two lists: the queue (in)
// and the finished jobs (out). pending counts the jobs between submit and ui__view_loaded; the
// pipe's watch exists only while it is above 0, so a ui_exit between pages leaves nothing
// stale (and an idle program polls nothing).
//
// The stack is 32 KB: the HTML parser's state is on the heap and the layout recurses only as
// deep as the page's tables nest (bounded); the 1 MB page of `uitest loadbench` runs in it.
#include "view_worker.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "image.h"
#include "ui.h"

#define STACK_BYTES (32 * 1024)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static ui_view_job *in_head, *in_tail;     // asked, not taken yet
static ui_view_job *out_head, *out_tail;   // answered, not delivered yet
static ui_view_job *running;               // the job the worker holds now (under lock)
static pthread_cond_t idle = PTHREAD_COND_INITIALIZER;   // signalled when running ends
static bool started;
static int pipe_fd[2] = { -1, -1 };        // the worker writes a byte per finished job
static int watch = -1;                     // the pipe's ui_watch_fd id; -1: none
static int pending;                        // UI thread only

void ui__view_job_free(ui_view_job *j)
{
    if (j == NULL)
        return;
    free(j->text);
    free(j->charset);
    free(j->isz);
    free(j->fvb);
    ui__view_layout_free(&j->layout);
    ui__view_free(&j->doc);
    free(j);
}

static void run(ui_view_job *j)
{
    bool known = true;
    if (j->image) {
        errno = 0;
        if (img_convert(j->text, j->len, j->max_w, j->max_h, j->bg, IMG_DITHER_FS, &j->fvb, &j->fvb_n,
                        &j->w, &j->h) < 0)
            j->err = errno != 0 ? errno : EINVAL;
        free(j->text);
        j->text = NULL;
        return;
    }
    if (j->relayout) {
        j->err = ui__view_lay_out(&j->lay, j->src, j->isz, &j->layout, &j->bar);
        return;
    }
    j->err = j->html ? ui__view_parse_html(&j->doc, j->text, j->len, j->charset, &known)
                     : ui__view_parse_markdown(&j->doc, j->text, j->len);
    j->known = known;
    if (j->err == 0) {
        j->err = ui__view_lay_out(&j->lay, &j->doc, NULL, &j->layout, &j->bar);
        if (j->err != 0)
            ui__view_free(&j->doc);
    }
    // The text is not needed again: do not keep a big page twice until it is delivered.
    free(j->text);
    j->text = NULL;
}

static void *worker(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&lock);
        while (in_head == NULL)
            pthread_cond_wait(&wake, &lock);
        ui_view_job *j = in_head;
        in_head = j->next;
        if (in_head == NULL)
            in_tail = NULL;
        j->next = NULL;
        running = j;
        pthread_mutex_unlock(&lock);

        run(j);

        pthread_mutex_lock(&lock);
        running = NULL;
        pthread_cond_broadcast(&idle);
        if (out_tail != NULL)
            out_tail->next = j;
        else
            out_head = j;
        out_tail = j;
        pthread_mutex_unlock(&lock);
        // The pipe is nonblocking only on the read side; a byte always fits.
        // If it fails the job is taken anyway when the next job's byte arrives.
        ssize_t n = write(pipe_fd[1], "x", 1);
        (void)n;
    }
    return NULL;
}

// The pipe's watch: takes every finished job. A job may submit another page from its handler.
static void on_pipe(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    char buf[32];
    while (read(pipe_fd[0], buf, sizeof buf) > 0)
        ;
    pthread_mutex_lock(&lock);
    ui_view_job *list = out_head;
    out_head = out_tail = NULL;
    pthread_mutex_unlock(&lock);
    while (list != NULL) {
        ui_view_job *j = list;
        list = j->next;
        j->next = NULL;
        pending--;
        ui__view_loaded(j);
    }
    if (pending == 0 && watch >= 0) {
        ui_unwatch_fd(watch);
        watch = -1;
    }
}

static int start(void)
{
    if (started)
        return 0;
    if (pipe(pipe_fd) < 0)
        return -1;
    int fl = fcntl(pipe_fd[0], F_GETFL);
    if (fl < 0 || fcntl(pipe_fd[0], F_SETFL, fl | O_NONBLOCK) < 0) {
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        return -1;
    }
    pthread_attr_t attr;
    pthread_t t;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK_BYTES);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int r = pthread_create(&t, &attr, worker, NULL);
    pthread_attr_destroy(&attr);
    if (r != 0) {
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        errno = EAGAIN;
        return -1;
    }
    started = true;
    return 0;
}

int ui__view_worker_submit(ui_view_job *j)
{
    if (start() < 0)
        return -1;
    if (watch < 0) {
        watch = ui_watch_fd(pipe_fd[0], POLLIN, on_pipe, NULL);
        if (watch < 0) {
            errno = EAGAIN;
            return -1;
        }
    }
    // A newer page of the same view makes the queued ones useless.
    pthread_mutex_lock(&lock);
    ui_view_job **pp = &in_head, *prev = NULL;
    while (*pp != NULL) {
        ui_view_job *q = *pp;
        // A new page replaces everything queued for the view; a relayout only an older relayout.
        if (!j->image && !q->image && q->view == j->view && (!j->relayout || q->relayout)) {
            *pp = q->next;
            if (in_tail == q)
                in_tail = prev;
            pending--;
            ui__view_job_free(q);
        } else {
            prev = q;
            pp = &q->next;
        }
    }
    j->next = NULL;
    if (in_tail != NULL)
        in_tail->next = j;
    else
        in_head = j;
    in_tail = j;
    pending++;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    return 0;
}

void ui__view_worker_cancel_relayouts(uint32_t view)
{
    if (!started)
        return;
    pthread_mutex_lock(&lock);
    ui_view_job **pp = &in_head, *prev = NULL;
    while (*pp != NULL) {
        ui_view_job *q = *pp;
        if (q->view == view && q->relayout) {
            *pp = q->next;
            if (in_tail == q)
                in_tail = prev;
            pending--;
            ui__view_job_free(q);
        } else {
            prev = q;
            pp = &q->next;
        }
    }
    // Bounded by one layout (about a second for the biggest page measured).
    while (running != NULL && running->view == view && running->relayout)
        pthread_cond_wait(&idle, &lock);
    pthread_mutex_unlock(&lock);
    if (pending == 0 && watch >= 0) {
        ui_unwatch_fd(watch);
        watch = -1;
    }
}
