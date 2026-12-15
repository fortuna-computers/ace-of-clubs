// httpd: an HTTP file server (task 8.6b2: read-only; writes come with 8.6b3). One
// process, one poll() loop over the listening socket and every connection; each
// connection carries one request and is closed after the response.
//
//   httpd [-p PORT]
//
// Settings: httpd.port (80), remote.password (required, Basic auth with any user
// name), remote.allow (lan, the default, or any). Runs in the foreground until killed.
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "httpd_list.h"
#include "httpd_path.h"
#include "httpd_req.h"
#include "remote.h"

#define HTTPD_MAX_CONN      4
#define HTTPD_IO_BUF        4096    // per connection: the response head, then file chunks
#define HTTPD_IDLE_MS       30000   // nothing received or sent for this long: close
#define HTTPD_AUTH_DELAY_MS 2000    // a wrong password's 401 waits this long
#define HTTPD_REALM         "Ace of Clubs"
#define HTTPD_ALLOW         "GET, HEAD, PUT, DELETE, MKCOL, MOVE"

typedef enum { CONN_FREE, CONN_READ, CONN_AUTH_WAIT, CONN_SEND } conn_state_t;

typedef struct {
    conn_state_t state;
    int sock;
    char peer[16];
    uint32_t last_io;          // for the idle timeout
    uint32_t auth_at;          // CONN_AUTH_WAIT: when the 401 goes out
    httpd_req_t req;
    char out[HTTPD_IO_BUF];    // bytes to send: the response head (and a short body), then file chunks
    size_t out_len, out_off;
    httpd_buf_t body;          // a folder listing, sent after out
    size_t body_off;
    int fd;                    // the file being sent, or -1
} conn_t;

static conn_t *conns;   // HTTPD_MAX_CONN entries
static const char *password;

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static const char *reason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 301: return "Moved Permanently";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    case 505: return "HTTP Version Not Supported";
    default: return "Unknown";
    }
}

// ---- Connections ---------------------------------------------------------------

static void conn_close(conn_t *c)
{
    close(c->sock);
    if (c->fd >= 0)
        close(c->fd);
    httpd_buf_free(&c->body);
    c->state = CONN_FREE;
}

static void log_response(const conn_t *c, int status)
{
    const httpd_req_t *r = &c->req;
    if (r->error != NULL)
        fprintf(stderr, "httpd: %s: %s (%s) %d\n", c->peer, r->method_name[0] ? r->method_name : "-", r->error,
                status);
    else
        fprintf(stderr, "httpd: %s: %s %s %d\n", c->peer, r->method_name, r->path, status);
}

// The response head, and body (NUL-terminated text) unless it is NULL or the request is a HEAD.
// length: the body's length (the file's or the listing's when body is NULL).
static void respond(conn_t *c, int status, const char *headers, const char *type, unsigned long length,
                    const char *body)
{
    int n = snprintf(c->out, sizeof c->out,
                     "HTTP/1.1 %d %s\r\nConnection: close\r\nContent-Length: %lu\r\n%s%s%s%s\r\n", status,
                     reason(status), length, type ? "Content-Type: " : "", type ? type : "", type ? "\r\n" : "",
                     headers ? headers : "");
    if (n < 0 || (size_t)n >= sizeof c->out)   // our own headers always fit: a bug
        n = snprintf(c->out, sizeof c->out, "HTTP/1.1 500 %s\r\nConnection: close\r\nContent-Length: 0\r\n\r\n",
                     reason(500));
    c->out_len = (size_t)n;
    if (body != NULL && c->req.method != HTTPD_HEAD) {
        size_t room = sizeof c->out - c->out_len, blen = strlen(body);
        if (blen > room)
            blen = room;
        memcpy(c->out + c->out_len, body, blen);
        c->out_len += blen;
    }
    c->out_off = 0;
    c->state = CONN_SEND;
    log_response(c, status);
}

// "404 Not Found: /sd/x.txt" (plain text, one line).
static void respond_error(conn_t *c, int status, const char *headers, const char *detail)
{
    char body[HTTPD_PATH_MAX + 128];
    if (detail != NULL)
        snprintf(body, sizeof body, "%d %s: %s\n", status, reason(status), detail);
    else
        snprintf(body, sizeof body, "%d %s\n", status, reason(status));
    respond(c, status, headers, "text/plain; charset=utf-8", strlen(body), body);
}

