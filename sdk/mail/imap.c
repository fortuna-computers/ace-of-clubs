// IMAP4rev1 client: see imap.h.
#include "imap.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_RESPONSE (512u * 1024u)     // one response, literals included
#define MAX_LINE     (64u * 1024u)      // one line outside a literal

struct imap {
    mconn_t c;
    unsigned tag;
    char *caps;
    bool broken;
    char err[256];
};

typedef void (*untagged_fn)(imap_t *m, imap_resp_t *r, void *user);

static void set_err(imap_t *m, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m->err, sizeof m->err, fmt, ap);
    va_end(ap);
}

// Records an I/O failure and breaks the connection.
static int io_fail(imap_t *m, const char *what)
{
    int e = errno;
    m->broken = true;
    switch (e) {
    case ETIMEDOUT: set_err(m, "%s: the server did not answer in time", what); break;
    case ECANCELED: set_err(m, "%s: cancelled", what); break;
    case EMSGSIZE:  set_err(m, "%s: response too long", what); e = EPROTO; break;
    case ENOMEM:    set_err(m, "%s: out of memory", what); break;
    default:        set_err(m, "%s: connection lost", what); e = EIO; break;
    }
    errno = e;
    return -1;
}

// Reads one whole response: a line, then for each `{n}` the n bytes and the rest of the line.
static int read_response(imap_t *m, mbuf_t *b, const char *what)
{
    b->len = 0;
    for (;;) {
        size_t start = b->len;
        if (mconn_getline(&m->c, b, MAX_RESPONSE) != 0)
            return io_fail(m, what);
        if (b->len - start > MAX_LINE) {
            errno = EMSGSIZE;
            return io_fail(m, what);
        }
        long n = imap_literal_len(b->p + start, b->len - start);
        if (n < 0)
            return 0;
        if ((size_t)n > MAX_RESPONSE - b->len) {
            errno = EMSGSIZE;
            return io_fail(m, what);
        }
        if (mconn_read(&m->c, b, (size_t)n) != 0)
            return io_fail(m, what);
    }
}

static int parse_fail(imap_t *m, const char *what, const char *reason)
{
    m->broken = true;
    set_err(m, "%s: cannot read the server's answer (%s)", what, reason);
    errno = EPROTO;
    return -1;
}

static int send_all(imap_t *m, const char *data, size_t n, const char *what)
{
    if (mconn_send(&m->c, data, n) != 0)
        return io_fail(m, what);
    return 0;
}

// Sends `tag cmd CRLF`; the tag goes to tag (16 bytes). 0, or -1 with errno set.
static int send_cmd(imap_t *m, const char *what, const char *cmd, char tag[16])
{
    if (m->broken) {
        set_err(m, "%s: the connection is lost; reconnect", what);
        errno = EIO;
        return -1;
    }
    snprintf(tag, 16, "A%u", ++m->tag);
    size_t cl = strlen(cmd);
    char *line = malloc(strlen(tag) + cl + 4);
    if (line == NULL) {
        set_err(m, "%s: out of memory", what);
        errno = ENOMEM;
        return -1;
    }
    int n = sprintf(line, "%s %s\r\n", tag, cmd);
    int rc = send_all(m, line, (size_t)n, what);
    free(line);
    return rc;
}

// The result of a command's tagged response: 0 for OK; -1 for NO (EACCES for
// LOGIN, else ENOENT) and BAD (EPROTO). Does not free r.
static int tagged_result(imap_t *m, const char *what, const imap_resp_t *r)
{
    if (r->status == IMAP_OK)
        return 0;
    bool no = r->status == IMAP_NO;
    set_err(m, "%s: %s %s", what, no ? "NO" : "BAD", r->text);
    if (no && strcmp(what, "LOGIN") == 0) {
        set_err(m, "LOGIN refused: %s (check the user name and the App Password)", r->text);
        errno = EACCES;
    } else {
        errno = no ? ENOENT : EPROTO;
    }
    return -1;
}

// Reads one response into b and parses it. 0, or -1 with errno set (the
// connection is broken then); b is freed on failure.
static int next_response(imap_t *m, const char *what, mbuf_t *b, imap_resp_t *r)
{
    if (read_response(m, b, what) != 0) {
        mbuf_free(b);
        return -1;
    }
    char why[80] = "";
    if (imap_parse(b->p, b->len, r, why, sizeof why) != 0) {
        mbuf_free(b);
        return parse_fail(m, what, why);
    }
    return 0;
}

