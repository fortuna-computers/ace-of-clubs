// usenet_net: see usenet_net.h.
#include "usenet_net.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <unistd.h>

#include "nntp.h"

#define QUEUE_MAX 16
#define TIMEOUT_MS 30000
#define ARTICLE_MAX (1024u * 1024)
#define REFS_MAX 2000

static struct {
    mtx_t lock;
    cnd_t wake;
    thrd_t thread;
    bool running, quit;
    int done[2];                        // result pipe
    int cancel[2];                      // readable: abort what waits
    net_job_t jobs[QUEUE_MAX];
    size_t njobs;
    net_result_t *results[QUEUE_MAX + 4];
    size_t nresults;
    char host[128], user[128], pass[128];
    int port;
    bool account_changed;
    atomic_long listing;                // groups of the LIST job so far, -1: none
    // owned by the thread
    char server[160];                   // "host:port" of the open connection
    nntp_t nntp;
    bool open;
    char selected[256];                 // the group the connection has selected
} g;

// ---- Jobs, on the thread ---------------------------------------------------------------------

static void drop_connection(void)
{
    if (g.open)
        nntp_close(&g.nntp);
    g.open = false;
    g.selected[0] = '\0';
}

static void set_err(net_result_t *r, const char *why)
{
    r->err = errno != 0 ? errno : EIO;
    snprintf(r->msg, sizeof r->msg, "%s", why[0] != '\0' ? why : strerror(r->err));
}

// Opens the connection if it isn't. false: r says why.
static bool connect_ok(net_result_t *r)
{
    mtx_lock(&g.lock);
    bool changed = g.account_changed;
    g.account_changed = false;
    char host[128], user[128], pass[128];
    snprintf(host, sizeof host, "%s", g.host);
    snprintf(user, sizeof user, "%s", g.user);
    snprintf(pass, sizeof pass, "%s", g.pass);
    int port = g.port;
    mtx_unlock(&g.lock);
    if (changed)
        drop_connection();
    if (g.open)
        return true;
    if (host[0] == '\0') {
        r->err = ENOENT;
        snprintf(r->msg, sizeof r->msg, "no server set up");
        return false;
    }
    mail_server_t s = { .host = host, .port = port, .user = user[0] != '\0' ? user : NULL,
                        .pass = pass, .timeout_ms = TIMEOUT_MS, .cancel_fd = g.cancel[0] };
    char why[200] = "";
    errno = 0;
    memset(&g.nntp, 0, sizeof g.nntp);
    int rc = nntp_open(&g.nntp, &s, why, sizeof why);
    memset(pass, 0, sizeof pass);
    if (rc < 0) {
        set_err(r, why);
        return false;
    }
    g.open = true;
    snprintf(g.server, sizeof g.server, "%s:%d", host, port);
    return true;
}

// Selects the group on the connection (a no-op when it already is). 0, or -1 with r filled.
static int select_group(const char *group, nntp_group_t *info, net_result_t *r)
{
    char why[200] = "";
    errno = 0;
    if (nntp_group(&g.nntp, group, info, why, sizeof why) < 0) {
        set_err(r, why);
        return -1;
    }
    snprintf(g.selected, sizeof g.selected, "%s", group);
    return 0;
}

static int over_add(const nntp_over_t *o, void *arg)
{
    net_result_t *r = arg;
    size_t ls = strlen(o->subject), lf = strlen(o->from), ld = strlen(o->date), lm = strlen(o->msgid);
    size_t lr = strlen(o->refs);
    if (lr > REFS_MAX)
        lr = REFS_MAX;
    net_over_t *x = malloc(sizeof *x + ls + lf + ld + lm + lr + 5);
    net_over_t **grown = realloc(r->ov, (r->nov + 1) * sizeof *grown);
    if (x == NULL || grown == NULL) {
        free(x);
        if (grown != NULL)
            r->ov = grown;
        errno = ENOMEM;
        return 1;
    }
    char *p = (char *)(x + 1);
    x->num = o->num;
    x->subject = p; memcpy(p, o->subject, ls); p[ls] = '\0'; p += ls + 1;
    x->from = p; memcpy(p, o->from, lf); p[lf] = '\0'; p += lf + 1;
    x->date = p; memcpy(p, o->date, ld); p[ld] = '\0'; p += ld + 1;
    x->msgid = p; memcpy(p, o->msgid, lm); p[lm] = '\0'; p += lm + 1;
    x->refs = p; memcpy(p, o->refs, lr); p[lr] = '\0';
    grown[r->nov++] = x;
    r->ov = grown;
    return 0;
}

