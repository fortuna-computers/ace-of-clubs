// FTP client session (see ftp.h). One control connection; a data connection per transfer,
// always passive. After a failure that leaves the control connection in an unknown state
// (reset, timeout, cancel, bad reply) the session is dead: its sockets are closed and every
// later call fails with ENOTCONN.
#include "ftp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "net_util.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#define LIST_MAX_BYTES (8 * 1024 * 1024)   // a listing bigger than this fails with EFBIG
#define CHUNK 4096

struct ftp {
    int ctl;                       // control socket, -1 once the session is dead
    int cancel_fd;
    int timeout_ms;
    int idle_ms;
    struct sockaddr_storage peer;  // the control connection's peer: data connections go there
    socklen_t peer_len;
    char host[256];
    char err[256];
    FILE *trace;
    unsigned feat;
    bool epsv_ok;                  // false once EPSV was refused: PASV for the rest
    ftp_reply rep;
    char rbuf[512];                // control bytes read past the end of a reply
    size_t rpos, rlen;
};

// --- errors

static void kill_session(ftp_t *f)
{
    if (f->ctl >= 0) {
        close(f->ctl);
        f->ctl = -1;
    }
}

// Records the failure; errno is e on return. Errors that leave the control connection in
// an unknown state end the session.
static int fail(ftp_t *f, int e, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(f->err, sizeof f->err, fmt, ap);
    va_end(ap);
    if (e == ECONNRESET || e == ETIMEDOUT || e == ECANCELED || e == EPROTO)
        kill_session(f);
    errno = e;
    return -1;
}

// The last reply was not what the call needed: errno from its code, err from its text.
static int fail_reply(ftp_t *f)
{
    int c = f->rep.code, e;
    if (c == 530 || c == 532) e = EACCES;
    else if (c == 550) e = ENOENT;
    else if (c == 552 || c == 452) e = ENOSPC;
    else if (c == 553) e = EINVAL;
    else if (c == 421) e = ECONNRESET;
    else e = EIO;
    char text[200];
    snprintf(text, sizeof text, "%.190s", f->rep.text);
    for (char *p = text; *p; p++)
        if (*p == '\n') *p = ' ';
    return fail(f, e, "%d %s", c, text);
}

static int not_connected(ftp_t *f)
{
    snprintf(f->err, sizeof f->err, "not connected");
    errno = ENOTCONN;
    return -1;
}

// --- control connection

// Waits until fd has the events, or the cancel fd is readable. ms < 0: no limit.
// 0, or -1 with errno ETIMEDOUT / ECANCELED.
static int wait_fd(ftp_t *f, int fd, short events, int ms)
{
    struct pollfd p[2] = { { .fd = fd, .events = events }, { .fd = f->cancel_fd, .events = POLLIN } };
    uint32_t t0 = net_now_ms();
    for (;;) {
        int left = -1;
        if (ms >= 0) {
            int elapsed = (int)(int32_t)(net_now_ms() - t0);
            left = ms - elapsed;
            if (left < 0) left = 0;
        }
        int r = poll(p, 2, left);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return -1;
        if (p[1].revents & POLLIN) { errno = ECANCELED; return -1; }
        if (r == 0) { errno = ETIMEDOUT; return -1; }
        return 0;
    }
}

