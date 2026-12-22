// mail_net: see mail_net.h.
#include "mail_net.h"
#include "mail_draft.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <unistd.h>

#include "body.h"
#include "imap.h"
#include "smtp.h"
#include "mail_date.h"

#define QUEUE_MAX 24       // a message with many pictures asks for each
#define HEADER_MAX (64u * 1024)
#define PART_MAX (1024u * 1024)
#define TIMEOUT_MS 30000

static struct {
    mtx_t lock;
    cnd_t wake;
    thrd_t thread;
    bool running, quit;
    int done[2];                        // result pipe
    int cancel[2];                      // readable: abort what waits
    net_job_t jobs[QUEUE_MAX];
    size_t njobs;
    net_result_t *results[QUEUE_MAX * 2 + 4];
    size_t nresults;
    char host[128], user[128], pass[128];
    int port;
    bool account_changed;
    atomic_uint gen;
    atomic_size_t progress;
    atomic_bool stop_job;
    // owned by the thread
    imap_t *imap;
    char selected[256];
    imap_sel_t sel;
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
    o->date = mail_parse_internaldate(m->internaldate);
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
    size_t page = j->first_n != 0 ? j->first_n : MORE_N;
    r->exhausted = r->nuids <= page;
    if (r->nuids == 0)
        return;
    size_t first = r->nuids > page ? r->nuids - page : 0;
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

// Reads the structure, the header block and the text part to show (HTML if asked and there is
// one, else plain, else HTML). The text stays as sent: the UI thread decodes it.
static void do_body(const net_job_t *j, net_result_t *r)
{
    // No message has UID 0, yet the server was once asked for it (18.16.9): say so, loudly.
    if (j->uid == 0) {
        r->err = EINVAL;
        snprintf(r->msg, sizeof r->msg, "can't read the message: asked for UID 0");
        fprintf(stderr, "mail: BODY job for UID 0 in %s\n", j->folder);
        return;
    }
    if (!select_ok(j->folder, r))
        return;
    errno = 0;
    if (imap_fetch_structure(g.imap, j->uid, &r->root) < 0) {
        fail(r, "can't read the message", g.imap);
        after_fail(r);
        return;
    }
    const mime_part_t *plain, *html;
    body_pick(r->root, &plain, &html);
    r->shown = j->prefer_html && html != NULL ? html : plain != NULL ? plain : html;
    sink_t hdr = { 0 }, part = { 0 };
    errno = 0;
    if (imap_fetch_part(g.imap, j->uid, "HEADER", HEADER_MAX, sink_write, &hdr) < 0) {
        fail(r, "can't read the message header", g.imap);
        after_fail(r);
        goto bad;
    }
    if (r->shown != NULL) {
        errno = 0;
        if (imap_fetch_part(g.imap, j->uid, r->shown->section, PART_MAX, sink_write, &part) < 0) {
            fail(r, "can't read the message", g.imap);
            after_fail(r);
            goto bad;
        }
    }
    if (j->mark_seen) {
        char set[16];
        snprintf(set, sizeof set, "%u", (unsigned)j->uid);
        errno = 0;
        if (imap_store_flags(g.imap, set, "\\Seen", true) == 0)
            r->seen_set = true;
        else
            fprintf(stderr, "mail: can't mark the message read: %s\n", imap_error(g.imap));
    }
    r->hdr = hdr.p;
    r->hdr_len = hdr.len;
    r->raw = part.p;
    r->raw_len = part.len;
    return;
bad:
    free(hdr.p);
    free(part.p);
    imap_part_free(r->root);
    r->root = NULL;
    r->shown = NULL;
}

static void do_part(const net_job_t *j, net_result_t *r)
{
    const char *what = j->kind == NJ_ATTACH ? "attachment" : "picture";
    if (j->kind == NJ_PART && j->gen != atomic_load(&g.gen)) {
        r->err = ECANCELED;
        snprintf(r->msg, sizeof r->msg, "another message is open");
        return;
    }
    if (!select_ok(j->folder, r))
        return;
    sink_t part = { 0 };
    errno = 0;
    int rc = imap_fetch_part(g.imap, j->uid, j->section, PART_MAX, sink_write, &part);
    if (rc < 0) {
        char t[40];
        snprintf(t, sizeof t, "can't read the %s", what);
        fail(r, t, g.imap);
        after_fail(r);
        free(part.p);
        return;
    }
    if (rc > 0) {       // cut at the limit: an incomplete picture is no picture
        r->err = EFBIG;
        snprintf(r->msg, sizeof r->msg, "%s over 1 MB", what);
        free(part.p);
        return;
    }
    // The transfer encoding is undone here, off the UI thread; the image library does the rest.
    mime_part_t enc = { 0 };
    snprintf(enc.encoding, sizeof enc.encoding, "%s", j->encoding);
    size_t n = 0;
    uint8_t *bin = body_transfer_decode(&enc, part.p != NULL ? part.p : "", part.len, &n);
    free(part.p);
    if (bin == NULL) {
        r->err = errno != 0 ? errno : EIO;
        snprintf(r->msg, sizeof r->msg, "can't decode the %s: %s", what, strerror(r->err));
        return;
    }
    r->raw = (char *)bin;
    r->raw_len = n;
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
    atomic_store(&g.stop_job, false);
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

// FLAGS, MOVE and DELETE act on one message of the job's folder. The UI has already changed
// its list; a failure is said in the status line and the next SYNC restores the server's state.
static void do_action(const net_job_t *j, net_result_t *r)
{
    if (!select_ok(j->folder, r))
        return;
    char set[16];
    snprintf(set, sizeof set, "%u", (unsigned)j->uid);
    errno = 0;
    int rc;
    const char *what;
    switch (j->kind) {
    case NJ_FLAGS: rc = imap_store_flags(g.imap, set, j->flags, j->add); what = "can't change the flags"; break;
    case NJ_MOVE: rc = imap_move(g.imap, set, j->dest); what = "can't move the message"; break;
    default: rc = imap_delete(g.imap, set); what = "can't delete the message"; break;
    }
    if (rc < 0) {
        fail(r, what, g.imap);
        after_fail(r);
    }
}

void net_send_free(net_send_t *s)
{
    if (s == NULL)
        return;
    free(s->strs);
    free((void *)s->paths);
    free(s->parts);
    free(s);
}

// Deletes the older copy of a draft from `folder` (see draft_stale). `note` gets a sentence when
// that fails: the message itself is safe, only a stale copy stays.
// `all`: no new copy exists (the message was sent): every copy goes, `prev` or by Message-ID.
static void drop_old_draft(const char *folder, uint32_t prev, uint32_t newuid, const char *id, bool all, char *note, size_t nn)
{
    uint32_t *found = NULL;
    size_t nfound = 0;
    net_result_t aux = { 0 };
    bool search = all ? prev == 0 : draft_needs_search(newuid);
    if ((search && (id == NULL || id[0] == '\0')) || (!search && !all && prev == 0))
        return;
    if (!select_ok(folder, &aux)) {
        snprintf(note, nn, "The older draft was not removed: %.120s", aux.msg);
        return;
    }
    if (search) {
        char crit[400];
        snprintf(crit, sizeof crit, "HEADER Message-ID %s", id);
        errno = 0;
        if (imap_search_uids(g.imap, crit, &found, &nfound) < 0) {
            snprintf(note, nn, "The older draft was not removed: %.120s", imap_error(g.imap));
            aux.err = errno != 0 ? errno : EIO;
            after_fail(&aux);
            return;
        }
    }
    uint32_t stale[16];
    size_t ns = 0;
    if (all && prev != 0) {
        stale[ns++] = prev;
    } else if (all) {
        for (; ns < nfound && ns < 16; ns++)
            stale[ns] = found[ns];
    } else {
        ns = draft_stale(prev, newuid, found, nfound, stale, 16);
    }
    free(found);
    for (size_t i = 0; i < ns; i++) {
        char set[16];
        snprintf(set, sizeof set, "%u", (unsigned)stale[i]);
        errno = 0;
        if (imap_delete(g.imap, set) < 0) {
            snprintf(note, nn, "The older draft was not removed: %.120s", imap_error(g.imap));
            aux.err = errno != 0 ? errno : EIO;
            after_fail(&aux);
            return;
        }
    }
}

// Builds the draft and files it in the Drafts folder (\Draft \Seen); an older copy goes away.
static void do_draft(const net_job_t *j, net_result_t *r)
{
    mbuf_t msg = { 0 };
    char why[240] = "";
    errno = 0;
    if (j->send == NULL || j->dest[0] == '\0' || compose_build(&j->send->c, &msg, why, sizeof why) < 0) {
        r->err = errno != 0 ? errno : EINVAL;
        snprintf(r->msg, sizeof r->msg, "%s", why[0] != '\0' ? why : "no draft to save");
        mbuf_free(&msg);
        return;
    }
    if (!connect_ok(r)) {
        mbuf_free(&msg);
        return;
    }
    uint32_t newuid = 0;
    errno = 0;
    if (imap_append(g.imap, j->dest, "\\Draft \\Seen", msg.p, msg.len, &newuid) < 0) {
        fail(r, "can't save the draft", g.imap);
        after_fail(r);
        mbuf_free(&msg);
        return;
    }
    mbuf_free(&msg);
    r->uid = newuid;
    char note[200] = "";
    drop_old_draft(j->dest, j->uid, newuid, j->send->c.message_id, false, note, sizeof note);
    snprintf(r->msg, sizeof r->msg, "%s", note);
}

// Builds the message, sends it by SMTP (a connection of its own), then, over the IMAP
// connection, files a copy in Sent and marks the original answered. Only building and the SMTP
// step fail the job: a failed follow-up leaves err 0 and says so in msg.
static void do_send(const net_job_t *j, net_result_t *r)
{
    mbuf_t msg = { 0 };
    char why[240] = "";
    errno = 0;
    if (j->send == NULL || compose_build(&j->send->c, &msg, why, sizeof why) < 0) {
        r->err = errno != 0 ? errno : EINVAL;
        snprintf(r->msg, sizeof r->msg, "%s", why[0] != '\0' ? why : "nothing to send");
        mbuf_free(&msg);
        return;
    }
    compose_addr_t addr[64];
    const char *rcpt[64];
    int nto = compose_parse_addrs(j->send->c.to, addr, 32);
    int ncc = nto >= 0 ? compose_parse_addrs(j->send->c.cc, addr + nto, 32) : -1;
    if (nto < 0 || ncc < 0 || nto + ncc == 0) {
        r->err = EINVAL;
        snprintf(r->msg, sizeof r->msg, "bad or missing recipient");
        mbuf_free(&msg);
        return;
    }
    for (int i = 0; i < nto + ncc; i++)
        rcpt[i] = addr[i].addr;
    mail_server_t s = { .host = j->host, .port = j->port, .user = j->user, .pass = j->pass,
                        .timeout_ms = TIMEOUT_MS, .cancel_fd = g.cancel[0] };
    errno = 0;
    int rc = smtp_send(&s, j->user, rcpt, (size_t)(nto + ncc), msg.p, msg.len, why, sizeof why);
    if (rc < 0) {
        r->err = errno != 0 ? errno : EIO;
        snprintf(r->msg, sizeof r->msg, "%s", why[0] != '\0' ? why : strerror(r->err));
        mbuf_free(&msg);
        return;
    }
    char note[200] = "";
    net_result_t aux = { 0 };
    bool follow = j->dest[0] != '\0' || j->uid != 0 || j->draft_folder[0] != '\0';
    if (follow && !connect_ok(&aux)) {
        snprintf(note, sizeof note, "Sent, but the IMAP server is not reachable (%.120s).", aux.msg);
    } else if (follow) {
        if (j->dest[0] != '\0') {
            errno = 0;
            if (imap_append(g.imap, j->dest, "\\Seen", msg.p, msg.len, NULL) < 0) {
                snprintf(note, sizeof note, "Sent, but the copy in Sent failed: %.120s", imap_error(g.imap));
                aux.err = errno != 0 ? errno : EIO;
                after_fail(&aux);
            }
        }
        if (j->uid != 0 && j->folder[0] != '\0' && g.imap != NULL && select_ok(j->folder, &aux)) {
            char set[16];
            snprintf(set, sizeof set, "%u", (unsigned)j->uid);
            if (imap_store_flags(g.imap, set, "\\Answered", true) < 0 && note[0] == '\0')
                snprintf(note, sizeof note, "Sent, but the original could not be marked answered: %.120s",
                         imap_error(g.imap));
        }
    }
    if (j->draft_folder[0] != '\0' && g.imap != NULL) {
        // the draft of this message is done with: its UID, or (UID 0) every copy by Message-ID
        char dnote[200] = "";
        drop_old_draft(j->draft_folder, j->draft_uid, 0, j->draft_id, true, dnote, sizeof dnote);
        if (note[0] == '\0' && dnote[0] != '\0')
            snprintf(note, sizeof note, "Sent. %.150s", dnote);
    }
    mbuf_free(&msg);
    snprintf(r->msg, sizeof r->msg, "%s", note);
}

// Tries the job's own account on a connection of its own: log in, log out.
static void do_test(const net_job_t *j, net_result_t *r)
{
    mail_server_t s = { .host = j->host, .port = j->port, .user = j->user, .pass = j->pass,
                        .timeout_ms = TIMEOUT_MS, .cancel_fd = g.cancel[0] };
    char why[200] = "";
    // One connection per process at a time (a second TLS session costs memory and fds, and the
    // test failed while the app itself connected): the test briefly takes the app's place. The
    // next job's connect_ok reconnects with the saved account and select_ok re-selects.
    drop_connection();
    errno = 0;
    imap_t *m = imap_open(&s, why, sizeof why);
    if (m == NULL) {
        r->err = errno != 0 ? errno : EIO;
        snprintf(r->msg, sizeof r->msg, "%s", why[0] != '\0' ? why : strerror(r->err));
        fprintf(stderr, "mail: test: %s: %s\n", j->host, r->msg);
        return;
    }
    imap_close(m);
}

static void run_job(const net_job_t *j, net_result_t *r)
{
    r->kind = j->kind;
    snprintf(r->folder, sizeof r->folder, "%s", j->folder);
    r->uid = j->uid;
    r->tag = j->tag;
    r->gen = j->gen;
    if (j->kind == NJ_TEST) {
        do_test(j, r);
        return;
    }
    if (j->kind == NJ_SEND) {
        do_send(j, r);
        return;
    }
    if (j->kind == NJ_DRAFT) {
        do_draft(j, r);
        return;
    }
    if (!connect_ok(r))
        return;
    switch (j->kind) {
    case NJ_FOLDERS: do_folders(r); break;
    case NJ_SYNC: do_sync(j, r); break;
    case NJ_MORE: do_more(j, r); break;
    case NJ_BODY: do_body(j, r); break;
    case NJ_PART:
    case NJ_ATTACH: do_part(j, r); break;
    case NJ_SAVE: do_save(j, r); break;
    case NJ_FLAGS:
    case NJ_MOVE:
    case NJ_DELETE: do_action(j, r); break;
    case NJ_TEST:
    case NJ_SEND:
    case NJ_DRAFT: break;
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
        if (r == NULL) {
            net_send_free(job.send);
            continue;
        }
        run_job(&job, r);
        memset(job.pass, 0, sizeof job.pass);
        net_send_free(job.send);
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
    if (r != NULL) {
        // One doorbell byte per queued result, so this read never blocks: the
        // kernel's pipes ignore O_NONBLOCK, and draining an empty pipe hung the UI.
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
    free(r->folders);
    free(r->msgs);
    free(r->flags);
    free(r->uids);
    imap_part_free(r->root);
    free(r->hdr);
    free(r->raw);
    free(r);
}

void net_set_generation(unsigned gen)
{
    atomic_store(&g.gen, gen);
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
    for (size_t i = 0; i < g.njobs; i++) {
        net_send_free(g.jobs[i].send);
    }
    close(g.done[0]);
    close(g.done[1]);
    close(g.cancel[0]);
    close(g.cancel[1]);
    mtx_destroy(&g.lock);
    cnd_destroy(&g.wake);
    g.running = false;
}