static void do_group(const net_job_t *j, net_result_t *r)
{
    nntp_group_t info;
    if (select_group(j->group, &info, r) < 0)
        return;
    r->glow = info.low;
    r->ghigh = info.high;
    long hi = j->before > 0 ? j->before - 1 : info.high;
    if (hi > info.high)
        hi = info.high;
    long lo = hi - j->page + 1;
    if (lo < info.low)
        lo = info.low;
    r->lo = lo;
    if (hi < lo || info.count == 0)
        return;
    char why[200] = "";
    errno = 0;
    if (nntp_over(&g.nntp, lo, hi, over_add, r, why, sizeof why) < 0 && errno != ENOENT) {
        set_err(r, why);
        if (r->err == ENOMEM)
            drop_connection();
    }
}

static void do_article(const net_job_t *j, net_result_t *r)
{
    if (strcmp(g.selected, j->group) != 0) {
        nntp_group_t info;
        if (select_group(j->group, &info, r) < 0)
            return;
    }
    mbuf_t b = { 0 };
    char why[200] = "";
    errno = 0;
    if (nntp_article(&g.nntp, j->num, &b, ARTICLE_MAX, why, sizeof why) < 0) {
        set_err(r, why);
        mbuf_free(&b);
        return;
    }
    r->raw = b.p != NULL ? b.p : calloc(1, 1);
    r->raw_len = b.len;
}

static int list_add(const char *name, long low, long high, char status, void *arg)
{
    (void)low; (void)high; (void)status;
    net_result_t *r = arg;
    if (glist_add(r->list, name) < 0) {
        r->err = ENOMEM;
        return 1;
    }
    atomic_store(&g.listing, (long)r->list->n);
    return 0;
}

// Saved here, not by the UI: a download outlives the dialog that asked for it.
static void do_list(const net_job_t *j, net_result_t *r)
{
    r->list = calloc(1, sizeof *r->list);
    char why[200] = "";
    errno = 0;
    if (r->list == NULL) {
        r->err = ENOMEM;
    } else if (nntp_list_active(&g.nntp, NULL, 0, list_add, r, why, sizeof why) < 0) {
        set_err(r, why);
    } else if (r->err == 0 && glist_finish(r->list) < 0) {
        r->err = ENOMEM;
    }
    if (r->err != 0) {
        if (r->msg[0] == '\0')
            snprintf(r->msg, sizeof r->msg, "%s", r->err == ENOMEM ? "out of memory" : strerror(r->err));
        if (r->list != NULL)
            glist_free(r->list);
        free(r->list);
        r->list = NULL;
        return;
    }
    snprintf(r->list->server, sizeof r->list->server, "%s", g.server);
    if (glist_save(r->list, j->path) < 0) {
        snprintf(r->msg, sizeof r->msg, "Can't save %s: %s.", j->path, strerror(errno));
        fprintf(stderr, "usenet: %s\n", r->msg);
    }
}

static void do_counts(const net_job_t *j, net_result_t *r)
{
    r->counts = calloc(NET_GROUP_MAX, sizeof *r->counts);
    if (r->counts == NULL || j->names == NULL) {
        r->err = r->counts == NULL ? ENOMEM : EINVAL;
        snprintf(r->msg, sizeof r->msg, "%s", strerror(r->err));
        return;
    }
    const char *p = j->names;
    while (*p != '\0' && r->ncounts < NET_GROUP_MAX) {
        size_t len = strcspn(p, "\n");
        char name[256];
        if (len > 0 && len < sizeof name) {
            memcpy(name, p, len);
            name[len] = '\0';
            net_count_t *c = &r->counts[r->ncounts];
            c->name = strdup(name);
            nntp_group_t info;
            char why[200] = "";
            errno = 0;
            if (c->name == NULL)
                break;
            r->ncounts++;
            if (nntp_group(&g.nntp, name, &info, why, sizeof why) == 0) {
                c->ok = true;
                c->count = info.count;
                c->low = info.low;
                c->high = info.high;
                snprintf(g.selected, sizeof g.selected, "%s", name);
            } else if (errno != ENOENT) {
                set_err(r, why);        // the stream is lost: stop
                return;
            }
        }
        p += len + (p[len] == '\n' ? 1 : 0);
    }
}

