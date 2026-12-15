// httpd: an HTTP file server (tasks 8.6b2, 8.6b3): GET and HEAD, and PUT, DELETE, MKCOL
// and MOVE under /sd. One process, one poll() loop over the listening socket and every
// connection; each connection carries one request and is closed after the response.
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
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "httpd_fs.h"
#include "httpd_list.h"
#include "httpd_path.h"
#include "httpd_req.h"
#include "remote.h"

#define HTTPD_MAX_CONN      4
#define HTTPD_IO_BUF        4096    // per connection: the response head, then file chunks
#define HTTPD_IDLE_MS       30000   // nothing received or sent for this long: close
#define HTTPD_HEAD_MS       10000   // the request head must be in this long after accept
#define HTTPD_AUTH_DELAY_MS 2000    // a wrong password's 401 waits this long
#define HTTPD_DRAIN_MS      2000    // after an answer, unread body bytes are read and dropped this long
#define HTTPD_REALM         "Ace of Clubs"
#define HTTPD_ALLOW         "GET, HEAD, PUT, DELETE, MKCOL, MOVE"

// CONN_BODY: a PUT's body is being written to its .part file. CONN_DRAIN: the answer is
// sent and our side shut down; body bytes the client still sends are read and dropped,
// so that closing with unread bytes doesn't reset the connection and cut the answer short.
typedef enum { CONN_FREE, CONN_READ, CONN_AUTH_WAIT, CONN_BODY, CONN_SEND, CONN_DRAIN } conn_state_t;

typedef struct {
    conn_state_t state;
    int sock;
    char peer[16];
    uint32_t accepted;         // for the head deadline: a slow client can't hold a slot
    uint32_t last_io;          // for the idle timeout
    uint32_t timer_at;         // CONN_AUTH_WAIT: when the 401 goes out; CONN_DRAIN: when to close
    httpd_req_t req;
    char pre[512];             // body bytes that came in with the head
    size_t pre_len;
    int body_unread;           // the request had a body not (all) read: drain before closing
    long log_bytes;            // a PUT's size for the log line, or -1
    // PUT
    int put_fd;                // the .part file being written, or -1
    long put_left;             // body bytes still to come
    int put_existed;           // the target existed: 204, else 201
    char put_head[4];          // the body's first bytes: "\x7f""ELF" or "#!" make the file executable
    size_t put_head_len;
    char part[HTTPD_PATH_MAX + 8];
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
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 412: return "Precondition Failed";
    case 415: return "Unsupported Media Type";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    case 505: return "HTTP Version Not Supported";
    case 507: return "Insufficient Storage";
    default: return "Unknown";
    }
}

// ---- Connections ---------------------------------------------------------------

// An upload cut short: the old file (if any) stays as it was.
static void put_abort(conn_t *c)
{
    if (c->put_fd < 0)
        return;
    close(c->put_fd);
    c->put_fd = -1;
    if (unlink(c->part) != 0)
        fprintf(stderr, "httpd: %s: unlink %s: %s\n", c->peer, c->part, strerror(errno));
}

static void conn_close(conn_t *c)
{
    if (c->put_fd >= 0) {
        fprintf(stderr, "httpd: %s: PUT %s cut short (%ld bytes missing)\n", c->peer, c->req.path, c->put_left);
        put_abort(c);
    }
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
    else if (c->log_bytes >= 0)
        fprintf(stderr, "httpd: %s: %s %s %d (%ld bytes)\n", c->peer, r->method_name, r->path, status, c->log_bytes);
    else
        fprintf(stderr, "httpd: %s: %s %s %d\n", c->peer, r->method_name, r->path, status);
}