// An untagged BYE: the server is closing.
static int bye_fail(imap_t *m, const char *what, const imap_resp_t *r)
{
    set_err(m, "%s: the server closed the connection: %s", what, r->text);
    m->broken = true;
    errno = EIO;
    return -1;
}

// Handles the answers until the tagged one for tag. 0 for OK; -1 as tagged_result,
// BYE (EIO) and I/O errors. If final is not NULL, an OK's response goes there
// (the caller frees it with imap_resp_free).
static int finish(imap_t *m, const char *what, const char *tag, untagged_fn fn, void *user, imap_resp_t *final)
{
    mbuf_t b = { 0 };
    for (;;) {
        imap_resp_t r;
        if (next_response(m, what, &b, &r) != 0)
            return -1;
        if (r.kind == IMAP_TAGGED && strcmp(r.tag, tag) == 0) {
            int res = tagged_result(m, what, &r);
            if (res == 0 && final != NULL)
                *final = r;
            else
                imap_resp_free(&r);
            mbuf_free(&b);
            return res;
        }
        if (r.kind == IMAP_UNTAGGED) {
            if (r.status == IMAP_BYE) {
                bye_fail(m, what, &r);
                imap_resp_free(&r);
                mbuf_free(&b);
                return -1;
            }
            if (fn != NULL)
                fn(m, &r, user);
        }
        imap_resp_free(&r);
    }
}

// Sends `tag cmd CRLF` and handles the answers until the tagged one. 0 for OK;
// -1 for NO (EACCES for LOGIN, else ENOENT), BAD (EPROTO), BYE and I/O errors.
static int run(imap_t *m, const char *what, const char *cmd, untagged_fn fn, void *user)
{
    char tag[16];
    if (send_cmd(m, what, cmd, tag) != 0)
        return -1;
    return finish(m, what, tag, fn, user, NULL);
}

// An IMAP string argument: quoted. Anything that needs a literal is refused.
static int quote_arg(imap_t *m, const char *what, const char *s, char *out, size_t size)
{
    bool literal = false;
    long n = imap_quote(s, out, size, &literal);
    if (n < 0 || literal) {
        set_err(m, "%s: the text cannot be sent as an IMAP string (non-ASCII or too long)", what);
        errno = EINVAL;
        return -1;
    }
    return 0;
}

// The uid set and criteria go into the command as they are: refuse anything that could end it.
static int check_plain(imap_t *m, const char *what, const char *s)
{
    for (const char *p = s; *p != '\0'; p++)
        if ((unsigned char)*p < 0x20 || *p == '"' || *p == '\\') {
            set_err(m, "%s: bad character in the argument", what);
            errno = EINVAL;
            return -1;
        }
    return 0;
}

// ---- capability, login ----

static void on_caps(imap_t *m, imap_resp_t *r, void *user)
{
    (void)user;
    if (r->data == IMAP_D_CAPABILITY && r->caps != NULL) {
        free(m->caps);
        m->caps = r->caps;
        r->caps = NULL;
    }
}

static int get_caps(imap_t *m)
{
    return run(m, "CAPABILITY", "CAPABILITY", on_caps, NULL);
}

static void fail_open(imap_t *m, char *err, size_t errlen, int e)
{
    if (err != NULL && errlen > 0)
        snprintf(err, errlen, "%s", m->err);
    imap_close(m);
    errno = e;
}

