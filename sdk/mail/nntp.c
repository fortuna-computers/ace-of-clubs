// NNTP client: see nntp.h.
#include "nntp.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REPLY_MAX 2048      // longest status line we keep (RFC 3977: 512)
#define OVER_MAX  8192      // longest overview or LIST line we accept

static void set_why(char *why, size_t whylen, const char *fmt, const char *a, const char *b)
{
    if (why != NULL && whylen > 0)
        snprintf(why, whylen, fmt, a, b);
}

static void clear_why(char *why, size_t whylen)
{
    if (why != NULL && whylen > 0)
        why[0] = '\0';
}

static void trim_crlf(char *s, size_t *len)
{
    size_t n = len != NULL ? *len : strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = '\0';
    if (len != NULL)
        *len = n;
}

static void buf_reset(mbuf_t *b)
{
    b->len = 0;
    if (b->p != NULL)
        b->p[0] = '\0';
}

// Reads one line into b (emptied first, CRLF kept). A line over max is read to
// its end and dropped: *toolong is set and b holds only its tail. max must be
// at least the connection's read-ahead, so a fresh buffer always makes progress.
static int get_line(nntp_t *n, mbuf_t *b, size_t max, bool *toolong)
{
    buf_reset(b);
    *toolong = false;
    for (;;) {
        if (mconn_getline(&n->c, b, max) == 0)
            return 0;
        if (errno != EMSGSIZE)
            return -1;
        *toolong = true;
        buf_reset(b);
    }
}

// Reports an I/O error of step in why, keeping errno.
static int io_error(const char *step, char *why, size_t whylen)
{
    int e = errno;
    if (e == EIO)
        set_why(why, whylen, "%s: the server closed the connection%s", step, "");
    else
        set_why(why, whylen, "%s: %s", step, strerror(e));
    errno = e;
    return -1;
}

// Reads a status line into n->line (without CRLF). Returns the code, or -1
// with errno (EIO for a line that is not a reply).
static int read_reply(nntp_t *n, const char *step, char *why, size_t whylen)
{
    bool toolong;
    if (get_line(n, &n->line, REPLY_MAX, &toolong) != 0)
        return io_error(step, why, whylen);
    trim_crlf(n->line.p, &n->line.len);
    const char *p = n->line.p;
    if (toolong || n->line.len < 3 || !isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1])
        || !isdigit((unsigned char)p[2]) || (p[3] != ' ' && p[3] != '\0')) {
        set_why(why, whylen, "%s: not an NNTP reply: %.100s", step, toolong ? "(too long)" : p);
        errno = EIO;
        return -1;
    }
    return (p[0] - '0') * 100 + (p[1] - '0') * 10 + (p[2] - '0');
}

// The errno for a refusal code.
static int code_errno(int code)
{
    switch (code) {
    case 411: case 423: case 430:
        return ENOENT;
    case 480: case 481: case 482: case 502:
        return EACCES;
    case 440:
        return EPERM;
    default:
        return EIO;
    }
}

// Fails step with the server's reply line (in n->line) and the code's errno.
static int refused(nntp_t *n, int code, const char *step, char *why, size_t whylen)
{
    set_why(why, whylen, "%s: %.200s", step, n->line.p);
    errno = code_errno(code);
    return -1;
}

static int send_line(nntp_t *n, const char *step, const char *line, char *why, size_t whylen)
{
    if (mconn_send(&n->c, line, strlen(line)) != 0 || mconn_send(&n->c, "\r\n", 2) != 0)
        return io_error(step, why, whylen);
    return 0;
}

// Sends a command; returns the reply code, or -1.
static int command(nntp_t *n, const char *step, const char *line, char *why, size_t whylen)
{
    if (send_line(n, step, line, why, whylen) != 0)
        return -1;
    return read_reply(n, step, why, whylen);
}

// True if s can go in a command as one argument: no space, control or DEL.
static bool arg_ok(const char *s)
{
    if (s == NULL || s[0] == '\0' || strlen(s) > 400)
        return false;
    for (; *s != '\0'; s++)
        if ((unsigned char)*s <= ' ' || *s == 0x7f)
            return false;
    return true;
}

