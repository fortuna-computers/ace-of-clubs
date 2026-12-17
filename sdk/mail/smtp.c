// SMTP client: see smtp.h.
#include "smtp.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "b64.h"

#define REPLY_MAX 1024      // longest reply line we accept (RFC 5321: 512)
#define CAPS_MAX 1024

typedef struct {
    mconn_t c;
    char caps[CAPS_MAX];    // the EHLO lines after the code, upper case, one per line
    char last[200];         // the last reply line, without CRLF
    char *err;
    size_t errlen;
} smtp_t;

static void set_err(smtp_t *m, const char *fmt, const char *a, const char *b)
{
    if (m->err != NULL && m->errlen > 0)
        snprintf(m->err, m->errlen, fmt, a, b);
}

static void trim_crlf(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = '\0';
}

// Reads one reply (all its continuation lines). Returns the code, or -1 with
// errno (the I/O error, or EPROTO for a line that is not a reply). When keep_caps
// is set the text of every line goes to m->caps.
static int read_reply(smtp_t *m, const char *step, bool keep_caps)
{
    if (keep_caps)
        m->caps[0] = '\0';
    for (;;) {
        mbuf_t b = { 0 };
        if (mconn_getline(&m->c, &b, REPLY_MAX) != 0) {
            int e = errno;
            if (e == EIO)
                set_err(m, "%s: the server closed the connection%s", step, "");
            else if (e == EMSGSIZE) {
                set_err(m, "%s: reply line too long%s", step, "");
                e = EPROTO;
            } else
                set_err(m, "%s: %s", step, strerror(e));
            mbuf_free(&b);
            errno = e;
            return -1;
        }
        trim_crlf(b.p);
        snprintf(m->last, sizeof m->last, "%s", b.p);
        bool ok = b.len >= 3 && isdigit((unsigned char)b.p[0]) && isdigit((unsigned char)b.p[1])
                  && isdigit((unsigned char)b.p[2]) && (b.p[3] == ' ' || b.p[3] == '-' || b.p[3] == '\0');
        if (!ok) {
            set_err(m, "%s: not an SMTP reply: %.100s", step, m->last);
            mbuf_free(&b);
            errno = EPROTO;
            return -1;
        }
        int code = (b.p[0] - '0') * 100 + (b.p[1] - '0') * 10 + (b.p[2] - '0');
        if (keep_caps && b.p[3] != '\0') {
            size_t used = strlen(m->caps);
            const char *t = b.p + 4;
            for (size_t i = 0; t[i] != '\0' && used + 2 < sizeof m->caps; i++)
                m->caps[used++] = (char)toupper((unsigned char)t[i]);
            if (used + 2 < sizeof m->caps)
                m->caps[used++] = '\n';
            m->caps[used] = '\0';
        }
        bool more = b.p[3] == '-';
        mbuf_free(&b);
        if (!more)
            return code;
    }
}

static int send_line(smtp_t *m, const char *step, const char *line)
{
    size_t n = strlen(line);
    if (mconn_send(&m->c, line, n) != 0 || mconn_send(&m->c, "\r\n", 2) != 0) {
        int e = errno;
        set_err(m, "%s: send failed: %s", step, strerror(e));
        errno = e;
        return -1;
    }
    return 0;
}

// Sends a command and expects a reply code in the class `want` (2 or 3). On a
// refusal the error is "step: reply line" and errno EPROTO (EACCES for 535 and 534).
static int command(smtp_t *m, const char *step, const char *line, int want)
{
    if (send_line(m, step, line) != 0)
        return -1;
    int code = read_reply(m, step, false);
    if (code < 0)
        return -1;
    if (code / 100 != want) {
        set_err(m, "%s: %s", step, m->last);
        errno = (code == 535 || code == 534) ? EACCES : EPROTO;
        return -1;
    }
    return 0;
}

static int ehlo(smtp_t *m)
{
    if (send_line(m, "EHLO", "EHLO ace") != 0)
        return -1;
    int code = read_reply(m, "EHLO", true);
    if (code < 0)
        return -1;
    if (code / 100 != 2) {
        set_err(m, "EHLO: %s%s", m->last, "");
        errno = EPROTO;
        return -1;
    }
    return 0;
}

