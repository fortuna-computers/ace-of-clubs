// web_load.c: see web_load.h.
#include "web_load.h"

#include <errno.h>
#include <stdbool.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <threads.h>
#include <unistd.h>

#include <http_client.h>

struct web_job {
    thrd_t thread;
    int cancel[2];              // the UI writes to [1]; http_run polls [0]
    int done[2];                // the thread writes to [1]; the UI watches [0]
    char url[WEB_URL_MAX];      // as requested
    char *post;                 // the POST body (copy), NULL for a GET
    size_t post_len;
    http_jar *jar;
    char path[256];             // save_path ("" none)
    int save_fd;                // -1 when not saving
    volatile size_t bytes;
    int too_big;
    web_result res;
    size_t cap;
};

static void on_line(void *user, const http_resp_t *r, const char *line, size_t len)
{
    (void)r;
    web_job *j = user;
    if (len >= 5 && strncasecmp(line, "HTTP/", 5) == 0) {
        j->res.content_type[0] = '\0';       // a new response (a redirect's, then the final one)
    } else if (len > 13 && strncasecmp(line, "content-type:", 13) == 0) {
        const char *v = line + 13;
        while (v < line + len && (*v == ' ' || *v == '\t'))
            v++;
        snprintf(j->res.content_type, sizeof j->res.content_type, "%.*s", (int)(line + len - v), v);
    }
}

static int on_headers(void *user, const http_resp_t *r, const char *final_url, bool redirecting)
{
    web_job *j = user;
    if (redirecting)
        return 0;
    j->res.status = r->status;
    snprintf(j->res.url, sizeof j->res.url, "%s", final_url);
    if (j->save_fd < 0 && r->status < 400) {     // an error page is shown, whatever its type
        char type[64], cs[8];
        web_content_type(j->res.content_type, type, sizeof type, cs, sizeof cs);
        if (web_kind_of(type, "", 0) == WEB_OTHER) {
            j->res.download = true;
            return 1;                   // the UI asks where to save it, then loads again
        }
    }
    return 0;
}

static int on_body(void *user, const char *buf, size_t n)
{
    web_job *j = user;
    if (j->save_fd >= 0) {
        while (n > 0) {
            ssize_t w = write(j->save_fd, buf, n);
            if (w < 0 && errno == EINTR)
                continue;
            if (w <= 0)
                return -1;              // errno stays for http_run's report
            buf += w;
            n -= (size_t)w;
            j->res.body_len += (size_t)w;
            j->bytes = j->res.body_len;
        }
        return 0;
    }
    if (j->res.body_len + n > WEB_BODY_MAX) {
        j->too_big = 1;
        return -1;
    }
    if (j->res.body_len + n + 1 > j->cap) {
        size_t cap = j->cap != 0 ? j->cap : 8192;
        while (cap < j->res.body_len + n + 1)
            cap *= 2;
        char *p = realloc(j->res.body, cap);
        if (p == NULL)
            return -1;
        j->res.body = p;
        j->cap = cap;
    }
    memcpy(j->res.body + j->res.body_len, buf, n);
    j->res.body_len += n;
    j->res.body[j->res.body_len] = '\0';
    j->bytes = j->res.body_len;
    return 0;
}

static int run(void *arg)
{
    web_job *j = arg;
    http_req rq = { .method = j->post != NULL ? "POST" : "GET", .url = j->url, .max_redirects = 10,
                    .body = j->post, .body_len = j->post_len,
                    .content_type = j->post != NULL ? "application/x-www-form-urlencoded" : NULL,
                    .jar = j->jar, .cancel_fd = j->cancel[0], .on_line = on_line, .on_headers = on_headers,
                    .on_body = on_body, .user = j };
    char why[sizeof j->res.msg];
    why[0] = '\0';
    if (http_run(&rq, why, sizeof why) != 0) {
        j->res.err = errno != 0 ? errno : EIO;
        if (j->too_big) {
            j->res.err = EFBIG;
            snprintf(j->res.msg, sizeof j->res.msg, "page too large (over %u MB)", WEB_BODY_MAX >> 20);
        } else if (why[0] != '\0') {
            snprintf(j->res.msg, sizeof j->res.msg, "%s", why);
        } else {
            snprintf(j->res.msg, sizeof j->res.msg, "%s", strerror(j->res.err));
        }
    }
    if (j->save_fd >= 0) {
        int e = j->res.err;
        if (close(j->save_fd) < 0 && e == 0) {      // a full card shows up here
            e = errno;
            j->res.err = e;
            snprintf(j->res.msg, sizeof j->res.msg, "writing the file: %s", strerror(e));
        }
        j->save_fd = -1;
        if (e != 0)
            unlink(j->path);
        else
            j->res.saved = true;
    }
    char one = 1;
    ssize_t w = write(j->done[1], &one, 1);   // nobody to tell if the pipe is gone
    (void)w;
    return 0;
}

static void close_fds(web_job *j)
{
    close(j->cancel[0]);
    close(j->cancel[1]);
    close(j->done[0]);
    close(j->done[1]);
}

web_job *web_job_start(const web_req *rq)
{
    web_job *j = calloc(1, sizeof *j);
    if (j == NULL)
        return NULL;
    j->save_fd = -1;
    j->jar = rq->jar;
    snprintf(j->url, sizeof j->url, "%s", rq->url);
    snprintf(j->res.url, sizeof j->res.url, "%s", rq->url);
    if (rq->body != NULL) {
        j->post = malloc(rq->body_len + 1);
        if (j->post == NULL)
            goto fail_alloc;
        memcpy(j->post, rq->body, rq->body_len);
        j->post[rq->body_len] = '\0';
        j->post_len = rq->body_len;
    }
    if (rq->save_path != NULL) {
        snprintf(j->path, sizeof j->path, "%s", rq->save_path);
        j->save_fd = open(j->path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (j->save_fd < 0)
            goto fail_alloc;
    }
    if (pipe(j->cancel) < 0)
        goto fail_alloc;
    if (pipe(j->done) < 0) {
        close(j->cancel[0]);
        close(j->cancel[1]);
        goto fail_alloc;
    }
    if (thrd_create(&j->thread, run, j) != thrd_success) {
        close_fds(j);
        errno = EAGAIN;
        goto fail_alloc;
    }
    return j;
fail_alloc: {
    int e = errno;
    if (j->save_fd >= 0) {
        close(j->save_fd);
        unlink(j->path);
    }
    free(j->post);
    free(j);
    errno = e;
    return NULL;
}
}

int web_job_fd(const web_job *j)
{
    return j->done[0];
}

size_t web_job_bytes(const web_job *j)
{
    return j->bytes;
}

void web_job_finish(web_job *j, web_result *res)
{
    thrd_join(j->thread, NULL);
    *res = j->res;
    close_fds(j);
    free(j->post);
    free(j);
}

void web_job_cancel(web_job *j)
{
    char one = 1;
    ssize_t w = write(j->cancel[1], &one, 1);   // the thread may have ended already
    (void)w;
    thrd_join(j->thread, NULL);
    free(j->res.body);
    close_fds(j);
    free(j->post);
    free(j);
}

void web_result_free(web_result *res)
{
    free(res->body);
    res->body = NULL;
    res->body_len = 0;
}