static void respond_errno(conn_t *c, int err, const char *path)
{
    if (err == ENOENT || err == ENOTDIR) {
        respond_error(c, 404, NULL, path);
    } else if (err == EACCES || err == EROFS || err == EPERM) {
        respond_error(c, 403, NULL, path);
    } else {
        char detail[HTTPD_PATH_MAX + 64];
        snprintf(detail, sizeof detail, "%s: %s", path, strerror(err));
        respond_error(c, 500, NULL, detail);
    }
}

// ---- GET and HEAD ---------------------------------------------------------------

static void free_entries(httpd_entry_t *e, size_t n)
{
    for (size_t i = 0; i < n; i++)
        free(e[i].name);
    free(e);
}

// dir: the folder's path without the trailing '/' ("/" for the root).
static void serve_dir(conn_t *c, const char *dir)
{
    DIR *d = opendir(dir);
    if (d == NULL) {
        respond_errno(c, errno, c->req.path);
        return;
    }
    httpd_entry_t *e = NULL;
    size_t n = 0, cap = 0;
    int oom = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && !oom) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        if (n == cap) {
            size_t ncap = cap ? cap * 2 : 32;
            httpd_entry_t *ne = realloc(e, ncap * sizeof *e);
            if (ne == NULL) {
                oom = 1;
                break;
            }
            e = ne;
            cap = ncap;
        }
        char full[HTTPD_PATH_MAX + 260];
        snprintf(full, sizeof full, "%s/%s", strcmp(dir, "/") == 0 ? "" : dir, de->d_name);
        struct stat st;
        httpd_entry_t *x = &e[n];
        memset(x, 0, sizeof *x);
        if (stat(full, &st) == 0) {
            x->is_dir = S_ISDIR(st.st_mode);
            x->size = (unsigned long)st.st_size;
            x->mtime = st.st_mtime;
        }
        x->name = strdup(de->d_name);
        if (x->name == NULL)
            oom = 1;
        else
            n++;
    }
    closedir(d);
    if (!oom && httpd_list(c->req.path, e, n, &c->body) != 0)
        oom = 1;
    free_entries(e, n);
    if (oom) {
        httpd_buf_free(&c->body);
        char detail[HTTPD_PATH_MAX + 32];
        snprintf(detail, sizeof detail, "%s: out of memory", c->req.path);
        respond_error(c, 500, NULL, detail);
        return;
    }
    if (c->req.method == HTTPD_HEAD) {
        unsigned long len = (unsigned long)c->body.len;
        httpd_buf_free(&c->body);
        respond(c, 200, NULL, "text/html; charset=utf-8", len, NULL);
    } else {
        c->body_off = 0;
        respond(c, 200, NULL, "text/html; charset=utf-8", (unsigned long)c->body.len, NULL);
    }
}

static void serve_file(conn_t *c, const char *file, const struct stat *st)
{
    if (c->req.method == HTTPD_GET) {
        c->fd = open(file, O_RDONLY);
        if (c->fd < 0) {
            respond_errno(c, errno, c->req.path);
            return;
        }
    }
    respond(c, 200, NULL, httpd_mime(file), (unsigned long)st->st_size, NULL);
}

static void serve_get(conn_t *c)
{
    const char *path = c->req.path;
    size_t len = strlen(path);
    int slash = len > 1 && path[len - 1] == '/';
    char fs[HTTPD_PATH_MAX];
    strcpy(fs, path);
    if (slash)
        fs[len - 1] = '\0';
    if (strcmp(fs, "/") == 0) {   // the root: not a file of any file system, always a folder
        serve_dir(c, fs);
        return;
    }
    struct stat st;
    if (stat(fs, &st) != 0) {
        respond_errno(c, errno, path);
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        if (!slash) {   // relative links in the listing need the '/'
            char enc[3 * HTTPD_PATH_MAX], headers[3 * HTTPD_PATH_MAX + 32];
            if (httpd_path_encode(path, enc, sizeof enc - 1) < 0) {
                respond_error(c, 500, NULL, "path too long to redirect");
                return;
            }
            snprintf(headers, sizeof headers, "Location: %s/\r\n", enc);
            respond_error(c, 301, headers, NULL);
            return;
        }
        serve_dir(c, fs);
    } else if (slash) {
        respond_error(c, 404, NULL, path);
    } else {
        serve_file(c, fs, &st);
    }
}

