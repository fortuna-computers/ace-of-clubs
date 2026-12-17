// net: see net.h.
#include "net.h"

#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <unistd.h>

#include "body.h"
#include "imap.h"
#include "mime.h"

#define QUEUE_MAX 8
#define PART_MAX (1024u * 1024)         // bytes of a body fetched
#define HEADER_MAX (32u * 1024)
#define TIMEOUT_MS 30000
#define ATT_MAX 32

static struct {
    mtx_t lock;
    cnd_t wake;
    thrd_t thread;
    bool running, quit;
    int done[2];                        // result pipe
    int cancel[2];                      // readable: abort what waits
    net_job_t jobs[QUEUE_MAX];
    size_t njobs;
    net_result_t *results[QUEUE_MAX * 2];
    size_t nresults;
    char host[128], user[128], pass[128];
    int port;
    bool account_changed;
    // owned by the thread
    imap_t *imap;
    char selected[256];
    imap_sel_t sel;
    atomic_size_t progress;
    atomic_bool stop_job;
} g;

// ---- Jobs, on the thread ----------------------------------------------------------------

static void fail(net_result_t *r, const char *what, imap_t *m)
{
    r->err = errno != 0 ? errno : EIO;
    snprintf(r->msg, sizeof r->msg, "%s: %s", what, m != NULL ? imap_error(m) : strerror(r->err));
}

static void drop_connection(void)
{
    imap_close(g.imap);
    g.imap = NULL;
    g.selected[0] = '\0';
}

// Opens the connection if it isn't. false: r says why.
static bool connect_ok(net_result_t *r)
{
    mtx_lock(&g.lock);
    bool changed = g.account_changed;
    g.account_changed = false;
    mail_server_t s = { .host = g.host, .port = g.port, .user = g.user, .pass = g.pass,
                        .timeout_ms = TIMEOUT_MS, .cancel_fd = g.cancel[0] };
    char host[128], user[128], pass[128];
    snprintf(host, sizeof host, "%s", g.host);
    snprintf(user, sizeof user, "%s", g.user);
    snprintf(pass, sizeof pass, "%s", g.pass);
    s.host = host;
    s.user = user;
    s.pass = pass;
    mtx_unlock(&g.lock);
    if (changed)
        drop_connection();
    if (g.imap != NULL)
        return true;
    if (host[0] == '\0' || user[0] == '\0') {
        r->err = ENOENT;
        snprintf(r->msg, sizeof r->msg, "no account set up");
        return false;
    }
    char why[200] = "";
    errno = 0;
    g.imap = imap_open(&s, why, sizeof why);
    memset(pass, 0, sizeof pass);
    if (g.imap == NULL) {
        r->err = errno != 0 ? errno : EIO;
        snprintf(r->msg, sizeof r->msg, "%s", why[0] != '\0' ? why : strerror(r->err));
        return false;
    }
    return true;
}

// After a failed call: a broken connection is dropped, so the next job reconnects.
static void after_fail(const net_result_t *r)
{
    if (r->err != ENOENT && r->err != EINVAL)
        drop_connection();
}

static bool select_ok(const char *folder, net_result_t *r)
{
    if (g.selected[0] != '\0' && strcmp(g.selected, folder) == 0)
        return true;
    g.selected[0] = '\0';
    errno = 0;
    if (imap_select(g.imap, folder, &g.sel) < 0) {
        fail(r, "can't open the folder", g.imap);
        after_fail(r);
        return false;
    }
    snprintf(g.selected, sizeof g.selected, "%s", folder);
    return true;
}

static void do_folders(net_result_t *r)
{
    errno = 0;
    if (imap_list(g.imap, &r->folders, &r->nfolders) < 0) {
        fail(r, "can't list the folders", g.imap);
        after_fail(r);
    }
}

typedef struct {
    cache_msg_t *v;
    size_t n, cap;
    uint32_t above;     // keep only UIDs above this
    bool oom;
} collect_t;