// True if s may end a command line: no CR, LF or NUL inside (spaces allowed).
static bool text_ok(const char *s)
{
    return s != NULL && strlen(s) <= 400 && strpbrk(s, "\r\n") == NULL;
}

// Reads one line of a multi-line reply into b, with the dot-stuffing undone.
// 1 at the closing ".", 0 for a line, -1 on an I/O error.
static int block_line(nntp_t *n, mbuf_t *b, size_t max, bool *toolong)
{
    if (get_line(n, b, max, toolong) != 0)
        return -1;
    if (*toolong || b->len == 0 || b->p[0] != '.')
        return 0;
    if (strcmp(b->p, ".\r\n") == 0 || strcmp(b->p, ".\n") == 0 || strcmp(b->p, ".") == 0)
        return 1;
    memmove(b->p, b->p + 1, b->len);        // the NUL comes along
    b->len--;
    return 0;
}

static int greeting(nntp_t *n, const mail_server_t *s, char *why, size_t whylen)
{
    int code = read_reply(n, "greeting", why, whylen);
    if (code < 0)
        return -1;
    if (code != 200 && code != 201) {
        char step[200];
        snprintf(step, sizeof step, "%s: greeting", s->host);
        return refused(n, code, step, why, whylen);
    }
    n->can_post = code == 200;

    code = command(n, "MODE READER", "MODE READER", why, whylen);
    if (code < 0)
        return -1;
    if (code == 200 || code == 201)
        n->can_post = code == 200;
    // anything else (500: no such command): the greeting's answer stands

    if (s->user == NULL || s->user[0] == '\0')
        return 0;
    const char *pass = s->pass != NULL ? s->pass : "";
    if (!text_ok(s->user) || !text_ok(pass)) {
        set_why(why, whylen, "AUTHINFO: the user name or password has a line break%s%s", "", "");
        errno = EINVAL;
        return -1;
    }
    char line[440];
    snprintf(line, sizeof line, "AUTHINFO USER %s", s->user);
    code = command(n, "AUTHINFO USER", line, why, whylen);
    if (code < 0)
        return -1;
    if (code == 381) {
        snprintf(line, sizeof line, "AUTHINFO PASS %s", pass);
        code = command(n, "AUTHINFO PASS", line, why, whylen);
        memset(line, 0, sizeof line);
        if (code < 0)
            return -1;
        if (code != 281)
            return refused(n, code, "AUTHINFO PASS", why, whylen);
    } else if (code != 281) {               // 281 here: accepted without a password
        return refused(n, code, "AUTHINFO USER", why, whylen);
    }
    return 0;
}

int nntp_open(nntp_t *n, const mail_server_t *s, char *why, size_t whylen)
{
    memset(n, 0, sizeof *n);
    n->c.fd = -1;
    clear_why(why, whylen);
    if (mconn_open(&n->c, s, why, whylen) != 0)
        return -1;
    if (greeting(n, s, why, whylen) != 0) {
        int e = errno;
        mconn_close(&n->c);
        mbuf_free(&n->line);
        n->c.fd = -1;
        errno = e;
        return -1;
    }
    return 0;
}

int nntp_group(nntp_t *n, const char *group, nntp_group_t *out, char *why, size_t whylen)
{
    clear_why(why, whylen);
    if (!arg_ok(group)) {
        set_why(why, whylen, "GROUP: bad group name \"%.100s\"%s", group != NULL ? group : "", "");
        errno = EINVAL;
        return -1;
    }
    char line[420], step[420];
    snprintf(line, sizeof line, "GROUP %s", group);
    snprintf(step, sizeof step, "GROUP %s", group);
    int code = command(n, step, line, why, whylen);
    if (code < 0)
        return -1;
    if (code != 211)
        return refused(n, code, step, why, whylen);
    nntp_group_t g;
    if (sscanf(n->line.p + 3, "%ld %ld %ld", &g.count, &g.low, &g.high) != 3) {
        set_why(why, whylen, "%s: bad reply: %.200s", step, n->line.p);
        errno = EIO;
        return -1;
    }
    if (out != NULL)
        *out = g;
    return 0;
}

