// web_load.c: see web_load.h.
#include "web_load.h"

#include <errno.h>
#include <fcntl.h>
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
    if (!redirecting) {
        j->res.status = r->status;
        snprintf(j->res.url, sizeof j->res.url, "%s", final_url);
    }
    return 0;
}

static int on_body(void *user, const char *buf, size_t n)
{
    web_job *j = user;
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
    http_req rq = { .method = "GET", .url = j->url, .max_redirects = 10,
                    .cancel_fd = j->cancel[0], .on_line = on_line, .on_headers = on_headers,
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

web_job *web_job_start(const char *url)
{
    web_job *j = calloc(1, sizeof *j);
    if (j == NULL)
        return NULL;
    snprintf(j->url, sizeof j->url, "%s", url);
    snprintf(j->res.url, sizeof j->res.url, "%s", url);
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
    free(j);
}

void web_result_free(web_result *res)
{
    free(res->body);
    res->body = NULL;
    res->body_len = 0;
}