// Copies src into dst (size bytes with the NUL), cut at a UTF-8 character boundary.
static void copy_cut(char *dst, size_t size, const char *src)
{
    size_t n = strlen(src);
    if (n >= size) {
        n = size - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void add_msg(void *user, const imap_fetch_t *m, bool headers)
{
    collect_t *c = user;
    if (m->uid == 0 || m->uid <= c->above)
        return;
    if (c->n == c->cap) {
        size_t cap = c->cap != 0 ? c->cap * 2 : 32;
        cache_msg_t *v = realloc(c->v, cap * sizeof *v);
        if (v == NULL) {
            c->oom = true;
            return;
        }
        c->v = v;
        c->cap = cap;
    }
    cache_msg_t *o = &c->v[c->n++];
    memset(o, 0, sizeof *o);
    o->uid = m->uid;
    o->flags = m->flags;
    if (!headers)
        return;
    o->date = body_parse_internaldate(m->internaldate);
    const imap_addrs_t *f = &m->env.from;
    if (f->n > 0)
        copy_cut(o->from, sizeof o->from, f->v[0].name[0] != '\0' ? f->v[0].name : f->v[0].addr);
    copy_cut(o->subject, sizeof o->subject, m->env.subject);
}

static void on_headers(void *user, const imap_fetch_t *m) { add_msg(user, m, true); }
static void on_flags(void *user, const imap_fetch_t *m) { add_msg(user, m, false); }

static void do_sync(const net_job_t *j, net_result_t *r)
{
    if (!select_ok(j->folder, r))
        return;
    r->uidvalidity = g.sel.uidvalidity;
    uint32_t top = j->top_uid, low = j->low_uid;
    if (j->uidvalidity != g.sel.uidvalidity) {
        r->reset = j->uidvalidity != 0;
        top = low = 0;
    }
    if (g.sel.exists == 0)
        return;
    char crit[48];
    if (low != 0)
        snprintf(crit, sizeof crit, "UID %u:*", (unsigned)low);
    else {
        unsigned n = j->first_n != 0 ? j->first_n : 50;
        unsigned first = g.sel.exists > n ? g.sel.exists - n + 1 : 1;
        snprintf(crit, sizeof crit, "%u:*", first);
    }
    errno = 0;
    if (imap_search_uids(g.imap, crit, &r->uids, &r->nuids) < 0) {
        fail(r, "can't list the messages", g.imap);
        after_fail(r);
        return;
    }
    if (r->nuids == 0)
        return;
    uint32_t newest = r->uids[r->nuids - 1];
    char set[48];
    collect_t heads = { .above = top };
    if (newest > top) {
        uint32_t from = low == 0 ? r->uids[0] : top + 1;
        snprintf(set, sizeof set, "%u:*", (unsigned)from);
        errno = 0;
        if (imap_fetch_headers(g.imap, set, on_headers, &heads) < 0 || heads.oom) {
            if (heads.oom)
                errno = ENOMEM;
            fail(r, "can't read the headers", g.imap);
            after_fail(r);
            free(heads.v);
            return;
        }
    }
    r->msgs = heads.v;
    r->nmsgs = heads.n;
    if (low != 0 && top >= low) {
        collect_t fl = { .above = 0 };
        snprintf(set, sizeof set, "%u:%u", (unsigned)low, (unsigned)top);
        errno = 0;
        if (imap_fetch_flags(g.imap, set, on_flags, &fl) < 0 || fl.oom) {
            if (fl.oom)
                errno = ENOMEM;
            fail(r, "can't read the flags", g.imap);
            after_fail(r);
            free(fl.v);
            return;
        }
        r->flags = fl.v;
        r->nflags = fl.n;
    }
}

typedef struct {
    char *p;
    size_t len, cap;
} sink_t;

static int sink_write(void *user, const char *buf, size_t n)
{
    sink_t *s = user;
    if (s->len + n + 1 > s->cap) {
        size_t cap = s->cap != 0 ? s->cap : 4096;
        while (s->len + n + 1 > cap)
            cap *= 2;
        char *q = realloc(s->p, cap);
        if (q == NULL)
            return 1;
        s->p = q;
        s->cap = cap;
    }
    memcpy(s->p + s->len, buf, n);
    s->len += n;
    s->p[s->len] = '\0';
    return 0;
}

// The parts that are not the text shown (p): files, images, anything with a name.
static void collect_atts(const mime_part_t *x, const mime_part_t *shown, net_result_t *r)
{
    if (x->nkids > 0) {
        for (size_t i = 0; i < x->nkids; i++)
            collect_atts(&x->kids[i], shown, r);
        return;
    }
    if (x == shown || r->natts >= ATT_MAX)
        return;
    if (x->filename[0] == '\0' && strcmp(x->disposition, "attachment") != 0 && strcmp(x->type, "text") == 0)
        return;
    if (r->atts == NULL) {
        r->atts = calloc(ATT_MAX, sizeof *r->atts);
        if (r->atts == NULL)
            return;
    }
    net_att_t *a = &r->atts[r->natts++];
    snprintf(a->type, sizeof a->type, "%s/%s", x->type, x->subtype);
    snprintf(a->name, sizeof a->name, "%s", x->filename[0] != '\0' ? x->filename : a->type);
    snprintf(a->section, sizeof a->section, "%s", x->section);
    snprintf(a->encoding, sizeof a->encoding, "%s", x->encoding);
    a->size = x->size;
}

static void do_body(const net_job_t *j, net_result_t *r)
{
    if (!select_ok(j->folder, r))
        return;
    mime_part_t *root = NULL;
    errno = 0;
    if (imap_fetch_structure(g.imap, j->uid, &root) < 0) {
        fail(r, "can't read the message", g.imap);
        after_fail(r);
        return;
    }
    bool html;
    const mime_part_t *p = body_pick(root, &html);
    collect_atts(root, p, r);
    sink_t hdr = { 0 }, part = { 0 };
    char *text = NULL;
    errno = 0;
    if (imap_fetch_part(g.imap, j->uid, "HEADER", HEADER_MAX, sink_write, &hdr) < 0) {
        fail(r, "can't read the message header", g.imap);
        after_fail(r);
        goto done;
    }
    if (p == NULL) {
        text = strdup("*(This message has no text to show.)*");
    } else {
        errno = 0;
        if (imap_fetch_part(g.imap, j->uid, p->section, PART_MAX, sink_write, &part) < 0) {
            fail(r, "can't read the message", g.imap);
            after_fail(r);
            goto done;
        }
        char *dec = body_decode(p, part.p != NULL ? part.p : "", part.len, html);
        if (dec == NULL) {
            r->err = errno != 0 ? errno : EIO;
            snprintf(r->msg, sizeof r->msg, "can't decode the message: %s", strerror(r->err));
            goto done;
        }
        text = dec;
    }
    if (text == NULL) {
        r->err = ENOMEM;
        snprintf(r->msg, sizeof r->msg, "out of memory");
        goto done;
    }
    r->text = body_render(hdr.p, hdr.len, text);
    if (r->text == NULL) {
        r->err = ENOMEM;
        snprintf(r->msg, sizeof r->msg, "out of memory");
    }
done:
    free(text);
    free(hdr.p);
    free(part.p);
    imap_part_free(root);
}

#define MORE_N 50

static void do_more(const net_job_t *j, net_result_t *r)
{
    if (!select_ok(j->folder, r))
        return;
    if (j->low_uid <= 1) {
        r->exhausted = true;
        return;
    }
    char crit[48];
    snprintf(crit, sizeof crit, "UID 1:%u", (unsigned)(j->low_uid - 1));
    errno = 0;
    if (imap_search_uids(g.imap, crit, &r->uids, &r->nuids) < 0) {
        fail(r, "can't list the messages", g.imap);
        after_fail(r);
        return;
    }
    r->exhausted = r->nuids <= MORE_N;
    if (r->nuids == 0)
        return;
    size_t first = r->nuids > MORE_N ? r->nuids - MORE_N : 0;
    char set[48];
    snprintf(set, sizeof set, "%u:%u", (unsigned)r->uids[first], (unsigned)r->uids[r->nuids - 1]);
    collect_t heads = { .above = 0 };
    errno = 0;
    if (imap_fetch_headers(g.imap, set, on_headers, &heads) < 0 || heads.oom) {
        if (heads.oom)
            errno = ENOMEM;
        fail(r, "can't read the headers", g.imap);
        after_fail(r);
        free(heads.v);
        return;
    }
    r->msgs = heads.v;
    r->nmsgs = heads.n;
    free(r->uids);      // the cache is not told these: they are only older messages
    r->uids = NULL;
    r->nuids = 0;
}

static void do_flags(const net_job_t *j, net_result_t *r)
{
    char names[40] = "";
    if (j->flag_bits & IMAP_F_SEEN)
        strcat(names, "\\Seen");
    if (j->flag_bits & IMAP_F_FLAGGED)
        strcat(names, names[0] != '\0' ? " \\Flagged" : "\\Flagged");
    if (!select_ok(j->folder, r))
        return;
    char set[16];
    snprintf(set, sizeof set, "%u", (unsigned)j->uid);
    errno = 0;
    if (imap_store_flags(g.imap, set, names, j->add) < 0) {
        fail(r, "can't change the flags", g.imap);
        after_fail(r);
    }
}

static void do_delete(const net_job_t *j, net_result_t *r)
{
    if (!select_ok(j->folder, r))
        return;
    char set[16];
    snprintf(set, sizeof set, "%u", (unsigned)j->uid);
    errno = 0;
    int rc = j->dest[0] != '\0' ? imap_move(g.imap, set, j->dest) : imap_delete(g.imap, set);
    if (rc < 0) {
        fail(r, "can't delete the message", g.imap);
        after_fail(r);
    }
}

typedef struct {
    FILE *f;
    body_stream_t dec;
    uint8_t *buf;
    size_t cap, written;
    int werr;           // errno of a failed write or decode
} save_t;

static int save_write(void *user, const char *data, size_t n)
{
    save_t *s = user;
    if (atomic_load(&g.stop_job))
        return 1;
    if (n + 4 > s->cap) {
        uint8_t *b = realloc(s->buf, n + 4);
        if (b == NULL) {
            s->werr = ENOMEM;
            return 1;
        }
        s->buf = b;
        s->cap = n + 4;
    }
    long k = body_stream_feed(&s->dec, data, n, s->buf);
    if (k < 0) {
        s->werr = errno;
        return 1;
    }
    if (k > 0 && fwrite(s->buf, 1, (size_t)k, s->f) != (size_t)k) {
        s->werr = errno != 0 ? errno : EIO;
        return 1;
    }
    s->written += (size_t)k;
    atomic_store(&g.progress, s->written);
    return 0;
}

static void do_save(const net_job_t *j, net_result_t *r)
{
    if (!select_ok(j->folder, r))
        return;
    save_t s = { 0 };
    s.f = fopen(j->path, "wb");
    if (s.f == NULL) {
        r->err = errno != 0 ? errno : EIO;
        snprintf(r->msg, sizeof r->msg, "can't write %.120s: %s", j->path, strerror(r->err));
        return;
    }
    body_stream_init(&s.dec, j->encoding);
    atomic_store(&g.progress, 0);
    errno = 0;
    int rc = imap_fetch_part(g.imap, j->uid, j->section, 0x7fffffff, save_write, &s);
    bool close_bad = fclose(s.f) != 0;
    if (rc < 0 || s.werr != 0 || close_bad) {
        if (s.werr != 0) {
            r->err = s.werr;
            snprintf(r->msg, sizeof r->msg, "can't save %.120s: %s", j->path, strerror(s.werr));
            drop_connection();      // the part was left half read
        } else if (close_bad && rc >= 0) {
            r->err = errno != 0 ? errno : EIO;
            snprintf(r->msg, sizeof r->msg, "can't write %.120s: %s", j->path, strerror(r->err));
        } else {
            fail(r, atomic_load(&g.stop_job) ? "stopped" : "can't read the attachment", g.imap);
            after_fail(r);
        }
        remove(j->path);
    } else {
        r->saved = s.written;
    }
    free(s.buf);
    atomic_store(&g.progress, 0);
}

static void run_job(const net_job_t *j, net_result_t *r)
{
    r->kind = j->kind;
    snprintf(r->folder, sizeof r->folder, "%s", j->folder);
    r->uid = j->uid;
    if (!connect_ok(r))
        return;
    switch (j->kind) {
    case NJ_FOLDERS: do_folders(r); break;
    case NJ_SYNC: do_sync(j, r); break;
    case NJ_BODY: do_body(j, r); break;
    case NJ_FLAGS: do_flags(j, r); break;
    case NJ_DELETE: do_delete(j, r); break;
    case NJ_MORE: do_more(j, r); break;
    case NJ_SAVE: do_save(j, r); break;
    }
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
        if (r == NULL)
            continue;
        atomic_store(&g.stop_job, false);
        run_job(&job, r);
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

// ---- The UI's side ----------------------------------------------------------------------

int net_start(void)
{
    memset(&g, 0, sizeof g);
    if (pipe(g.done) < 0)
        return -1;
    if (pipe(g.cancel) < 0) {
        close(g.done[0]);
        close(g.done[1]);
        return -1;
    }
    fcntl(g.done[0], F_SETFL, fcntl(g.done[0], F_GETFL) | O_NONBLOCK);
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
    cnd_signal(&g.wake);
    mtx_unlock(&g.lock);
    return 0;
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
    if (g.nresults == 0) {
        char buf[16];
        // The pipe is only a doorbell: empty it with the queue.
        ssize_t n;
        do {
            n = read(g.done[0], buf, sizeof buf);
        } while (n == (ssize_t)sizeof buf);
    }
    mtx_unlock(&g.lock);
    return r;
}

void net_result_free(net_result_t *r)
{
    if (r == NULL)
        return;
    free(r->folders);
    free(r->msgs);
    free(r->flags);
    free(r->uids);
    free(r->text);
    free(r->atts);
    free(r);
}

size_t net_progress(void)
{
    return atomic_load(&g.progress);
}

void net_stop_job(void)
{
    atomic_store(&g.stop_job, true);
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
    close(g.done[0]);
    close(g.done[1]);
    close(g.cancel[0]);
    close(g.cancel[1]);
    mtx_destroy(&g.lock);
    cnd_destroy(&g.wake);
    g.running = false;
}