// True if EHLO listed the keyword (a whole line, or the start of one: "AUTH PLAIN LOGIN").
static bool has_cap(const smtp_t *m, const char *kw)
{
    size_t n = strlen(kw);
    for (const char *l = m->caps; *l != '\0';) {
        if (strncmp(l, kw, n) == 0 && (l[n] == '\n' || l[n] == ' ' || l[n] == '\0'))
            return true;
        const char *e = strchr(l, '\n');
        l = e != NULL ? e + 1 : l + strlen(l);
    }
    return false;
}

// True if the AUTH line lists the mechanism.
static bool has_auth(const smtp_t *m, const char *mech)
{
    size_t n = strlen(mech);
    for (const char *l = m->caps; *l != '\0';) {
        const char *e = strchr(l, '\n');
        size_t ll = e != NULL ? (size_t)(e - l) : strlen(l);
        if (ll > 5 && strncmp(l, "AUTH", 4) == 0 && (l[4] == ' ' || l[4] == '=')) {
            for (const char *w = l + 5; w < l + ll;) {
                const char *sp = w;
                while (sp < l + ll && *sp != ' ')
                    sp++;
                if ((size_t)(sp - w) == n && strncmp(w, mech, n) == 0)
                    return true;
                w = sp + 1;
            }
        }
        l += ll + (e != NULL ? 1 : 0);
    }
    return false;
}

static int b64_line(smtp_t *m, const char *step, const char *prefix, const uint8_t *data, size_t n, int want)
{
    char *line = malloc(strlen(prefix) + B64_LEN(n) + 1);
    if (line == NULL) {
        set_err(m, "%s: out of memory%s", step, "");
        errno = ENOMEM;
        return -1;
    }
    strcpy(line, prefix);
    b64_encode(data, n, line + strlen(prefix));
    int rc = command(m, step, line, want);
    memset(line, 0, strlen(line));
    free(line);
    return rc;
}

static int authenticate(smtp_t *m, const mail_server_t *s)
{
    const char *user = s->user != NULL ? s->user : "";
    const char *pass = s->pass != NULL ? s->pass : "";
    size_t ul = strlen(user), pl = strlen(pass);
    uint8_t *cred = malloc(ul + pl + 2);
    if (cred == NULL) {
        set_err(m, "AUTH: out of memory%s", "", "");
        errno = ENOMEM;
        return -1;
    }
    int rc;
    if (has_auth(m, "PLAIN") || !has_auth(m, "LOGIN")) {
        cred[0] = 0;
        memcpy(cred + 1, user, ul);
        cred[1 + ul] = 0;
        memcpy(cred + 2 + ul, pass, pl);
        rc = b64_line(m, "AUTH PLAIN", "AUTH PLAIN ", cred, ul + pl + 2, 2);
    } else {
        rc = command(m, "AUTH LOGIN", "AUTH LOGIN", 3);
        if (rc == 0)
            rc = b64_line(m, "AUTH LOGIN user", "", (const uint8_t *)user, ul, 3);
        if (rc == 0)
            rc = b64_line(m, "AUTH LOGIN password", "", (const uint8_t *)pass, pl, 2);
    }
    memset(cred, 0, ul + pl + 2);
    free(cred);
    if (rc != 0 && errno == EACCES) {
        char first[200];
        snprintf(first, sizeof first, "%s", m->err != NULL ? m->err : m->last);
        set_err(m, "%s (check the App Password)", first, "");
        errno = EACCES;
    }
    return rc;
}

// An address that is safe to put between <>: no controls, spaces or brackets.
static bool addr_ok(const char *a)
{
    if (a == NULL || a[0] == '\0' || strlen(a) > 254)
        return false;
    for (; *a != '\0'; a++) {
        unsigned char ch = (unsigned char)*a;
        if (ch <= ' ' || ch == 0x7f || ch == '<' || ch == '>')
            return false;
    }
    return true;
}

