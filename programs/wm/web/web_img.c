// web_img.c: see web_img.h.
#include "web_img.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <image.h>

#include "ui.h"
#include "web_load.h"
#include "web_util.h"

#define JOBS 2      // pictures in flight (the pool keeps two connections)

typedef struct {
    int index, max_w, max_h;
    char *url;
} item;

typedef struct {
    web_img *m;
    web_job *job;
    int watch;
    item it;
} slot;

struct web_img {
    ui_widget *view;
    http_pool *pool;
    web_cache *cache;
    void (*status)(const char *text);
    char base[WEB_URL_MAX];
    bool enabled, settled, reported;
    item queue[WEB_IMG_MAX];
    int head, tail;                 // queue[head..tail) waits
    slot slots[JOBS];
    int asked, ok, failed, cached, done;
    long long t0;
};

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

web_img *web_img_new(ui_widget *view, http_pool *pool, web_cache *cache, void (*status)(const char *text))
{
    web_img *m = calloc(1, sizeof *m);
    if (m == NULL)
        return NULL;
    m->view = view;
    m->pool = pool;
    m->cache = cache;
    m->status = status;
    return m;
}

static int active(const web_img *m)
{
    int n = 0;
    for (int i = 0; i < JOBS; i++)
        n += m->slots[i].job != NULL;
    return n;
}

static void cancel_all(web_img *m)
{
    for (int i = 0; i < JOBS; i++) {
        slot *s = &m->slots[i];
        if (s->job == NULL)
            continue;
        ui_unwatch_fd(s->watch);
        web_job_cancel(s->job);
        free(s->it.url);
        s->job = NULL;
    }
    for (; m->head < m->tail; m->head++)
        free(m->queue[m->head].url);
    m->head = m->tail = 0;
}

void web_img_free(web_img *m)
{
    if (m == NULL)
        return;
    cancel_all(m);
    free(m);
}

void web_img_page(web_img *m, const char *base, bool enabled)
{
    cancel_all(m);
    snprintf(m->base, sizeof m->base, "%s", base);
    m->enabled = enabled;
    m->settled = m->reported = false;
    m->asked = m->ok = m->failed = m->cached = m->done = 0;
    m->t0 = now_ms();
}

static void progress(web_img *m)
{
    if (m->status == NULL)
        return;
    char text[48];
    snprintf(text, sizeof text, "Images %d/%d", m->done, m->asked);
    m->status(text);
}

// The summary, once, when every picture of the page has been answered.
static void maybe_report(web_img *m)
{
    if (!m->settled || m->reported || m->asked == 0 || m->head != m->tail || active(m) != 0)
        return;
    m->reported = true;
    fprintf(stderr, "web: images %s %d ok, %d failed, %d cached in %dms\n", m->base, m->ok, m->failed,
            m->cached, (int)(now_ms() - m->t0));
    if (m->status != NULL) {
        char text[64];
        snprintf(text, sizeof text, m->failed != 0 ? "Images: %d of %d shown" : "Images: %d shown", m->ok,
                 m->asked);
        m->status(text);
    }
}

static void answer_failed(web_img *m, int index)
{
    ui_view_image_failed(m->view, index);
    m->failed++;
    m->done++;
}

static void on_job(int fd, short revents, void *user);
static void start_more(web_img *m);

// A request after the layout (the view asks for a picture only when it comes near the screen, so
// scrolling makes them): nobody else would start it, as web_img_settled has already run. The
// summary line is written again when this batch is done.
static void late_request(web_img *m)
{
    m->reported = false;
    start_more(m);
    progress(m);
}

void web_img_request(web_img *m, const ui_view_image_req *r)
{
    if (!m->enabled) {
        ui_view_image_failed(m->view, r->index);
        return;
    }
    m->asked++;
    char url[WEB_URL_MAX], frag[8];
    if (r->src[0] == '\0' || web_resolve(m->base, r->src, url, sizeof url, frag, sizeof frag) < 0
        || strncmp(url, "http", 4) != 0) {      // data: and the like (web_resolve refuses most)
        answer_failed(m, r->index);
        return;
    }
    size_t n = 0;
    const void *fvb = web_cache_get(m->cache, url, r->max_w, r->max_h, &n);
    if (fvb != NULL) {
        if (ui_view_set_image(m->view, r->index, fvb, n) < 0) {
            answer_failed(m, r->index);
            return;
        }
        m->cached++;
        m->ok++;
        m->done++;
        return;
    }
    if (m->tail >= WEB_IMG_MAX) {
        answer_failed(m, r->index);
        return;
    }
    char *copy = strdup(url);
    if (copy == NULL) {
        answer_failed(m, r->index);
        return;
    }
    m->queue[m->tail++] = (item){ .index = r->index, .max_w = r->max_w, .max_h = r->max_h, .url = copy };
    if (m->settled)
        late_request(m);
}

static void start_more(web_img *m)
{
    while (m->head < m->tail && active(m) < JOBS) {
        slot *s = NULL;
        for (int i = 0; i < JOBS && s == NULL; i++)
            if (m->slots[i].job == NULL)
                s = &m->slots[i];
        item it = m->queue[m->head++];
        // No cookie jar: it is not thread-safe and the page's own job may use it (17.5d).
        web_req rq = { .url = it.url, .pool = m->pool, .max_body = WEB_IMG_BYTES, .any_type = true };
        web_job *j = web_job_start(&rq);
        if (j == NULL) {
            fprintf(stderr, "web: image %s: %s\n", it.url, strerror(errno));
            answer_failed(m, it.index);
            free(it.url);
            continue;
        }
        s->m = m;
        s->job = j;
        s->it = it;
        s->watch = ui_watch_fd(web_job_fd(j), POLLIN, on_job, s);
    }
}

// Converts the downloaded file for its box and hands it to the view. true: shown.
static bool show(web_img *m, const item *it, const web_result *res)
{
    if (res->err != 0 || res->status >= 400 || res->body == NULL || res->body_len == 0) {
        fprintf(stderr, "web: image %s: %s\n", it->url,
                res->err != 0 ? res->msg : "no picture in the answer");
        return false;
    }
    void *fvb = NULL;
    size_t n = 0;
    if (img_convert(res->body, res->body_len, it->max_w, it->max_h, ui_color(UI_COLOR_FIELD), IMG_DITHER_FS,
                    &fvb, &n, NULL, NULL) < 0) {
        fprintf(stderr, "web: image %s: can't convert (%s)\n", it->url, strerror(errno));
        return false;
    }
    bool ok = ui_view_set_image(m->view, it->index, fvb, n) == 0;
    if (ok)
        web_cache_put(m->cache, it->url, it->max_w, it->max_h, fvb, n);     // too big or no memory: not kept
    free(fvb);
    return ok;
}

static void on_job(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    slot *s = user;
    web_img *m = s->m;
    web_result res;
    ui_unwatch_fd(s->watch);
    web_job_finish(s->job, &res);
    item it = s->it;
    s->job = NULL;
    if (show(m, &it, &res)) {
        m->ok++;
        m->done++;
    } else {
        answer_failed(m, it.index);
    }
    web_result_free(&res);
    free(it.url);
    progress(m);
    start_more(m);
    maybe_report(m);
}

void web_img_settled(web_img *m)
{
    m->settled = true;
    start_more(m);
    if (m->asked > 0 && m->head == m->tail && active(m) == 0)
        maybe_report(m);
    else
        progress(m);
}