// The response head, and body (NUL-terminated text) unless it is NULL or the request is a HEAD.
// length: the body's length (the file's or the listing's when body is NULL).
static void respond(conn_t *c, int status, const char *headers, const char *type, unsigned long length,
                    const char *body)
{
    char clen[40] = "";   // a 204 has no body and so no Content-Length
    if (status != 204)
        snprintf(clen, sizeof clen, "Content-Length: %lu\r\n", length);
    int n = snprintf(c->out, sizeof c->out, "HTTP/1.1 %d %s\r\nConnection: close\r\n%s%s%s%s%s\r\n", status,
                     reason(status), clen, type ? "Content-Type: " : "", type ? type : "", type ? "\r\n" : "",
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
    } else if (err == ENOSPC) {
        respond_error(c, 507, NULL, path);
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

// A file of the page (CSS, script) from /sys/etc/httpd as a malloc'ed string, or NULL with a
// log line (the listing is then sent without it).
static char *read_page_file(const char *name)
{
    char path[64];
    snprintf(path, sizeof path, "/sys/etc/httpd/%s", name);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        fprintf(stderr, "httpd: %s: %s\n", path, strerror(errno));
        return NULL;
    }
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    while (buf != NULL) {
        size_t got = fread(buf + len, 1, cap - len - 1, f);
        len += got;
        if (got == 0)
            break;
        if (len + 1 >= cap) {
            char *nb = realloc(buf, cap *= 2);
            if (nb == NULL) {
                free(buf);
                buf = NULL;
            } else {
                buf = nb;
            }
        }
    }
    fclose(f);
    if (buf != NULL)
        buf[len] = '\0';
    else
        fprintf(stderr, "httpd: %s: out of memory\n", path);
    return buf;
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
    char *css = read_page_file("page.css"), *js = read_page_file("page.js");
    if (!oom && httpd_list(c->req.path, e, n, css, js, &c->body) != 0)
        oom = 1;
    free_entries(e, n);
    free(css);
    free(js);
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

// ---- PUT, DELETE, MKCOL and MOVE -----------------------------------------------------

// The request path without its trailing '/' ("/" stays "/"), into out (HTTPD_PATH_MAX).
static void fs_path(const char *path, char *out)
{
    size_t len = strlen(path);
    memcpy(out, path, len + 1);
    if (len > 1 && out[len - 1] == '/')
        out[len - 1] = '\0';
}

// NULL if fs may be changed, else why not (a 403). The root and /sys are read-only, and
// /sd itself can't be deleted or moved (whole: the method is DELETE or MOVE). Checked on
// the path, before the file system is touched.
static const char *read_only(const char *fs, int whole)
{
    if (strcmp(fs, "/") == 0)
        return "/ is read-only";
    if (strcmp(fs, "/sys") == 0 || strncmp(fs, "/sys/", 5) == 0)
        return "/sys is read-only";
    if (whole && strcmp(fs, "/sd") == 0)
        return "/sd can't be deleted or moved";
    return NULL;
}

// A 409 (or another status) with "PATH: what".
static void respond_path(conn_t *c, int status, const char *headers, const char *path, const char *what)
{
    char detail[HTTPD_PATH_MAX + 128];
    snprintf(detail, sizeof detail, "%s: %s", path, what);
    respond_error(c, status, headers, detail);
}

// "201 Created: PATH".
static void respond_created(conn_t *c, const char *path)
{
    char body[HTTPD_PATH_MAX + 32];
    snprintf(body, sizeof body, "201 Created: %s\n", path);
    respond(c, 201, NULL, "text/plain; charset=utf-8", strlen(body), body);
}

static void put_finish(conn_t *c)
{
    char fs[HTTPD_PATH_MAX];
    fs_path(c->req.path, fs);
    int fd = c->put_fd;
    c->put_fd = -1;
    c->body_unread = 0;
    if (close(fd) != 0 || rename(c->part, fs) != 0) {   // close: FatFs writes the last sectors then
        int err = errno;
        unlink(c->part);
        respond_errno(c, err, c->req.path);
        return;
    }
    c->log_bytes = c->req.content_length;
    int program = (c->put_head_len >= 4 && memcmp(c->put_head, "\x7f" "ELF", 4) == 0) ||
                   (c->put_head_len >= 2 && c->put_head[0] == '#' && c->put_head[1] == '!');
    if (program && chmod(fs, 0755) != 0)   // the upload still succeeds
        fprintf(stderr, "httpd: %s: chmod %s: %s\n", c->peer, fs, strerror(errno));
    if (c->put_existed)
        respond(c, 204, NULL, NULL, 0, NULL);
    else
        respond_created(c, c->req.path);
}

// Writes body bytes (at most what is left of the body) to the .part file. Returns 0,
// or -1 after answering the error (the upload is then dropped).
static int put_write(conn_t *c, const char *buf, size_t n)
{
    if ((long)n > c->put_left)
        n = (size_t)c->put_left;
    while (n > 0) {
        ssize_t w = write(c->put_fd, buf, n);
        if (w <= 0) {
            int err = w < 0 ? errno : ENOSPC;
            fprintf(stderr, "httpd: %s: write %s: %s\n", c->peer, c->part, strerror(err));
            put_abort(c);
            respond_errno(c, err, c->req.path);
            return -1;
        }
        for (ssize_t i = 0; i < w && c->put_head_len < sizeof c->put_head; i++)
            c->put_head[c->put_head_len++] = buf[i];
        buf += w;
        n -= (size_t)w;
        c->put_left -= w;
    }
    return 0;
}

// Creates the upload's temporary file next to fs: PATH.part, or PATH.1.part to
// PATH.9.part when that name is taken, so a user's own file is never overwritten.
// Returns 0, or -1 after answering the error.
static int put_open_part(conn_t *c, const char *fs)
{
    for (int i = 0; i <= 9; i++) {
        if (i == 0)
            snprintf(c->part, sizeof c->part, "%s.part", fs);
        else
            snprintf(c->part, sizeof c->part, "%s.%d.part", fs, i);
        c->put_fd = open(c->part, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (c->put_fd >= 0)
            return 0;
        if (errno != EEXIST)
            break;
    }
    respond_errno(c, errno, c->part);   // EEXIST: ten leftover .part files
    return -1;
}

static void put_start(conn_t *c)
{
    const httpd_req_t *r = &c->req;
    char fs[HTTPD_PATH_MAX];
    fs_path(r->path, fs);
    const char *ro = read_only(fs, 0);
    if (ro != NULL) {
        respond_error(c, 403, NULL, ro);
        return;
    }
    if (r->path[strlen(r->path) - 1] == '/') {
        respond_path(c, 409, NULL, r->path, "is a folder");
        return;
    }
    if (r->chunked || r->content_length < 0) {
        respond_error(c, 411, NULL, "PUT needs a Content-Length (chunked uploads are not supported)");
        return;
    }
    char parent[HTTPD_PATH_MAX];
    strcpy(parent, fs);
    char *slash = strrchr(parent, '/');
    slash[slash == parent ? 1 : 0] = '\0';
    struct stat st;
    if (stat(parent, &st) != 0 || !S_ISDIR(st.st_mode)) {
        respond_path(c, 409, NULL, parent, "no such folder");
        return;
    }
    int exists = stat(fs, &st) == 0;
    if (exists && S_ISDIR(st.st_mode)) {
        respond_path(c, 409, NULL, r->path, "is a folder");
        return;
    }
    // Uploads go to FAT, which ignores case: "a.txt" and "A.txt" are one file.
    for (int i = 0; i < HTTPD_MAX_CONN; i++)
        if (&conns[i] != c && conns[i].state == CONN_BODY && strcasecmp(conns[i].req.path, r->path) == 0) {
            respond_path(c, 409, NULL, r->path, "another upload to it is under way");
            return;
        }
    if (put_open_part(c, fs) != 0)
        return;
    c->put_existed = exists;
    c->put_head_len = 0;
    c->put_left = r->content_length;
    if (r->expect_continue) {
        // Nothing was sent on this socket yet, so its buffer takes these few bytes at once.
        static const char cont[] = "HTTP/1.1 100 Continue\r\n\r\n";
        if (send(c->sock, cont, sizeof cont - 1, 0) != (ssize_t)(sizeof cont - 1)) {
            fprintf(stderr, "httpd: %s: PUT %s: send 100 Continue: %s\n", c->peer, r->path, strerror(errno));
            conn_close(c);
            return;
        }
    }
    c->state = CONN_BODY;
    if (put_write(c, c->pre, c->pre_len) == 0 && c->put_left == 0)
        put_finish(c);
}

static void read_body(conn_t *c, uint32_t now)
{
    size_t want = c->put_left < (long)sizeof c->out ? (size_t)c->put_left : sizeof c->out;
    ssize_t n = recv(c->sock, c->out, want, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        conn_close(c);   // logs the upload cut short and removes its .part
        return;
    }
    if (n < 0)
        return;
    c->last_io = now;
    if (put_write(c, c->out, (size_t)n) == 0 && c->put_left == 0)
        put_finish(c);
}

static void serve_delete(conn_t *c)
{
    char fs[HTTPD_PATH_MAX];
    fs_path(c->req.path, fs);
    const char *ro = read_only(fs, 1);
    if (ro != NULL) {
        respond_error(c, 403, NULL, ro);
        return;
    }
    struct stat st;
    if (stat(fs, &st) != 0) {
        respond_errno(c, errno, c->req.path);
        return;
    }
    if (strcmp(fs, c->req.path) != 0 && !S_ISDIR(st.st_mode)) {   // "file/", as GET
        respond_error(c, 404, NULL, c->req.path);
        return;
    }
    char failed[HTTPD_PATH_MAX];
    int err = httpd_remove_tree(fs, failed, sizeof failed);
    if (err != 0) {
        respond_path(c, 500, NULL, failed, strerror(err));
        return;
    }
    respond(c, 204, NULL, NULL, 0, NULL);
}

static void serve_mkcol(conn_t *c)
{
    char fs[HTTPD_PATH_MAX];
    fs_path(c->req.path, fs);
    const char *ro = read_only(fs, 0);
    if (ro != NULL) {
        respond_error(c, 403, NULL, ro);
        return;
    }
    if (c->req.chunked || c->req.content_length > 0) {
        respond_error(c, 415, NULL, "MKCOL takes no body");
        return;
    }
    if (mkdir(fs, 0755) != 0) {
        int err = errno;
        if (err == EEXIST)
            respond_path(c, 405, "Allow: " HTTPD_ALLOW "\r\n", c->req.path, "exists");
        else if (err == ENOENT || err == ENOTDIR)
            respond_path(c, 409, NULL, c->req.path, "the folder it goes in does not exist");
        else
            respond_errno(c, err, c->req.path);
        return;
    }
    respond_created(c, c->req.path);
}

static void serve_move(conn_t *c)
{
    char src[HTTPD_PATH_MAX], dpath[HTTPD_PATH_MAX], dst[HTTPD_PATH_MAX];
    fs_path(c->req.path, src);
    const char *ro = read_only(src, 1);
    if (ro != NULL) {
        respond_error(c, 403, NULL, ro);
        return;
    }
    if (c->req.destination == NULL) {
        respond_error(c, 400, NULL, "MOVE needs a Destination header");
        return;
    }
    const char *bad = httpd_dest_path(c->req.destination, dpath, sizeof dpath);
    if (bad != NULL) {
        respond_error(c, 400, NULL, bad);
        return;
    }
    fs_path(dpath, dst);
    ro = read_only(dst, 1);
    if (ro != NULL) {
        respond_error(c, 403, NULL, ro);
        return;
    }
    if (strcmp(src, dst) == 0) {
        respond_path(c, 403, NULL, dst, "the source and the destination are the same");
        return;
    }
    size_t sl = strlen(src);
    if (strncmp(dst, src, sl) == 0 && dst[sl] == '/') {
        respond_path(c, 409, NULL, dst, "a folder can't move into itself");
        return;
    }
    struct stat st;
    if (stat(src, &st) != 0) {
        respond_errno(c, errno, c->req.path);
        return;
    }
    if (stat(dst, &st) == 0) {
        respond_path(c, 412, NULL, dst, "exists");
        return;
    }
    if (rename(src, dst) != 0) {
        int err = errno;
        if (err == EXDEV)
            respond_path(c, 502, NULL, dst, strerror(err));
        else if (err == EINVAL)   // the kernel's check, which ignores case on FAT
            respond_path(c, 409, NULL, dst, "a folder can't move into itself");
        else if (err == ENOENT || err == ENOTDIR)
            respond_path(c, 409, NULL, dst, "the folder it goes in does not exist");
        else
            respond_errno(c, err, dst);
        return;
    }
    respond_created(c, dst);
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
        put_start(c);
        break;
    case HTTPD_DELETE:
        serve_delete(c);
        break;
    case HTTPD_MKCOL:
        serve_mkcol(c);
        break;
    case HTTPD_MOVE:
        serve_move(c);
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
        c->timer_at = now + HTTPD_AUTH_DELAY_MS;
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
    if (st == HTTPD_REQ_DONE) {
        size_t extra = (size_t)n - used;
        long body = c->req.content_length > 0 ? c->req.content_length : 0;
        if ((long)extra > body)
            extra = (size_t)body;   // bytes past the body: a pipelined request, not served
        memcpy(c->pre, in + used, extra);
        c->pre_len = extra;
        c->body_unread = c->req.chunked || body > (long)extra;
        request_done(c, now);
    } else if (st != HTTPD_REQ_MORE)
        respond_error(c, st, NULL, c->req.error);
}

// The answer is sent: close, or first drain the body bytes the client may still send.
static void conn_done(conn_t *c, uint32_t now)
{
    if (!c->body_unread) {
        conn_close(c);
        return;
    }
    shutdown(c->sock, SHUT_WR);
    c->state = CONN_DRAIN;
    c->timer_at = now + HTTPD_DRAIN_MS;
}

static void drain_conn(conn_t *c)
{
    ssize_t n = recv(c->sock, c->out, sizeof c->out, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR))
        conn_close(c);
}

// Returns 0 when the connection was closed or is done sending.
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
                conn_done(c, now);
                return 0;
            }
            c->out_len = (size_t)r;
        } else {
            conn_done(c, now);   // all sent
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
    c->put_fd = -1;
    c->log_bytes = -1;
    c->accepted = c->last_io = now;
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
    if (c->state == CONN_AUTH_WAIT || c->state == CONN_DRAIN) {
        int32_t left = (int32_t)(c->timer_at - now);
        if (left > 0)
            return left;
        if (c->state == CONN_DRAIN) {
            conn_close(c);
            return -1;
        }
        respond_error(c, 401, "WWW-Authenticate: Basic realm=\"" HTTPD_REALM "\"\r\n", NULL);
        c->last_io = now;
    }
    int32_t idle = (int32_t)(c->last_io + HTTPD_IDLE_MS - now);
    if (idle <= 0) {
        fprintf(stderr, "httpd: %s: idle, closed\n", c->peer);
        conn_close(c);
        return -1;
    }
    if (c->state == CONN_READ) {   // bytes trickling in keep it from going idle, not this
        int32_t head = (int32_t)(c->accepted + HTTPD_HEAD_MS - now);
        if (head <= 0) {
            fprintf(stderr, "httpd: %s: request head not complete in %d s, closed\n", c->peer, HTTPD_HEAD_MS / 1000);
            conn_close(c);
            return -1;
        }
        if (head < idle)
            idle = head;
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
            short ev = c->state == CONN_SEND ? POLLOUT : c->state == CONN_AUTH_WAIT ? 0 : POLLIN;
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
            else if (c->state == CONN_BODY && (got & POLLIN))
                read_body(c, now);
            else if (c->state == CONN_DRAIN && (got & POLLIN))
                drain_conn(c);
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