imap_t *imap_open(const mail_server_t *s, char *err, size_t errlen)
{
    imap_t *m = calloc(1, sizeof *m);
    if (m == NULL) {
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "out of memory");
        errno = ENOMEM;
        return NULL;
    }
    m->c.fd = -1;
    if (mconn_open(&m->c, s, m->err, sizeof m->err) != 0) {
        int e = errno;
        fail_open(m, err, errlen, e);
        return NULL;
    }

    // greeting
    mbuf_t b = { 0 };
    imap_resp_t r;
    char why[80] = "";
    bool preauth = false;
    if (read_response(m, &b, "greeting") != 0) {
        int e = errno;
        mbuf_free(&b);
        fail_open(m, err, errlen, e);
        return NULL;
    }
    if (imap_parse(b.p, b.len, &r, why, sizeof why) != 0 || r.kind != IMAP_UNTAGGED
        || (r.status != IMAP_OK && r.status != IMAP_PREAUTH)) {
        if (why[0] == '\0')
            snprintf(m->err, sizeof m->err, "%s: not an IMAP server, or it refused us: %.100s", s->host, b.p);
        else
            snprintf(m->err, sizeof m->err, "%s: not an IMAP server (%s)", s->host, why);
        if (why[0] == '\0')
            imap_resp_free(&r);
        mbuf_free(&b);
        fail_open(m, err, errlen, EPROTO);
        return NULL;
    }
    preauth = r.status == IMAP_PREAUTH;
    imap_resp_free(&r);
    mbuf_free(&b);

    if (get_caps(m) != 0)
        goto fail;
    if (!mconn_implicit_tls(s)) {
        if (!imap_has_cap(m->caps, "STARTTLS")) {
            set_err(m, "%s does not offer STARTTLS: refusing to log in over a plain connection", s->host);
            errno = EPROTO;
            goto fail;
        }
        if (run(m, "STARTTLS", "STARTTLS", NULL, NULL) != 0)
            goto fail;
        if (mconn_starttls(&m->c, s, m->err, sizeof m->err) != 0) {
            m->broken = true;
            goto fail;
        }
        if (get_caps(m) != 0)
            goto fail;
    }
    if (!preauth) {
        char u[256], p[256], cmd[560];
        if (quote_arg(m, "LOGIN", s->user != NULL ? s->user : "", u, sizeof u) != 0
            || quote_arg(m, "LOGIN", s->pass != NULL ? s->pass : "", p, sizeof p) != 0)
            goto fail;
        snprintf(cmd, sizeof cmd, "LOGIN %s %s", u, p);
        int rc = run(m, "LOGIN", cmd, NULL, NULL);
        memset(cmd, 0, sizeof cmd);
        memset(p, 0, sizeof p);
        if (rc != 0)
            goto fail;
        if (get_caps(m) != 0)   // the capabilities after login can differ (Gmail: MOVE)
            goto fail;
    }
    return m;
fail: {
        int e = errno;
        fail_open(m, err, errlen, e);
        return NULL;
    }
}

const char *imap_error(imap_t *m) { return m->err; }
const char *imap_caps(imap_t *m) { return m->caps != NULL ? m->caps : ""; }

void imap_close(imap_t *m)
{
    if (m == NULL)
        return;
    if (m->c.fd >= 0 && !m->broken) {
        m->c.timeout_ms = 1000;
        run(m, "LOGOUT", "LOGOUT", NULL, NULL);
    }
    mconn_close(&m->c);
    free(m->caps);
    free(m);
}

// ---- LIST ----

typedef struct {
    imap_folder_t *v;
    size_t n, cap;
    bool nomem;
} folders_t;

static void on_list(imap_t *m, imap_resp_t *r, void *user)
{
    (void)m;
    folders_t *f = user;
    if (r->data != IMAP_D_LIST || f->nomem)
        return;
    if (f->n == f->cap) {
        size_t cap = f->cap != 0 ? f->cap * 2 : 32;
        imap_folder_t *v = realloc(f->v, cap * sizeof *v);
        if (v == NULL) {
            f->nomem = true;
            return;
        }
        f->v = v;
        f->cap = cap;
    }
    f->v[f->n++] = r->folder;
}

int imap_list(imap_t *m, imap_folder_t **out, size_t *n)
{
    folders_t f = { 0 };
    int rc = run(m, "LIST", "LIST \"\" \"*\"", on_list, &f);
    if (rc == 0 && f.nomem) {
        set_err(m, "LIST: out of memory");
        errno = ENOMEM;
        rc = -1;
    }
    if (rc != 0) {
        free(f.v);
        return -1;
    }
    *out = f.v;
    *n = f.n;
    return 0;
}

// ---- SELECT ----

static void on_select(imap_t *m, imap_resp_t *r, void *user)
{
    (void)m;
    imap_sel_t *st = user;
    if (r->data == IMAP_D_EXISTS)
        st->exists = r->num;
    else if (r->data == IMAP_D_NONE && r->has_code_num) {
        if (strcmp(r->code, "UIDVALIDITY") == 0)
            st->uidvalidity = r->code_num;
        else if (strcmp(r->code, "UIDNEXT") == 0)
            st->uidnext = r->code_num;
    }
}

int imap_select(imap_t *m, const char *raw_name, imap_sel_t *st)
{
    char q[300], cmd[320];
    if (quote_arg(m, "SELECT", raw_name, q, sizeof q) != 0)
        return -1;
    snprintf(cmd, sizeof cmd, "SELECT %s", q);
    imap_sel_t got = { 0 };
    if (run(m, "SELECT", cmd, on_select, &got) != 0)
        return -1;
    if (st != NULL)
        *st = got;
    return 0;
}