// A POST is never repeated by the network thread: a connection that broke after the article went
// out may have posted it, and the user decides whether to send it again.
static void do_post(const net_job_t *j, net_result_t *r)
{
    char why[200] = "";
    errno = 0;
    if (j->post == NULL || nntp_post(&g.nntp, j->post, j->post_len, why, sizeof why) < 0)
        set_err(r, j->post == NULL ? "nothing to post" : why);
}

// Tries the job's own account on a connection of its own: log in, quit. The app's connection is
// closed first (one TLS session at a time costs less memory); the next job reconnects.
static void do_test(const net_job_t *j, net_result_t *r)
{
    mail_server_t s = { .host = j->host, .port = j->port, .user = j->user[0] != '\0' ? j->user : NULL,
                        .pass = j->pass, .timeout_ms = TIMEOUT_MS, .cancel_fd = g.cancel[0] };
    char why[200] = "";
    drop_connection();
    nntp_t t;
    memset(&t, 0, sizeof t);
    errno = 0;
    if (nntp_open(&t, &s, why, sizeof why) < 0) {
        set_err(r, why);
        fprintf(stderr, "usenet: test: %s: %s\n", j->host, r->msg);
        return;
    }
    r->can_post = t.can_post;
    nntp_close(&t);
}

static void run_once(const net_job_t *j, net_result_t *r)
{
    if (!connect_ok(r))
        return;
    switch (j->kind) {
    case NJ_COUNTS: do_counts(j, r); break;
    case NJ_LIST: do_list(j, r); break;
    case NJ_GROUP: do_group(j, r); break;
    case NJ_ARTICLE: do_article(j, r); break;
    case NJ_POST: do_post(j, r); break;
    case NJ_TEST: break;
    }
    if (r->err == 0)
        r->can_post = g.nntp.can_post;
}

static void result_clear(net_result_t *r)
{
    for (size_t i = 0; i < r->nov; i++)
        free(r->ov[i]);
    free(r->ov);
    free(r->raw);
    for (size_t i = 0; i < r->ncounts; i++)
        free(r->counts[i].name);
    free(r->counts);
    if (r->list != NULL)
        glist_free(r->list);
    free(r->list);
    r->ov = NULL;
    r->raw = NULL;
    r->counts = NULL;
    r->list = NULL;
    r->nov = r->ncounts = r->raw_len = 0;
}

static void run_job(const net_job_t *j, net_result_t *r)
{
    r->kind = j->kind;
    r->gen = j->gen;
    r->num = j->num;
    snprintf(r->group, sizeof r->group, "%s", j->group);
    if (j->kind == NJ_TEST) {
        do_test(j, r);
        return;
    }
    bool was_open = g.open;
    run_once(j, r);
    // A connection the server dropped while idle fails the first command on it: reconnect, once.
    if (r->err == EIO && was_open && j->kind != NJ_POST) {
        drop_connection();
        result_clear(r);
        r->err = 0;
        r->msg[0] = '\0';
        run_once(j, r);
    }
    // After these the stream may be out of step: the next job starts a new connection.
    if (r->err == EIO || r->err == ETIMEDOUT || r->err == ECANCELED || r->err == ENOMEM)
        drop_connection();
}