// Points *out at the next tab-separated field of *p and cuts it there.
static char *next_field(char **p)
{
    char *start = *p;
    if (start == NULL)
        return NULL;
    char *tab = strchr(start, '\t');
    if (tab != NULL) {
        *tab = '\0';
        *p = tab + 1;
    } else {
        *p = NULL;
    }
    return start;
}

int nntp_over_parse(char *line, nntp_over_t *out)
{
    trim_crlf(line, NULL);
    char *f[8];
    char *p = line;
    for (int i = 0; i < 8; i++) {
        f[i] = next_field(&p);
        if (f[i] == NULL) {
            errno = EINVAL;
            return -1;
        }
    }
    char *end;
    errno = 0;
    long num = strtol(f[0], &end, 10);
    if (end == f[0] || *end != '\0' || errno != 0 || num < 0) {
        errno = EINVAL;
        return -1;
    }
    out->num = num;
    out->subject = f[1];
    out->from = f[2];
    out->date = f[3];
    out->msgid = f[4];
    out->refs = f[5];
    out->bytes = strtol(f[6], NULL, 10);
    out->lines = strtol(f[7], NULL, 10);
    return 0;
}

int nntp_over(nntp_t *n, long lo, long hi, nntp_over_cb cb, void *arg, char *why, size_t whylen)
{
    clear_why(why, whylen);
    char line[64], step[64];
    snprintf(line, sizeof line, "OVER %ld-%ld", lo, hi);
    snprintf(step, sizeof step, "%s", line);
    int code = command(n, step, line, why, whylen);
    if (code == 500) {                      // an older server: the RFC 2980 name
        snprintf(line, sizeof line, "XOVER %ld-%ld", lo, hi);
        snprintf(step, sizeof step, "%s", line);
        code = command(n, step, line, why, whylen);
    }
    if (code < 0)
        return -1;
    if (code == 423 || code == 420)         // nothing in that range
        return 0;
    if (code != 224)
        return refused(n, code, step, why, whylen);

    mbuf_t b = { 0 };
    bool stopped = false, toolong_seen = false;
    int rc = 0;
    for (;;) {
        bool toolong;
        int r = block_line(n, &b, OVER_MAX, &toolong);
        if (r < 0) {
            rc = io_error(step, why, whylen);
            break;
        }
        if (r == 1)
            break;
        if (toolong) {
            toolong_seen = true;
            continue;
        }
        nntp_over_t o;
        if (stopped || nntp_over_parse(b.p, &o) != 0)
            continue;                       // a bad line must not lose the page
        if (cb != NULL && cb(&o, arg) != 0)
            stopped = true;
    }
    mbuf_free(&b);
    if (rc == 0 && toolong_seen) {
        set_why(why, whylen, "%s: an overview line is over 8 KB%s", step, "");
        errno = EMSGSIZE;
        return -1;
    }
    return rc;
}

int nntp_list_active(nntp_t *n, const char *wildmat, size_t max, nntp_list_cb cb, void *arg,
                     char *why, size_t whylen)
{
    clear_why(why, whylen);
    char line[420];
    if (wildmat == NULL || wildmat[0] == '\0') {
        snprintf(line, sizeof line, "LIST ACTIVE");
    } else if (arg_ok(wildmat)) {
        snprintf(line, sizeof line, "LIST ACTIVE %s", wildmat);
    } else {
        set_why(why, whylen, "LIST ACTIVE: bad pattern \"%.100s\"%s", wildmat, "");
        errno = EINVAL;
        return -1;
    }
    int code = command(n, line, line, why, whylen);
    if (code < 0)
        return -1;
    if (code != 215)
        return refused(n, code, line, why, whylen);

    mbuf_t b = { 0 };
    size_t seen = 0;
    int rc = 0;
    for (;;) {
        bool toolong;
        int r = block_line(n, &b, OVER_MAX, &toolong);
        if (r < 0) {
            rc = io_error(line, why, whylen);
            break;
        }
        if (r == 1)
            break;
        if (toolong || (max != 0 && seen >= max))
            continue;
        trim_crlf(b.p, &b.len);
        char name[400], status[8];
        long high, low;
        if (sscanf(b.p, "%399s %ld %ld %7s", name, &high, &low, status) != 4)
            continue;
        seen++;
        if (cb != NULL && cb(name, low, high, status[0], arg) != 0)
            max = seen;                     // stop: drop the rest
    }
    mbuf_free(&b);
    return rc;
}