static int send_all(ftp_t *f, int fd, const char *buf, size_t n, int ms)
{
    while (n > 0) {
        if (wait_fd(f, fd, POLLOUT, ms) != 0) return -1;
        ssize_t w = send(fd, buf, n, MSG_NOSIGNAL);
        if (w < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (w < 0) return -1;
        buf += w;
        n -= (size_t)w;
    }
    return 0;
}

static void trace_reply(ftp_t *f)
{
    if (!f->trace) return;
    const char *t = f->rep.text;
    for (;;) {
        const char *nl = strchr(t, '\n');
        fprintf(f->trace, "< %d%c%.*s\n", f->rep.code, nl ? '-' : ' ', nl ? (int)(nl - t) : (int)strlen(t), t);
        if (!nl) break;
        t = nl + 1;
    }
    fflush(f->trace);
}

// Reads one whole reply into f->rep: its code, or -1 (errno and err set).
static int reply(ftp_t *f)
{
    if (f->ctl < 0) return not_connected(f);
    ftp_reply_init(&f->rep);
    for (;;) {
        if (f->rpos == f->rlen) {
            if (wait_fd(f, f->ctl, POLLIN, f->timeout_ms) != 0) {
                int e = errno;
                return e == ECANCELED ? fail(f, e, "cancelled") : fail(f, e, "%s: no reply from the server", f->host);
            }
            ssize_t n = recv(f->ctl, f->rbuf, sizeof f->rbuf, 0);
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (n <= 0) return fail(f, ECONNRESET, "%s: connection closed by the server", f->host);
            f->rpos = 0;
            f->rlen = (size_t)n;
        }
        bool done;
        int used = ftp_reply_feed(&f->rep, f->rbuf + f->rpos, f->rlen - f->rpos, &done);
        if (used < 0) return fail(f, EPROTO, "%s: bad reply from the server", f->host);
        f->rpos += (size_t)used;
        if (done) {
            trace_reply(f);
            return f->rep.code;
        }
    }
}

// Sends "CMD args" and reads the reply: its code, or -1. Arguments with CR or LF are
// refused before anything is sent.
static int cmd(ftp_t *f, const char *verb, const char *arg)
{
    if (f->ctl < 0) return not_connected(f);
    if (arg && strpbrk(arg, "\r\n")) {
        snprintf(f->err, sizeof f->err, "%s: a name with a line break", verb);
        errno = EINVAL;
        return -1;
    }
    char line[1100];
    int n = snprintf(line, sizeof line, arg ? "%s %s\r\n" : "%s\r\n", verb, arg);
    if (n >= (int)sizeof line) {
        snprintf(f->err, sizeof f->err, "%s: name too long", verb);
        errno = ENAMETOOLONG;
        return -1;
    }
    if (f->trace) {
        if (arg) fprintf(f->trace, "> %s %s\n", verb, strcmp(verb, "PASS") == 0 ? "****" : arg);
        else fprintf(f->trace, "> %s\n", verb);
        fflush(f->trace);
    }
    if (send_all(f, f->ctl, line, (size_t)n, f->timeout_ms) != 0) {
        int e = errno == EPIPE ? ECONNRESET : errno;
        return e == ECANCELED ? fail(f, e, "cancelled") : fail(f, e, "%s: send failed: %s", f->host, strerror(e));
    }
    return reply(f);
}

// A command that must answer one of the codes (a 1xx first is skipped): 0, or -1.
static int cmd_ok(ftp_t *f, const char *verb, const char *arg, int want)
{
    int c = cmd(f, verb, arg);
    if (c < 0) return -1;
    if (c != want) return fail_reply(f);
    return 0;
}

// --- open / close

void ftp_set_cancel_fd(ftp_t *f, int cancel_fd) { f->cancel_fd = cancel_fd; }
void ftp_set_trace(ftp_t *f, FILE *out) { f->trace = out; }
void ftp_set_data_idle_ms(ftp_t *f, int ms) { f->idle_ms = ms > 0 ? ms : FTP_DATA_IDLE_MS; }
const char *ftp_error(const ftp_t *f) { return f->err; }

static int connect_host(ftp_t *f, const char *host, int port)
{
    char service[12];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints, *list;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;
    int g = getaddrinfo(host, service, &hints, &list);
    if (g != 0) return fail(f, EHOSTUNREACH, "%s: %s", host, gai_strerror(g));
    int fd = -1, e = 0;
    for (const struct addrinfo *ai = list; ai; ai = ai->ai_next) {
        fd = net_connect_to(ai, f->timeout_ms, f->cancel_fd);
        if (fd >= 0) {
            memcpy(&f->peer, ai->ai_addr, ai->ai_addrlen);
            f->peer_len = ai->ai_addrlen;
            break;
        }
        e = errno;
        if (e == ECANCELED) break;
    }
    freeaddrinfo(list);
    if (fd < 0)
        return fail(f, e, e == ECANCELED ? "cancelled" : "%s: connect failed: %s", host, strerror(e));
    f->ctl = fd;
    return 0;
}

static int login(ftp_t *f, const char *user, const char *pass)
{
    bool anon = !user || !user[0];
    int c = cmd(f, "USER", anon ? "anonymous" : user);
    if (c < 0) return -1;
    if (c == 331 || c == 332) {
        if (c == 332) return fail_reply(f);
        const char *pw = pass ? pass : (anon ? "anonymous@" : "");
        if (anon && (!pass || !pass[0])) pw = "anonymous@";
        c = cmd(f, "PASS", pw);
        if (c < 0) return -1;
    }
    if (c != 230 && c != 202) return fail_reply(f);
    return 0;
}

ftp_t *ftp_open(const char *host, int port, const char *user, const char *pass,
                int timeout_ms, int cancel_fd, char *err, size_t err_size)
{
    ftp_t *f = calloc(1, sizeof *f);
    if (!f) {
        if (err && err_size) snprintf(err, err_size, "%s: out of memory", host);
        errno = ENOMEM;
        return NULL;
    }
    f->ctl = -1;
    f->cancel_fd = cancel_fd;
    f->timeout_ms = timeout_ms > 0 ? timeout_ms : FTP_TIMEOUT_MS;
    f->idle_ms = FTP_DATA_IDLE_MS;
    f->epsv_ok = true;
    snprintf(f->host, sizeof f->host, "%s", host);

    bool ok = connect_host(f, host, port > 0 ? port : FTP_PORT) == 0;
    if (ok) {
        int c = reply(f);
        while (c == 120) c = reply(f);             // "ready in a while": the greeting follows
        if (c >= 0 && c != 220) fail_reply(f);
        ok = c == 220;
    }
    ok = ok && login(f, user, pass) == 0;
    if (ok) {
        int c = cmd(f, "FEAT", NULL);
        if (c < 0) ok = false;
        else if (c == 211) f->feat = ftp_parse_feat(f->rep.text);
        if (ok && (f->feat & FTP_FEAT_UTF8) && cmd(f, "OPTS", "UTF8 ON") < 0) ok = false;
        ok = ok && cmd_ok(f, "TYPE", "I", 200) == 0;
    }
    if (!ok) {
        int e = errno;
        if (err && err_size) snprintf(err, err_size, "%s", f->err);
        ftp_close(f);
        errno = e;
        return NULL;
    }
    return f;
}

void ftp_close(ftp_t *f)
{
    if (!f) return;
    if (f->ctl >= 0) {
        // QUIT is courtesy: neither the cancel fd nor a long wait may hold the close back.
        f->cancel_fd = -1;
        f->timeout_ms = 1000;
        FILE *t = f->trace;
        f->trace = NULL;
        (void)cmd(f, "QUIT", NULL);
        f->trace = t;
    }
    kill_session(f);
    free(f);
}

// --- data connections

// Opens the passive data connection (EPSV, then PASV): its fd, or -1.
static int data_open(ftp_t *f)
{
    int port = -1;
    if (f->epsv_ok) {
        int c = cmd(f, "EPSV", NULL);
        if (c < 0) return -1;
        if (c == 229) {
            port = ftp_parse_epsv(f->rep.text);
            if (port < 0) return fail(f, EPROTO, "%s: bad EPSV reply: %s", f->host, f->rep.text);
        } else if (c == 421) {
            return fail_reply(f);
        } else {
            f->epsv_ok = false;
        }
    }
    if (port < 0) {
        int c = cmd(f, "PASV", NULL);
        if (c < 0) return -1;
        if (c != 227) return fail_reply(f);
        port = ftp_parse_pasv(f->rep.text);
        if (port < 0) return fail(f, EPROTO, "%s: bad PASV reply: %s", f->host, f->rep.text);
    }
    struct sockaddr_storage dst = f->peer;
    if (dst.ss_family == AF_INET6) ((struct sockaddr_in6 *)&dst)->sin6_port = htons((uint16_t)port);
    else ((struct sockaddr_in *)&dst)->sin_port = htons((uint16_t)port);
    struct addrinfo ai;
    memset(&ai, 0, sizeof ai);
    ai.ai_family = dst.ss_family;
    ai.ai_socktype = SOCK_STREAM;
    ai.ai_addr = (struct sockaddr *)&dst;
    ai.ai_addrlen = f->peer_len;
    int fd = net_connect_to(&ai, f->timeout_ms, f->cancel_fd);
    if (fd < 0) {
        int e = errno;
        return fail(f, e, e == ECANCELED ? "cancelled" : "%s: data connection failed: %s", f->host, strerror(e));
    }
    return fd;
}

// Opens the data connection and sends the transfer command; returns the data fd once the
// server's 1xx mark is in, or -1.
static int xfer_begin(ftp_t *f, const char *verb, const char *arg)
{
    if (f->ctl < 0) return not_connected(f);
    if (arg && strpbrk(arg, "\r\n")) {
        snprintf(f->err, sizeof f->err, "%s: a name with a line break", verb);
        errno = EINVAL;
        return -1;
    }
    int d = data_open(f);
    if (d < 0) return -1;
    int c = cmd(f, verb, arg);
    if (c < 0 || c / 100 != 1) {
        if (c >= 0) fail_reply(f);
        int e = errno;
        close(d);
        errno = e;
        return -1;
    }
    return d;
}

// The data connection is closed: reads the transfer's final reply.
static int xfer_end(ftp_t *f)
{
    int c = reply(f);
    if (c < 0) return -1;
    if (c != 226 && c != 250) return fail_reply(f);
    return 0;
}

// Aborts a transfer for a local reason (e is the errno): the data connection is closed and
// the server's final reply swallowed, so the control connection stays in step.
static int xfer_abort(ftp_t *f, int d, int e, const char *what)
{
    close(d);
    if (e == ECANCELED || e == ETIMEDOUT) return fail(f, e, e == ECANCELED ? "cancelled" : "%s: %s", f->host, what);
    (void)reply(f);
    snprintf(f->err, sizeof f->err, "%s: %s", what, strerror(e));
    errno = e;
    return -1;
}

static int64_t parse_size_reply(const char *text)
{
    char *end;
    long long v = strtoll(text, &end, 10);
    return end == text || v < 0 ? -1 : v;
}

// --- listings

static int collect(ftp_t *f, int d, char **buf, size_t *len)
{
    size_t cap = 0;
    *buf = NULL;
    *len = 0;
    for (;;) {
        if (cap - *len < CHUNK + 1) {
            if (cap >= LIST_MAX_BYTES) { free(*buf); *buf = NULL; errno = EFBIG; return -1; }
            char *nb = realloc(*buf, cap ? cap * 2 : 8192);
            if (!nb) { free(*buf); *buf = NULL; errno = ENOMEM; return -1; }
            *buf = nb;
            cap = cap ? cap * 2 : 8192;
        }
        if (wait_fd(f, d, POLLIN, f->idle_ms) != 0) { int e = errno; free(*buf); *buf = NULL; errno = e; return -1; }
        ssize_t n = recv(d, *buf + *len, cap - *len - 1, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n < 0) { int e = errno; free(*buf); *buf = NULL; errno = e; return -1; }
        if (n == 0) break;
        *len += (size_t)n;
    }
    (*buf)[*len] = 0;
    return 0;
}

int ftp_list(ftp_t *f, const char *path, ftp_entry **out, int *n, int *skipped)
{
    *out = NULL;
    *n = 0;
    if (skipped) *skipped = 0;
    bool mlsd = f->feat & FTP_FEAT_MLSD;
    int d = xfer_begin(f, mlsd ? "MLSD" : "LIST", path && path[0] ? path : NULL);
    if (d < 0) return -1;
    char *buf;
    size_t len;
    if (collect(f, d, &buf, &len) != 0) {
        int e = errno;
        return xfer_abort(f, d, e, e == ETIMEDOUT ? "listing stalled" : "listing failed");
    }
    close(d);
    if (xfer_end(f) != 0) { free(buf); return -1; }

    ftp_entry *v = NULL;
    int cnt = 0, cap = 0, skip = 0;
    time_t now = time(NULL);
    char *line = buf;
    while (line < buf + len) {
        char *nl = memchr(line, '\n', (size_t)(buf + len - line));
        if (nl) *nl = 0;
        size_t ll = strlen(line);
        if (ll && line[ll - 1] == '\r') line[ll - 1] = 0;
        if (cnt == cap) {
            int nc = cap ? cap * 2 : 32;
            ftp_entry *nv = realloc(v, (size_t)nc * sizeof *v);
            if (!nv) { ftp_entries_free(v, cnt); free(buf); snprintf(f->err, sizeof f->err, "out of memory"); errno = ENOMEM; return -1; }
            v = nv;
            cap = nc;
        }
        errno = 0;
        int r = mlsd ? ftp_list_parse_mlsd(line, &v[cnt]) : ftp_list_parse_line(line, now, &v[cnt]);
        if (r == 1) cnt++;
        else if (r < 0) {
            if (errno == ENOMEM) { ftp_entries_free(v, cnt); free(buf); snprintf(f->err, sizeof f->err, "out of memory"); return -1; }
            skip++;
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(buf);
    *out = v;
    *n = cnt;
    if (skipped) *skipped = skip;
    return 0;
}

// --- get and put

int64_t ftp_size(ftp_t *f, const char *path)
{
    int c = cmd(f, "SIZE", path);
    if (c < 0) return -1;
    if (c != 213) { fail_reply(f); return -1; }
    int64_t v = parse_size_reply(f->rep.text);
    if (v < 0) { fail(f, EPROTO, "%s: bad SIZE reply: %s", f->host, f->rep.text); return -1; }
    return v;
}

int ftp_get(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx)
{
    if (f->ctl < 0) return not_connected(f);
    // SIZE only feeds the progress bar: a refusal is not an error (a dead session is).
    int64_t total = -1;
    int c = cmd(f, "SIZE", remote);
    if (c < 0) return -1;
    if (c == 213) total = parse_size_reply(f->rep.text);
    else if (c == 421) return fail_reply(f);

    int d = xfer_begin(f, "RETR", remote);
    if (d < 0) return -1;
    char *buf = malloc(CHUNK);
    if (!buf) return xfer_abort(f, d, ENOMEM, "out of memory");
    int64_t done = 0;
    if (cb && cb(done, total, ctx)) { free(buf); return xfer_abort(f, d, ECANCELED, "cancelled"); }
    for (;;) {
        if (wait_fd(f, d, POLLIN, f->idle_ms) != 0) {
            int e = errno;
            free(buf);
            return xfer_abort(f, d, e, "transfer stalled");
        }
        ssize_t n = recv(d, buf, CHUNK, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n < 0) { int e = errno; free(buf); close(d); return fail(f, ECONNRESET, "%s: data connection: %s", f->host, strerror(e)); }
        if (n == 0) break;
        for (ssize_t off = 0; off < n;) {
            ssize_t w = write(fd, buf + off, (size_t)(n - off));
            if (w < 0 && errno == EINTR) continue;
            if (w < 0) { int e = errno; free(buf); return xfer_abort(f, d, e, "write failed"); }
            off += w;
        }
        done += n;
        if (cb && cb(done, total, ctx)) { free(buf); return xfer_abort(f, d, ECANCELED, "cancelled"); }
    }
    free(buf);
    close(d);
    return xfer_end(f);
}

int ftp_put(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx)
{
    if (f->ctl < 0) return not_connected(f);
    struct stat st;
    bool regular = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
    int64_t total = regular ? (int64_t)st.st_size : -1;

    int d = xfer_begin(f, "STOR", remote);
    if (d < 0) return -1;
    char *buf = malloc(CHUNK);
    if (!buf) return xfer_abort(f, d, ENOMEM, "out of memory");
    int64_t done = 0;
    if (cb && cb(done, total, ctx)) { free(buf); return xfer_abort(f, d, ECANCELED, "cancelled"); }
    for (;;) {
        // A pipe or a terminal may be silent: wait for it with the cancel fd watched.
        if (!regular && wait_fd(f, fd, POLLIN, -1) != 0) { int e = errno; free(buf); return xfer_abort(f, d, e, "cancelled"); }
        ssize_t n = read(fd, buf, CHUNK);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n < 0) { int e = errno; free(buf); return xfer_abort(f, d, e, "read failed"); }
        if (n == 0) break;
        if (send_all(f, d, buf, (size_t)n, f->idle_ms) != 0) {
            int e = errno;
            free(buf);
            if (e == EPIPE || e == ECONNRESET) {
                // The server hung up: its reply says why (553, 552...).
                close(d);
                int c = reply(f);
                if (c >= 0 && c / 100 >= 4) return fail_reply(f);
                if (c >= 0) return fail(f, EIO, "%s: data connection closed by the server", f->host);
                return -1;
            }
            return xfer_abort(f, d, e, e == ETIMEDOUT ? "transfer stalled" : "send failed");
        }
        done += n;
        if (cb && cb(done, total, ctx)) { free(buf); return xfer_abort(f, d, ECANCELED, "cancelled"); }
    }
    free(buf);
    close(d);   // the close is the end-of-file mark
    return xfer_end(f);
}

// --- small commands

int ftp_pwd(ftp_t *f, char *out, size_t size)
{
    int c = cmd(f, "PWD", NULL);
    if (c < 0) return -1;
    if (c != 257) return fail_reply(f);
    const char *p = strchr(f->rep.text, '"');
    if (!p) return fail(f, EPROTO, "%s: bad PWD reply: %s", f->host, f->rep.text);
    size_t o = 0;
    for (p++; *p; p++) {
        if (*p == '"') {
            if (p[1] != '"') break;
            p++;
        }
        if (o + 1 >= size) { snprintf(f->err, sizeof f->err, "PWD: name too long"); errno = ENAMETOOLONG; return -1; }
        out[o++] = *p;
    }
    if (*p != '"') return fail(f, EPROTO, "%s: bad PWD reply: %s", f->host, f->rep.text);
    out[o] = 0;
    return 0;
}

int ftp_cwd(ftp_t *f, const char *path) { return cmd_ok(f, "CWD", path, 250); }
int ftp_mkdir(ftp_t *f, const char *path) { return cmd_ok(f, "MKD", path, 257); }
int ftp_rmdir(ftp_t *f, const char *path) { return cmd_ok(f, "RMD", path, 250); }
int ftp_delete(ftp_t *f, const char *path) { return cmd_ok(f, "DELE", path, 250); }

int ftp_rename(ftp_t *f, const char *from, const char *to)
{
    if (to && strpbrk(to, "\r\n")) {
        snprintf(f->err, sizeof f->err, "RNTO: a name with a line break");
        errno = EINVAL;
        return -1;
    }
    if (cmd_ok(f, "RNFR", from, 350) != 0) return -1;
    return cmd_ok(f, "RNTO", to, 250);
}