// ---- SEARCH ----

typedef struct {
    uint32_t *v;
    size_t n, cap;
    bool nomem;
} uids_t;

static void on_search(imap_t *m, imap_resp_t *r, void *user)
{
    (void)m;
    uids_t *u = user;
    if (r->data != IMAP_D_SEARCH || u->nomem || r->nuids == 0)
        return;
    if (u->n + r->nuids > u->cap) {
        size_t cap = u->cap != 0 ? u->cap : 64;
        while (cap < u->n + r->nuids)
            cap *= 2;
        uint32_t *v = realloc(u->v, cap * sizeof *v);
        if (v == NULL) {
            u->nomem = true;
            return;
        }
        u->v = v;
        u->cap = cap;
    }
    memcpy(u->v + u->n, r->uids, r->nuids * sizeof *u->v);
    u->n += r->nuids;
}

int imap_search_uids(imap_t *m, const char *criteria, uint32_t **uids, size_t *n)
{
    if (check_plain(m, "SEARCH", criteria) != 0)
        return -1;
    char *cmd = malloc(strlen(criteria) + 16);
    if (cmd == NULL) {
        set_err(m, "SEARCH: out of memory");
        errno = ENOMEM;
        return -1;
    }
    sprintf(cmd, "UID SEARCH %s", criteria);
    uids_t u = { 0 };
    int rc = run(m, "SEARCH", cmd, on_search, &u);
    free(cmd);
    if (rc == 0 && u.nomem) {
        set_err(m, "SEARCH: out of memory");
        errno = ENOMEM;
        rc = -1;
    }
    if (rc != 0) {
        free(u.v);
        return -1;
    }
    *uids = u.v;
    *n = u.n;
    return 0;
}

// ---- FETCH ----

typedef struct {
    imap_msg_cb cb;
    void *user;
} fetch_ctx_t;

static void on_fetch(imap_t *m, imap_resp_t *r, void *user)
{
    (void)m;
    fetch_ctx_t *f = user;
    if (r->data == IMAP_D_FETCH && f->cb != NULL)
        f->cb(f->user, &r->fetch);
}

static int fetch_items(imap_t *m, const char *what, const char *uid_set, const char *items,
                       imap_msg_cb cb, void *user)
{
    if (check_plain(m, what, uid_set) != 0)
        return -1;
    char cmd[200];
    if ((size_t)snprintf(cmd, sizeof cmd, "UID FETCH %s %s", uid_set, items) >= sizeof cmd) {
        set_err(m, "%s: the UID set is too long", what);
        errno = EINVAL;
        return -1;
    }
    fetch_ctx_t f = { cb, user };
    return run(m, what, cmd, on_fetch, &f);
}

int imap_fetch_headers(imap_t *m, const char *uid_set, imap_msg_cb cb, void *user)
{
    return fetch_items(m, "FETCH", uid_set, "(UID FLAGS INTERNALDATE RFC822.SIZE ENVELOPE)", cb, user);
}

int imap_fetch_flags(imap_t *m, const char *uid_set, imap_msg_cb cb, void *user)
{
    return fetch_items(m, "FETCH", uid_set, "(UID FLAGS)", cb, user);
}

static void on_structure(imap_t *m, imap_resp_t *r, void *user)
{
    (void)m;
    mime_part_t **root = user;
    if (r->data == IMAP_D_FETCH && r->fetch.body != NULL && *root == NULL) {
        *root = r->fetch.body;
        r->fetch.body = NULL;
    }
}

int imap_fetch_structure(imap_t *m, uint32_t uid, mime_part_t **root)
{
    char cmd[64];
    snprintf(cmd, sizeof cmd, "UID FETCH %lu (BODYSTRUCTURE)", (unsigned long)uid);
    mime_part_t *got = NULL;
    if (run(m, "FETCH", cmd, on_structure, &got) != 0) {
        imap_part_free(got);
        return -1;
    }
    if (got == NULL) {
        set_err(m, "FETCH: no message with UID %lu", (unsigned long)uid);
        errno = ENOENT;
        return -1;
    }
    *root = got;
    return 0;
}

// ---- a body part, streamed ----

typedef struct {
    int (*sink)(void *user, const char *buf, size_t n);
    void *user;
    size_t max, sent;
    bool cut, stopped;
} part_ctx_t;