// Sends the message body of DATA: CRLF line ends, dot-stuffing, a closing CRLF.CRLF.
static int send_data(smtp_t *m, const char *msg, size_t len)
{
    char out[1024];
    size_t o = 0;
    bool bol = true;            // at the start of a line
    char prev = 0;
    for (size_t i = 0; i < len; i++) {
        char ch = msg[i];
        if (o + 4 > sizeof out) {
            if (mconn_send(&m->c, out, o) != 0)
                goto io;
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
        if (mconn_send(&m->c, out, o) != 0)
            goto io;
        o = 0;
    }
    if (!bol) {                 // no final line break: add one
        out[o++] = '\r';
        out[o++] = '\n';
    }
    memcpy(out + o, ".\r\n", 3);
    o += 3;
    if (mconn_send(&m->c, out, o) != 0)
        goto io;
    return 0;
io: {
        int e = errno;
        set_err(m, "DATA: send failed: %s", strerror(e), "");
        errno = e;
        return -1;
    }
}

static int session(smtp_t *m, const mail_server_t *s, const char *from, const char *const *rcpt,
                   size_t nrcpt, const char *msg, size_t len)
{
    int code = read_reply(m, "greeting", false);
    if (code < 0)
        return -1;
    if (code != 220) {
        set_err(m, "%s: not an SMTP server, or it refused us: %.100s", s->host, m->last);
        errno = EPROTO;
        return -1;
    }
    if (ehlo(m) != 0)
        return -1;
    if (!mconn_implicit_tls(s)) {
        if (!has_cap(m, "STARTTLS")) {
            set_err(m, "%s does not offer STARTTLS: refusing to log in over a plain connection%s", s->host, "");
            errno = EPROTO;
            return -1;
        }
        if (command(m, "STARTTLS", "STARTTLS", 2) != 0)
            return -1;
        if (mconn_starttls(&m->c, s, m->err, m->errlen) != 0)
            return -1;
        if (ehlo(m) != 0)
            return -1;
    }
    if (s->user != NULL && s->user[0] != '\0' && authenticate(m, s) != 0)
        return -1;

    char line[300];
    snprintf(line, sizeof line, "MAIL FROM:<%s>", from);
    if (command(m, line, line, 2) != 0)
        return -1;
    for (size_t i = 0; i < nrcpt; i++) {
        char step[300];
        snprintf(step, sizeof step, "RCPT TO <%s>", rcpt[i]);
        snprintf(line, sizeof line, "RCPT TO:<%s>", rcpt[i]);
        if (command(m, step, line, 2) != 0)
            return -1;
    }
    if (command(m, "DATA", "DATA", 3) != 0)
        return -1;
    if (send_data(m, msg, len) != 0)
        return -1;
    code = read_reply(m, "message", false);
    if (code < 0)
        return -1;
    if (code / 100 != 2) {
        set_err(m, "message: %s%s", m->last, "");
        errno = EPROTO;
        return -1;
    }
    return 0;
}

int smtp_send(const mail_server_t *s, const char *from, const char *const *rcpt, size_t nrcpt,
              const char *msg, size_t len, char *err, size_t errlen)
{
    if (err != NULL && errlen > 0)
        err[0] = '\0';
    smtp_t *m = calloc(1, sizeof *m);
    if (m == NULL) {
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "out of memory");
        errno = ENOMEM;
        return -1;
    }
    m->err = err;
    m->errlen = errlen;
    m->c.fd = -1;
    int e = 0;
    if (!addr_ok(from) || nrcpt == 0) {
        set_err(m, nrcpt == 0 ? "no recipient%s" : "bad sender address%s", "", "");
        e = EINVAL;
        goto done;
    }
    for (size_t i = 0; i < nrcpt; i++) {
        if (!addr_ok(rcpt[i])) {
            if (err != NULL && errlen > 0)
                snprintf(err, errlen, "bad recipient address \"%.100s\"", rcpt[i] != NULL ? rcpt[i] : "");
            e = EINVAL;
            goto done;
        }
    }
    if (mconn_open(&m->c, s, err, errlen) != 0) {
        e = errno;
        goto done;
    }
    if (session(m, s, from, rcpt, nrcpt, msg, len) != 0)
        e = errno;
    if (e == 0 || e == EACCES || e == EPROTO) {
        // polite goodbye; the answer does not matter, and must not overwrite the error
        m->err = NULL;
        m->c.timeout_ms = 1000;
        if (send_line(m, "QUIT", "QUIT") == 0)
            read_reply(m, "QUIT", false);
        if (err != NULL && e == 0)
            err[0] = '\0';
    }
done:
    mconn_close(&m->c);
    memset(m, 0, sizeof *m);
    free(m);
    errno = e;
    return e == 0 ? 0 : -1;
}