// ---- Requests --------------------------------------------------------------------

static void handle_request(conn_t *c)
{
    switch (c->req.method) {
    case HTTPD_GET:
    case HTTPD_HEAD:
        serve_get(c);
        break;
    case HTTPD_PUT:
    case HTTPD_DELETE:
    case HTTPD_MKCOL:
    case HTTPD_MOVE:
        respond_error(c, 501, NULL, c->req.method_name);
        break;
    default:
        respond_error(c, 405, "Allow: " HTTPD_ALLOW "\r\n", c->req.method_name);
        break;
    }
}

static void request_done(conn_t *c, uint32_t now)
{
    if (c->req.authorization == NULL) {   // how a browser learns it must ask: at once
        respond_error(c, 401, "WWW-Authenticate: Basic realm=\"" HTTPD_REALM "\"\r\n", NULL);
    } else if (!httpd_basic_ok(c->req.authorization, password)) {
        c->state = CONN_AUTH_WAIT;
        c->auth_at = now + HTTPD_AUTH_DELAY_MS;
    } else {
        handle_request(c);
    }
}

static void read_conn(conn_t *c, uint32_t now)
{
    char in[512];
    ssize_t n = recv(c->sock, in, sizeof in, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        conn_close(c);   // the client went away before its request was complete
        return;
    }
    if (n < 0)
        return;
    c->last_io = now;
    size_t used;
    int st = httpd_req_feed(&c->req, in, (size_t)n, &used);
    if (st == HTTPD_REQ_DONE)
        request_done(c, now);   // a body that followed is ignored: nothing reads one yet (8.6b3)
    else if (st != HTTPD_REQ_MORE)
        respond_error(c, st, NULL, c->req.error);
}

// Returns 0 when the connection was closed.
static int write_conn(conn_t *c, uint32_t now)
{
    if (c->out_off == c->out_len) {
        c->out_off = c->out_len = 0;
        if (c->body_off < c->body.len) {
            // the listing goes straight from its buffer
        } else if (c->fd >= 0) {
            ssize_t r = read(c->fd, c->out, sizeof c->out);
            if (r < 0) {   // the head is gone already: all we can do is cut the response short
                fprintf(stderr, "httpd: %s: %s: read: %s\n", c->peer, c->req.path, strerror(errno));
                conn_close(c);
                return 0;
            }
            if (r == 0) {
                conn_close(c);
                return 0;
            }
            c->out_len = (size_t)r;
        } else {
            conn_close(c);   // all sent
            return 0;
        }
    }
    const char *p;
    size_t n;
    if (c->out_off < c->out_len) {
        p = c->out + c->out_off;
        n = c->out_len - c->out_off;
    } else {
        p = c->body.data + c->body_off;
        n = c->body.len - c->body_off;
    }
    ssize_t w = send(c->sock, p, n, 0);
    if (w < 0) {
        if (errno != EAGAIN && errno != EINTR) {
            conn_close(c);
            return 0;
        }
        return 1;
    }
    c->last_io = now;
    if (c->out_off < c->out_len)
        c->out_off += (size_t)w;
    else
        c->body_off += (size_t)w;
    return 1;
}

// ---- Accepting ------------------------------------------------------------------

static void set_nonblocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}

static void accept_one(int listener, int allow_any, uint32_t now)
{
    struct sockaddr_in peer;
    socklen_t len = sizeof peer;
    int fd = accept(listener, (struct sockaddr *)&peer, &len);
    if (fd < 0) {
        if (errno != EAGAIN && errno != EINTR)
            fprintf(stderr, "httpd: accept: %s\n", strerror(errno));
        return;
    }
    char ip[16] = "?";
    inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
    if (!remote_allowed(ntohl(peer.sin_addr.s_addr), allow_any)) {
        fprintf(stderr, "httpd: %s: rejected\n", ip);
        close(fd);
        return;
    }
    set_nonblocking(fd);
    conn_t *c = NULL;
    for (int i = 0; i < HTTPD_MAX_CONN && c == NULL; i++)
        if (conns[i].state == CONN_FREE)
            c = &conns[i];
    if (c == NULL) {
        static const char body[] = "503 Service Unavailable: too many connections\n";
        char busy[256];
        int n = snprintf(busy, sizeof busy,
                         "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: %u\r\n"
                         "Content-Type: text/plain; charset=utf-8\r\n\r\n%s",
                         (unsigned)(sizeof body - 1), body);
        fprintf(stderr, "httpd: %s: too many connections 503\n", ip);
        send(fd, busy, (size_t)n, 0);   // once, without waiting: a full socket buffer drops it
        close(fd);
        return;
    }
    memset(c, 0, sizeof *c);
    c->state = CONN_READ;
    c->sock = fd;
    c->fd = -1;
    c->last_io = now;
    strcpy(c->peer, ip);
    httpd_req_init(&c->req);
}