// Reads the literal of n bytes through the sink, up to max; the rest is dropped.
static int stream_literal(imap_t *m, part_ctx_t *p, size_t n, const char *what)
{
    char buf[1024];
    while (n > 0) {
        size_t take = n < sizeof buf ? n : sizeof buf;
        if (mconn_read_raw(&m->c, buf, take) != 0)
            return io_fail(m, what);
        n -= take;
        if (p->stopped)
            continue;
        size_t room = p->max - p->sent;
        size_t give = take < room ? take : room;
        if (give < take)
            p->cut = true;
        if (give > 0 && p->sink(p->user, buf, give) != 0)
            p->stopped = true;
        p->sent += give;
    }
    return 0;
}

int imap_fetch_part(imap_t *m, uint32_t uid, const char *section, size_t max,
                    int (*sink)(void *user, const char *buf, size_t n), void *user)
{
    const char *what = "FETCH";
    if (m->broken) {
        set_err(m, "FETCH: the connection is lost; reconnect");
        errno = EIO;
        return -1;
    }
    if (check_plain(m, what, section) != 0)
        return -1;
    char cmd[160], tag[16];
    snprintf(tag, sizeof tag, "A%u", ++m->tag);
    // ask for one byte more than max: if it comes, the part was longer
    char range[32] = "";
    if (max < 64u * 1024u * 1024u)
        snprintf(range, sizeof range, "<0.%lu>", (unsigned long)max + 1);
    int n = snprintf(cmd, sizeof cmd, "%s UID FETCH %lu (BODY.PEEK[%s]%s)\r\n", tag, (unsigned long)uid, section, range);
    if (n < 0 || (size_t)n >= sizeof cmd) {
        set_err(m, "FETCH: the section is too long");
        errno = EINVAL;
        return -1;
    }
    if (send_all(m, cmd, (size_t)n, what) != 0)
        return -1;

    part_ctx_t p = { .sink = sink, .user = user, .max = max };
    bool got = false;
    mbuf_t b = { 0 };
    for (;;) {
        b.len = 0;
        if (mconn_getline(&m->c, &b, MAX_LINE) != 0) {
            mbuf_free(&b);
            return io_fail(m, what);
        }
        long lit = imap_literal_len(b.p, b.len);
        if (lit >= 0 && b.p[0] == '*' && strstr(b.p, " FETCH ") != NULL && strstr(b.p, "BODY[") != NULL && !got) {
            got = true;
            if (stream_literal(m, &p, (size_t)lit, what) != 0) {
                mbuf_free(&b);
                return -1;
            }
            b.len = 0;
            if (mconn_getline(&m->c, &b, MAX_LINE) != 0) {     // the closing ")" line
                mbuf_free(&b);
                return io_fail(m, what);
            }
            continue;
        }
        if (lit >= 0) {     // some other response with a literal: skip it and its tail
            if (mconn_read(&m->c, NULL, (size_t)lit) != 0 || (b.len = 0, mconn_getline(&m->c, &b, MAX_LINE)) != 0) {
                mbuf_free(&b);
                return io_fail(m, what);
            }
            continue;
        }
        size_t tl = strlen(tag);
        if (strncmp(b.p, tag, tl) == 0 && b.p[tl] == ' ') {
            const char *st = b.p + tl + 1;
            int rc = 0;
            if (strncasecmp(st, "OK", 2) != 0) {
                bool no = strncasecmp(st, "NO", 2) == 0;
                char *e = strpbrk(b.p, "\r\n");
                if (e != NULL)
                    *e = '\0';
                set_err(m, "FETCH: %s", st);
                errno = no ? ENOENT : EPROTO;
                rc = -1;
            } else if (p.stopped) {
                set_err(m, "FETCH: stopped by the caller");
                errno = ECANCELED;
                rc = -1;
            } else if (!got) {
                set_err(m, "FETCH: no part \"%s\" in message %lu", section, (unsigned long)uid);
                errno = ENOENT;
                rc = -1;
            } else {
                rc = p.cut ? 1 : 0;
            }
            mbuf_free(&b);
            return rc;
        }
        if (strncmp(b.p, "* BYE", 5) == 0) {
            m->broken = true;
            set_err(m, "FETCH: the server closed the connection");
            mbuf_free(&b);
            errno = EIO;
            return -1;
        }
        // other untagged lines (EXISTS, FLAGS updates) are not needed here
    }
}

// ---- STORE, MOVE, NOOP ----