int nntp_article(nntp_t *n, long num, mbuf_t *out, size_t max, char *why, size_t whylen)
{
    clear_why(why, whylen);
    buf_reset(out);
    char line[64];
    snprintf(line, sizeof line, "ARTICLE %ld", num);
    int code = command(n, line, line, why, whylen);
    if (code < 0)
        return -1;
    if (code != 220)
        return refused(n, code, line, why, whylen);

    mbuf_t b = { 0 };
    size_t line_max = max < OVER_MAX ? OVER_MAX : max;
    bool over = false;
    int rc = 0;
    for (;;) {
        bool toolong;
        int r = block_line(n, &b, line_max, &toolong);
        if (r < 0) {
            rc = io_error(line, why, whylen);
            break;
        }
        if (r == 1)
            break;
        if (over)
            continue;
        if (toolong || out->len + b.len > max) {
            over = true;
            continue;
        }
        if (mbuf_append(out, b.p, b.len) != 0) {
            rc = io_error(line, why, whylen);       // ENOMEM: the reply is left unread
            break;
        }
    }
    mbuf_free(&b);
    if (rc == 0 && over) {
        char lim[32];
        snprintf(lim, sizeof lim, "%zu", max);
        set_why(why, whylen, "%s: the article is over %s bytes", line, lim);
        errno = EMSGSIZE;
        rc = -1;
    }
    if (rc != 0)
        buf_reset(out);
    return rc;
}

// Sends the article: CRLF line ends, dot-stuffing, a final CRLF and the ".".
static int send_article(nntp_t *n, const char *msg, size_t len, char *why, size_t whylen)
{
    char out[1024];
    size_t o = 0;
    bool bol = true;            // at the start of a line
    char prev = 0;
    for (size_t i = 0; i < len; i++) {
        char ch = msg[i];
        if (o + 4 > sizeof out) {
            if (mconn_send(&n->c, out, o) != 0)
                return io_error("POST", why, whylen);
            o = 0;
        }
        if (ch == '\n') {
            if (prev != '\r')
                out[o++] = '\r';
            out[o++] = '\n';
            bol = true;
        } else {
            if (bol && ch == '.')
                out[o++] = '.';
            out[o++] = ch;
            bol = false;
        }
        prev = ch;
    }
    if (o + 5 > sizeof out) {
        if (mconn_send(&n->c, out, o) != 0)
            return io_error("POST", why, whylen);
        o = 0;
    }
    if (!bol) {
        out[o++] = '\r';
        out[o++] = '\n';
    }
    memcpy(out + o, ".\r\n", 3);
    o += 3;
    if (mconn_send(&n->c, out, o) != 0)
        return io_error("POST", why, whylen);
    return 0;
}

int nntp_post(nntp_t *n, const char *article, size_t len, char *why, size_t whylen)
{
    clear_why(why, whylen);
    if (!n->can_post) {
        set_why(why, whylen, "POST: the server does not allow posting%s%s", "", "");
        errno = EPERM;
        return -1;
    }
    int code = command(n, "POST", "POST", why, whylen);
    if (code < 0)
        return -1;
    if (code != 340)
        return refused(n, code, "POST", why, whylen);
    if (send_article(n, article, len, why, whylen) != 0)
        return -1;
    code = read_reply(n, "POST", why, whylen);
    if (code < 0)
        return -1;
    if (code != 240)
        return refused(n, code, "POST", why, whylen);
    return 0;
}

void nntp_close(nntp_t *n)
{
    if (n->c.fd >= 0) {
        n->c.timeout_ms = 1000;             // a polite goodbye; the answer does not matter
        if (send_line(n, "QUIT", "QUIT", NULL, 0) == 0)
            read_reply(n, "QUIT", NULL, 0);
        mconn_close(&n->c);
    }
    mbuf_free(&n->line);
}