static int listen_on(int port)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_len = sizeof sa;
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    if (fd >= 0)
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (fd < 0 || bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(fd, 4) != 0) {
        fprintf(stderr, "httpd: bind to port %d failed: %s\n", port, strerror(errno));
        if (fd >= 0)
            close(fd);
        return -1;
    }
    set_nonblocking(fd);
    return fd;
}

// ---- The loop ---------------------------------------------------------------------

// Runs the timers of c; returns how long until its next one (ms), or -1 if it was closed.
static int conn_timers(conn_t *c, uint32_t now)
{
    if (c->state == CONN_AUTH_WAIT) {
        int32_t left = (int32_t)(c->auth_at - now);
        if (left > 0)
            return left;
        respond_error(c, 401, "WWW-Authenticate: Basic realm=\"" HTTPD_REALM "\"\r\n", NULL);
        c->last_io = now;
    }
    int32_t idle = (int32_t)(c->last_io + HTTPD_IDLE_MS - now);
    if (idle <= 0) {
        fprintf(stderr, "httpd: %s: idle, closed\n", c->peer);
        conn_close(c);
        return -1;
    }
    return idle;
}

static void run(int listener, int allow_any)
{
    for (;;) {
        struct pollfd pf[1 + HTTPD_MAX_CONN];
        conn_t *owner[HTTPD_MAX_CONN];
        int np = 0, timeout = -1;
        uint32_t now = now_ms();

        for (int i = 0; i < HTTPD_MAX_CONN; i++) {
            conn_t *c = &conns[i];
            if (c->state == CONN_FREE)
                continue;
            int t = conn_timers(c, now);
            if (t < 0)
                continue;
            if (timeout < 0 || t < timeout)
                timeout = t;
            short ev = c->state == CONN_READ ? POLLIN : c->state == CONN_SEND ? POLLOUT : 0;
            pf[np] = (struct pollfd){ .fd = c->sock, .events = ev };
            owner[np++] = c;
        }
        int nconns = np;
        pf[np++] = (struct pollfd){ .fd = listener, .events = POLLIN };

        int r = poll(pf, (nfds_t)np, timeout);
        if (r < 0) {
            if (errno != EINTR)
                fprintf(stderr, "httpd: poll: %s\n", strerror(errno));
            continue;
        }
        if (r == 0)
            continue;
        now = now_ms();
        for (int i = 0; i < nconns; i++) {
            conn_t *c = owner[i];
            short got = pf[i].revents;
            if (c->state == CONN_READ && (got & POLLIN))
                read_conn(c, now);
            else if (c->state == CONN_SEND && (got & POLLOUT))
                write_conn(c, now);
            else if (c->state != CONN_FREE && (got & (POLLHUP | POLLERR)))
                conn_close(c);
        }
        if (pf[nconns].revents & POLLIN)
            accept_one(listener, allow_any, now);
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: httpd [-p PORT]\n");
    return 2;
}

int main(int argc, char **argv)
{
    int port = 80, port_set = 0;
    if (argc == 3 && strcmp(argv[1], "-p") == 0) {
        if (remote_parse_port(argv[2], &port) != 0)
            return usage();
        port_set = 1;
    } else if (argc != 1) {
        return usage();
    }

    remote_conf_t conf;
    if (remote_conf_load("httpd", 80, &conf) != 0)
        return 1;
    password = conf.password;
    if (!port_set)
        port = conf.port;

    conns = calloc(HTTPD_MAX_CONN, sizeof *conns);   // calloc: a big static array came up as garbage (telnetd)
    if (conns == NULL) {
        fprintf(stderr, "httpd: out of memory\n");
        return 1;
    }
    chdir("/");   // paths are absolute anyway

    int listener = listen_on(port);
    if (listener < 0)
        return 1;
    fprintf(stderr, "httpd: listening on port %d\n", port);
    run(listener, conf.allow_any);
    return 0;
}