int imap_store_flags(imap_t *m, const char *uid_set, const char *flags, bool add)
{
    if (check_plain(m, "STORE", uid_set) != 0)
        return -1;
    char cmd[200];
    if ((size_t)snprintf(cmd, sizeof cmd, "UID STORE %s %cFLAGS.SILENT (%s)", uid_set, add ? '+' : '-', flags)
        >= sizeof cmd) {
        set_err(m, "STORE: the arguments are too long");
        errno = EINVAL;
        return -1;
    }
    for (const char *p = flags; *p != '\0'; p++)
        if ((unsigned char)*p < 0x20 || *p == '(' || *p == ')' || *p == '"') {
            set_err(m, "STORE: bad character in the flags");
            errno = EINVAL;
            return -1;
        }
    return run(m, "STORE", cmd, NULL, NULL);
}

int imap_move(imap_t *m, const char *uid_set, const char *raw_folder)
{
    if (check_plain(m, "MOVE", uid_set) != 0)
        return -1;
    char q[300], cmd[400];
    if (quote_arg(m, "MOVE", raw_folder, q, sizeof q) != 0)
        return -1;
    if (imap_has_cap(m->caps, "MOVE")) {
        snprintf(cmd, sizeof cmd, "UID MOVE %s %s", uid_set, q);
        return run(m, "MOVE", cmd, NULL, NULL);
    }
    snprintf(cmd, sizeof cmd, "UID COPY %s %s", uid_set, q);
    if (run(m, "COPY", cmd, NULL, NULL) != 0)
        return -1;
    return imap_delete(m, uid_set);
}

int imap_delete(imap_t *m, const char *uid_set)
{
    if (imap_store_flags(m, uid_set, "\\Deleted", true) != 0)
        return -1;
    char cmd[100];
    if (imap_has_cap(m->caps, "UIDPLUS")) {
        snprintf(cmd, sizeof cmd, "UID EXPUNGE %s", uid_set);
        return run(m, "EXPUNGE", cmd, NULL, NULL);
    }
    return run(m, "EXPUNGE", "EXPUNGE", NULL, NULL);
}

// ---- APPEND ----

int imap_append(imap_t *m, const char *raw_folder, const char *flags,
                const char *msg, size_t len, uint32_t *uid)
{
    if (uid != NULL)
        *uid = 0;
    char q[300], cmd[400];
    if (quote_arg(m, "APPEND", raw_folder, q, sizeof q) != 0)
        return -1;
    for (const char *p = flags; *p != '\0'; p++)
        if ((unsigned char)*p < 0x20 || *p == '(' || *p == ')' || *p == '"') {
            set_err(m, "APPEND: bad character in the flags");
            errno = EINVAL;
            return -1;
        }
    int n = snprintf(cmd, sizeof cmd, "APPEND %s (%s) {%zu}", q, flags, len);
    if (n < 0 || (size_t)n >= sizeof cmd) {
        set_err(m, "APPEND: the arguments are too long");
        errno = EINVAL;
        return -1;
    }
    char tag[16];
    if (send_cmd(m, "APPEND", cmd, tag) != 0)
        return -1;

    // Wait for the "+": a NO or BAD here means the server refused the literal,
    // and no bytes are sent.
    mbuf_t b = { 0 };
    for (;;) {
        imap_resp_t r;
        if (next_response(m, "APPEND", &b, &r) != 0)
            return -1;
        int res = 1;    // 1: keep reading
        if (r.kind == IMAP_CONTINUE) {
            res = 0;
        } else if (r.kind == IMAP_TAGGED && strcmp(r.tag, tag) == 0) {
            res = tagged_result(m, "APPEND", &r);
            if (res == 0) {     // OK before any "+": not what a literal gets
                m->broken = true;
                set_err(m, "APPEND: the server answered OK without asking for the message");
                errno = EPROTO;
                res = -1;
            }
        } else if (r.kind == IMAP_UNTAGGED && r.status == IMAP_BYE) {
            res = bye_fail(m, "APPEND", &r);
        }
        imap_resp_free(&r);
        mbuf_free(&b);
        if (res <= 0) {
            if (res < 0)
                return -1;
            break;
        }
    }

    if (send_all(m, msg, len, "APPEND") != 0 || send_all(m, "\r\n", 2, "APPEND") != 0)
        return -1;
    imap_resp_t fin;
    if (finish(m, "APPEND", tag, NULL, NULL, &fin) != 0)
        return -1;
    if (uid != NULL && strcmp(fin.code, "APPENDUID") == 0 && fin.has_code_num2)
        *uid = fin.code_num2;
    imap_resp_free(&fin);
    return 0;
}

int imap_noop(imap_t *m)
{
    return run(m, "NOOP", "NOOP", NULL, NULL);
}