static int worker(void *arg)
{
    (void)arg;
    for (;;) {
        mtx_lock(&g.lock);
        while (g.njobs == 0 && !g.quit)
            cnd_wait(&g.wake, &g.lock);
        if (g.quit) {
            mtx_unlock(&g.lock);
            break;
        }
        net_job_t job = g.jobs[0];
        memmove(g.jobs, g.jobs + 1, (g.njobs - 1) * sizeof g.jobs[0]);
        g.njobs--;
        mtx_unlock(&g.lock);

        net_result_t *r = calloc(1, sizeof *r);
        if (r == NULL) {
            if (job.kind == NJ_LIST)
                atomic_store(&g.listing, -1);
            free(job.names);
            free(job.post);
            continue;
        }
        run_job(&job, r);
        if (job.kind == NJ_LIST)
            atomic_store(&g.listing, -1);
        memset(job.pass, 0, sizeof job.pass);
        free(job.names);
        free(job.post);
        mtx_lock(&g.lock);
        if (g.nresults < sizeof g.results / sizeof g.results[0]) {
            g.results[g.nresults++] = r;
            char one = 1;
            ssize_t w = write(g.done[1], &one, 1);
            (void)w;
        } else {
            net_result_free(r);
        }
        mtx_unlock(&g.lock);
    }
    drop_connection();
    return 0;
}

// ---- The UI's side ---------------------------------------------------------------------------

int net_start(void)
{
    memset(&g, 0, sizeof g);
    atomic_store(&g.listing, -1);
    if (pipe(g.done) < 0)
        return -1;
    if (pipe(g.cancel) < 0) {
        close(g.done[0]);
        close(g.done[1]);
        return -1;
    }
    mtx_init(&g.lock, mtx_plain);
    cnd_init(&g.wake);
    if (thrd_create(&g.thread, worker, NULL) != thrd_success) {
        close(g.done[0]);
        close(g.done[1]);
        close(g.cancel[0]);
        close(g.cancel[1]);
        errno = EAGAIN;
        return -1;
    }
    g.running = true;
    return g.done[0];
}

void net_set_account(const char *host, int port, const char *user, const char *pass)
{
    mtx_lock(&g.lock);
    snprintf(g.host, sizeof g.host, "%s", host);
    snprintf(g.user, sizeof g.user, "%s", user);
    snprintf(g.pass, sizeof g.pass, "%s", pass);
    g.port = port;
    g.account_changed = true;
    mtx_unlock(&g.lock);
}

int net_submit(const net_job_t *j)
{
    mtx_lock(&g.lock);
    if (g.njobs == QUEUE_MAX) {
        mtx_unlock(&g.lock);
        errno = EBUSY;
        return -1;
    }
    g.jobs[g.njobs++] = *j;
    if (j->kind == NJ_LIST)
        atomic_store(&g.listing, 0);
    cnd_signal(&g.wake);
    mtx_unlock(&g.lock);
    return 0;
}

long net_list_progress(void)
{
    return atomic_load(&g.listing);
}

net_result_t *net_take(void)
{
    mtx_lock(&g.lock);
    net_result_t *r = NULL;
    if (g.nresults > 0) {
        r = g.results[0];
        memmove(g.results, g.results + 1, (g.nresults - 1) * sizeof g.results[0]);
        g.nresults--;
    }
    if (r != NULL) {
        // One doorbell byte per queued result, so this read never blocks (the kernel's pipes
        // ignore O_NONBLOCK: draining an empty pipe hung the mail client's UI).
        char one;
        ssize_t n = read(g.done[0], &one, 1);
        (void)n;
    }
    mtx_unlock(&g.lock);
    return r;
}

void net_result_free(net_result_t *r)
{
    if (r == NULL)
        return;
    result_clear(r);
    free(r);
}

void net_stop(void)
{
    if (!g.running)
        return;
    mtx_lock(&g.lock);
    g.quit = true;
    cnd_signal(&g.wake);
    mtx_unlock(&g.lock);
    char one = 1;
    ssize_t w = write(g.cancel[1], &one, 1);    // aborts a wait inside the job
    (void)w;
    thrd_join(g.thread, NULL);
    for (size_t i = 0; i < g.nresults; i++)
        net_result_free(g.results[i]);
    for (size_t i = 0; i < g.njobs; i++) {
        free(g.jobs[i].names);
        free(g.jobs[i].post);
    }
    close(g.done[0]);
    close(g.done[1]);
    close(g.cancel[0]);
    close(g.cancel[1]);
    mtx_destroy(&g.lock);
    cnd_destroy(&g.wake);
    g.running = false;
}
