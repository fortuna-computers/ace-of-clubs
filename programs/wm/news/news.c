// news: the Guardian's headlines and articles (task 17.16b), through the Guardian Open Platform
// API. Three panes under a search box: the sections, the headlines of the selected section (or
// of a search) and the selected article in a document view. Each request runs on a worker
// thread (news_job.h), one at a time, so the window never freezes. Behavior:
// doc/user/apps/gui/news.md.
//
//   news
#include <ace/config.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "image.h"
#include "news_api.h"
#include "news_job.h"
#include "news_page.h"
#include "rss_images.h"
#include "ui.h"
#include "ui_view.h"
#include "url.h"

#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/news.md"
#define WEB_PROG "/sys/wm/web"
#define KEY_URL "https://open-platform.theguardian.com/access/"
#define WIN_W 720
#define WIN_H 460
#define TB_H 30
#define SECTIONS_W 120
#define HEADS_H 150
#define TIME_W 56
#define KEY_MAX 128
#define QUERY_MAX 256
#define URL_MAX 1024
#define CACHE_N 20
#define IMAGE_MAX NEWS_MAX_ANSWER   // a picture file: the same cap as an answer
#define MORE_ROW (-1)   // the data of the "More..." row

#define HID_ESC 0x29
#define HID_F5 0x3E

enum { M_REFRESH = 1, M_STOP, M_KEY, M_QUIT, M_OPEN, M_COPYLINK, M_HELP, M_THEME };
typedef enum { JK_LIST, JK_ARTICLE } job_kind;

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *root, *search, *go, *hsplit, *vsplit, *seclist, *headlist, *view, *status;
    int status_h;
    char key[KEY_MAX];
    const char *base;              // NEWS_API_URL, or NULL: the Guardian
    int sec;                       // the selected section
    char query[QUERY_MAX];         // the search being shown, "" when it is the section
    news_list heads;               // the headlines of the list on screen
    news_article cache[CACHE_N];   // the last articles, oldest replaced first
    int cache_next;
    char art_url[URL_MAX];         // the page's own URL: the base of its relative links
    // The pictures of the article on screen (17.16c): the queue and cache are rss_images', the
    // fetch one more news_job, one at a time, after the request that is not a picture.
    rss_images *imgs;
    news_job *ijob;
    int imsg_fd, iwatch_id;
    // The request running, if any.
    news_job *job;
    int msg_fd, watch_id;
    job_kind kind;
    bool append;                   // a list request that adds to the list (More...)
    char label[160];               // what the status line calls it
    char path[URL_MAX];            // its path, without the key (log lines)
    struct timespec start;
} app;

// ---- Small helpers ------------------------------------------------------------------------------

static void status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void status(const char *fmt, ...)
{
    char text[URL_MAX + 64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

static long ms_since(const struct timespec *t0)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0->tv_sec) * 1000 + (t.tv_nsec - t0->tv_nsec) / 1000000;
}

// Children are not waited for: a timer reaps them (as gopherwin does).
static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

// Start argv[0] in a process group of its own. 0, or the error.
static int spawn(char *const argv[])
{
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int err = posix_spawn(&pid, argv[0], NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    return err;
}

// The path and query of url without the api-key parameter: the key is never logged.
static void log_path(const char *url, char *out, size_t size)
{
    const char *p = strstr(url, "://");
    p = p != NULL ? strchr(p + 3, '/') : NULL;
    snprintf(out, size, "%s", p != NULL ? p : url);
    char *k = strstr(out, "api-key=");
    if (k == NULL)
        return;
    char *end = strchr(k, '&');
    if (end != NULL)
        memmove(k, end + 1, strlen(end + 1) + 1);          // "...?api-key=K&x" -> "...?x"
    else if (k > out && (k[-1] == '&' || k[-1] == '?'))
        k[-1] = '\0';                                       // the key was the last parameter
    else
        *k = '\0';
}

// ---- Menus --------------------------------------------------------------------------------------

static int head_selected(void)
{
    int row = ui_list_selected(app.headlist);
    if (row < 0)
        return -1;
    intptr_t k = ui_list_data(app.headlist, row);
    return k >= 0 && k < app.heads.n ? (int)k : -1;
}

static void send_menu(void)
{
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    unsigned art = head_selected() >= 0 ? 0 : WM_MENU_DISABLED;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "News" },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 1, 0, M_KEY, 0, 0, "API Key..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Article" },
        { 1, art, M_OPEN, 0, 0, "Open in Browser" },
        { 1, art, M_COPYLINK, 0, 0, "Copy Link" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "News Help" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// ---- The API key --------------------------------------------------------------------------------

static void load_key(void)
{
    if (ace_config_get("news", "api_key", "", app.key, sizeof app.key) != 0)
        app.key[0] = '\0';
}

static void key_box(void)
{
    ui_message_box_run(app.win, "News",
                       "The Guardian needs an API key. Get a free one at\n" KEY_URL "\n"
                       "and set it with News > API Key... or `config set news.api_key KEY`.",
                       UI_MB_OK | UI_MB_INFO);
}

// News > API Key...: ask for the key, save it in the settings and fetch again.
static void request_list(int page, bool append);
static void ask_key(void)
{
    char buf[KEY_MAX];
    if (ui_input_box_run(app.win, "API Key", "The Guardian API key:", app.key, 0, buf, sizeof buf) != UI_ID_OK)
        return;
    char *s = buf;
    while (*s == ' ')
        s++;
    size_t n = strlen(s);
    while (n > 0 && s[n - 1] == ' ')
        s[--n] = '\0';
    if (n == 0)
        return;
    if (ace_config_set("news", "api_key", s) != 0) {
        char msg[200];
        snprintf(msg, sizeof msg, "Can't save the key: %s", strerror(errno));
        ui_message_box_run(app.win, "API Key", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    snprintf(app.key, sizeof app.key, "%s", s);
    request_list(1, false);
}

// ---- Article cache ------------------------------------------------------------------------------

static const news_article *cache_find(const char *id)
{
    for (int i = 0; i < CACHE_N; i++)
        if (app.cache[i].id != NULL && strcmp(app.cache[i].id, id) == 0)
            return &app.cache[i];
    return NULL;
}

// Keep a (moved in: the cache owns its strings now), dropping the oldest.
static const news_article *cache_put(news_article *a)
{
    news_article *slot = &app.cache[app.cache_next];
    app.cache_next = (app.cache_next + 1) % CACHE_N;
    news_article_free(slot);
    *slot = *a;
    memset(a, 0, sizeof *a);
    return slot;
}

static void images_drop(void);
static void images_pump(void);
static void show_article(const news_article *a)
{
    size_t n = 0;
    char *html = news_page_html(a, &n);
    if (html == NULL) {
        status("Can't show the article: %s", strerror(errno));
        return;
    }
    images_drop();   // the old page's pictures
    snprintf(app.art_url, sizeof app.art_url, "%s", a->url);
    if (ui_view_set_html(app.view, html, n, "UTF-8") < 0)
        status("Can't show the article: %s", strerror(errno));
    ui_view_set_scroll(app.view, 0);
    free(html);
}

// ---- The headlines ------------------------------------------------------------------------------

// The time column: HH:MM for today, else "19 Dec".
static void time_text(time_t t, char *out, size_t size)
{
    out[0] = '\0';
    struct tm tm, now;
    time_t n = time(NULL);
    if (t == 0 || localtime_r(&t, &tm) == NULL || localtime_r(&n, &now) == NULL)
        return;
    bool today = tm.tm_year == now.tm_year && tm.tm_yday == now.tm_yday;
    strftime(out, size, today ? "%H:%M" : "%d %b", &tm);
}

// Add rows for heads from..n-1, then the "More..." row when the API has more pages.
static void add_rows(int from)
{
    for (int k = from; k < app.heads.n; k++) {
        char row[1024], when[16];
        time_text(app.heads.v[k].date, when, sizeof when);
        snprintf(row, sizeof row, "%s\t%s", when, app.heads.v[k].title);
        if (ui_list_add(app.headlist, row, k) < 0)
            return;
    }
    if (app.heads.page < app.heads.pages)
        ui_list_add(app.headlist, "\tMore...", MORE_ROW);
}

// A page of headlines arrived: it replaces the list, or (More...) joins it. Takes *page.
static int take_list(news_list *page, bool append)
{
    if (!append) {
        news_list_free(&app.heads);
        app.heads = *page;
        memset(page, 0, sizeof *page);
        ui_list_clear(app.headlist);
        add_rows(0);
        return 0;
    }
    news_head *v = realloc(app.heads.v, (size_t)(app.heads.n + page->n + 1) * sizeof *v);
    if (v == NULL)
        return -1;
    int from = app.heads.n;
    memcpy(v + from, page->v, (size_t)page->n * sizeof *v);
    app.heads.v = v;
    app.heads.n += page->n;
    app.heads.page = page->page;
    app.heads.pages = page->pages;
    free(page->v);
    memset(page, 0, sizeof *page);
    int last = ui_list_count(app.headlist) - 1;
    if (last >= 0 && ui_list_data(app.headlist, last) == MORE_ROW)
        ui_list_remove(app.headlist, last);
    add_rows(from);
    return 0;
}

// ---- Requests -----------------------------------------------------------------------------------

static void on_msg(int fd, short revents, void *user);

// Wait for the job's last message and finish it (the arguments as news_job_finish).
static nj_kind end_job(char **body, size_t *len, int *st, char *err, size_t err_size, nj_kind last)
{
    nj_msg m = { last, 0 };
    while (m.kind == NJ_PROGRESS)
        if (read(app.msg_fd, &m, sizeof m) != (ssize_t)sizeof m)
            m.kind = NJ_FAILED;   // the pipe broke: the join still waits for the thread
    ui_unwatch_fd(app.watch_id);
    news_job_finish(app.job, body, len, st, err, err_size);
    app.job = NULL;
    app.watch_id = -1;
    return m.kind;
}

// Stop the request running, if any, and forget its answer.
static void drop_job(void)
{
    if (app.job == NULL)
        return;
    news_job_cancel(app.job);
    end_job(NULL, NULL, NULL, NULL, 0, NJ_PROGRESS);
}

static void start_job(char *url, job_kind kind, bool append, const char *label)
{
    drop_job();
    if (url == NULL) {
        status("Can't build the request: %s", strerror(errno));
        send_menu();
        return;
    }
    log_path(url, app.path, sizeof app.path);
    app.job = news_job_start(url, &app.msg_fd);
    int err = errno;   // free and fprintf may change it
    free(url);
    if (app.job == NULL) {
        fprintf(stderr, "news: %s: %s\n", app.path, strerror(err));
        status("Can't start the request: %s", strerror(err));
        send_menu();
        return;
    }
    app.kind = kind;
    app.append = append;
    snprintf(app.label, sizeof app.label, "%s", label);
    clock_gettime(CLOCK_MONOTONIC, &app.start);
    app.watch_id = ui_watch_fd(app.msg_fd, POLLIN, on_msg, NULL);
    status("Loading %s...", app.label);
    send_menu();
}

// Fetch a page of the current section or search.
static void request_list(int page, bool append)
{
    if (app.key[0] == '\0') {
        status("No API key: choose News > API Key...");
        return;
    }
    char label[160];
    if (app.query[0] != '\0')
        snprintf(label, sizeof label, "search \"%.100s\"", app.query);
    else
        snprintf(label, sizeof label, "%s", news_sections[app.sec].name);
    char *url = news_url_list(app.base, app.key, app.query[0] != '\0' ? NULL : news_sections[app.sec].id,
                              app.query[0] != '\0' ? app.query : NULL, page);
    start_job(url, JK_LIST, append, label);
}

// The article id: from the cache, or fetched; label is what the status line calls it.
static void open_article(const char *id, const char *label)
{
    const news_article *a = cache_find(id);
    if (a != NULL) {
        drop_job();
        show_article(a);
        status("%s", label);
        return;
    }
    start_job(news_url_article(app.base, app.key, id), JK_ARTICLE, false, label);
}

// The answer to the request, its HTTP status and body (NUL-ended).
static void handle_answer(const char *body, size_t len, int st, size_t total, long ms)
{
    char err[160] = "";
    if (st == 401 || st == 403) {
        status("The Guardian rejected the API key (HTTP %d)", st);
        key_box();
        return;
    }
    if (st == 429) {
        status("Rate limit reached (the `test` key is shared; set your own key)");
        return;
    }
    if (app.kind == JK_LIST) {
        news_list page = { 0 };
        if (news_parse_list(body, len, &page, err, sizeof err) != 0) {
            fprintf(stderr, "news: %s: %s\n", app.path, err);
            if (st != 200)
                status("HTTP %d: %s", st, err);
            else
                status("%s", err);
            return;
        }
        if (take_list(&page, app.append) != 0) {
            news_list_free(&page);
            status("Out of memory");
            return;
        }
        status("%d headline%s, %zu KB, %.1f s", app.heads.n, app.heads.n == 1 ? "" : "s", (total + 1023) / 1024,
               (double)ms / 1000.0);
    } else {
        news_article a = { 0 };
        if (news_parse_article(body, len, &a, err, sizeof err) != 0) {
            fprintf(stderr, "news: %s: %s\n", app.path, err);
            status("%s", err);
            return;
        }
        const news_article *c = cache_put(&a);
        show_article(c);
        status("%s, %zu KB, %.1f s", app.label, (total + 1023) / 1024, (double)ms / 1000.0);
    }
}

static void on_msg(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    nj_msg m;
    if (read(app.msg_fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = NJ_FAILED;
    if (m.kind == NJ_PROGRESS) {
        status("Loading %s... %zu KB", app.label, m.total / 1024);
        return;
    }
    char *body = NULL, err[256] = "";
    size_t len = 0;
    int st = 0;
    long ms = ms_since(&app.start);
    nj_kind kind = end_job(&body, &len, &st, err, sizeof err, m.kind);
    if (kind == NJ_DONE && body != NULL) {
        fprintf(stderr, "news: GET %s: %d, %zu bytes, %ld ms\n", app.path, st, len, ms);
        handle_answer(body, len, st, len, ms);
    } else if (kind == NJ_CANCELLED) {
        status("Stopped");
    } else {
        fprintf(stderr, "news: %s: %s\n", app.path, err);
        status("%s: %.160s", app.label, err);
    }
    free(body);
    send_menu();
    images_pump();   // the pictures wait for the request that was running
}

// ---- Pictures -----------------------------------------------------------------------------------

static void on_imsg(int fd, short revents, void *user);

static void images_status(void)
{
    int done, total;
    if (rss_images_progress(app.imgs, &done, &total))
        status("Images %d/%d", done, total);
}

// Wait for the picture job's last message and finish it (the arguments as news_job_finish).
static nj_kind end_ijob(char **body, size_t *len, int *st, char *err, size_t err_size, nj_kind last)
{
    nj_msg m = { last, 0 };
    while (m.kind == NJ_PROGRESS)
        if (read(app.imsg_fd, &m, sizeof m) != (ssize_t)sizeof m)
            m.kind = NJ_FAILED;
    ui_unwatch_fd(app.iwatch_id);
    news_job_finish(app.ijob, body, len, st, err, err_size);
    app.ijob = NULL;
    app.iwatch_id = -1;
    return m.kind;
}

// Forget the page's pictures: stop the fetch in flight and empty the queue.
static void images_drop(void)
{
    if (app.ijob != NULL) {
        news_job_cancel(app.ijob);
        end_ijob(NULL, NULL, NULL, NULL, 0, NJ_PROGRESS);
    }
    rss_images_reset(app.imgs);
}

// Start the next queued picture, unless a job runs. A picture that can't even start fails here.
static void images_pump(void)
{
    ri_req r;
    while (app.ijob == NULL && app.job == NULL && rss_images_next(app.imgs, &r)) {
        app.ijob = news_job_start(r.url, &app.imsg_fd);
        if (app.ijob != NULL) {
            app.iwatch_id = ui_watch_fd(app.imsg_fd, POLLIN, on_imsg, NULL);
            images_status();
            return;
        }
        fprintf(stderr, "news: image %s: %s\n", r.url, strerror(errno));
        ui_view_image_failed(app.view, r.index);
        rss_images_done(app.imgs, false);
    }
}

// A picture's job ended: hand it to the view to convert on its worker, then start the next download.
// The view finished a picture given to ui_view_set_image_data: cache it when it was shown.
static void on_image_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_view_image_done *d = arg;
    rss_images_converted(app.imgs, d->index, d->fvb, d->n);
    images_status();
}

static void on_imsg(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    nj_msg m;
    if (read(app.imsg_fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = NJ_FAILED;
    if (m.kind == NJ_PROGRESS)
        return;
    const ri_req *r = rss_images_running(app.imgs);
    int index = r != NULL ? r->index : -1;
    char url[URL_MAX] = "";
    if (r != NULL)
        snprintf(url, sizeof url, "%s", r->url);
    char *data = NULL, err[256] = "";
    size_t len = 0;
    int st = 0;
    nj_kind kind = end_ijob(&data, &len, &st, err, sizeof err, m.kind);
    bool converting = false;
    if (kind != NJ_DONE || data == NULL) {
        if (err[0] == '\0')
            snprintf(err, sizeof err, "failed");
    } else if (st != 200) {
        snprintf(err, sizeof err, "HTTP %d", st);
    } else if (ui_view_set_image_data(app.view, index, data, len) < 0) {
        snprintf(err, sizeof err, "can't show it: %s", strerror(errno));
    } else {
        converting = true;   // UI_IMAGE_DONE says how it went
        fprintf(stderr, "news: image %s: %d, %zu bytes\n", url, st, len);
    }
    free(data);
    if (!converting) {
        fprintf(stderr, "news: image %s: %s\n", url, err);
        ui_view_image_failed(app.view, index);
    }
    rss_images_done(app.imgs, converting);
    images_status();
    images_pump();
}

// The view wants a picture of the article: from the cache, or queued for the picture job.
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_view_image_req *r = arg;
    const void *fvb = NULL;
    size_t n = 0;
    const char *why = "";
    ri_result res = rss_images_request(app.imgs, r->index, app.art_url, r->src, r->max_w, r->max_h, &fvb, &n, &why);
    if (res == RI_QUEUED) {
        images_pump();
        return;
    }
    if (res == RI_HIT && ui_view_set_image(w, r->index, fvb, n) == 0)
        return;
    if (res == RI_FAIL)
        fprintf(stderr, "news: image %s: %s\n", r->src, why);
    ui_view_image_failed(w, r->index);
}

// ---- Links --------------------------------------------------------------------------------------

// target as an absolute URL in abs: itself when it is one, else resolved against base_text.
static bool resolve_link(const char *target, const char *base_text, char *abs, size_t size)
{
    if (strncmp(target, "http://", 7) == 0 || strncmp(target, "https://", 8) == 0) {
        snprintf(abs, size, "%s", target);
        return true;
    }
    url_t base, out;
    return target[0] != '#' && base_text != NULL && base_text[0] != '\0' && url_parse(base_text, &base) == URL_OK
           && url_resolve(&base, target, &out) == 0 && url_format(&out, abs, size) == 0;
}

// Open target (an absolute http(s) URL, or relative to base_text) in the browser.
static void open_link(const char *target, const char *base_text)
{
    char abs[URL_MAX];
    if (!resolve_link(target, base_text, abs, sizeof abs)) {
        status("Can't open %s", target);
        return;
    }
    if (access(WEB_PROG, X_OK) != 0) {
        status("No web browser installed (%s)", WEB_PROG);
        return;
    }
    char *argv[] = { WEB_PROG, abs, NULL };
    int err = spawn(argv);
    if (err != 0)
        status("Can't start %s: %s", WEB_PROG, strerror(err));
}

// The selected headline's page, else the article on screen.
static const char *article_link(void)
{
    int k = head_selected();
    if (k >= 0 && app.heads.v[k].url[0] != '\0')
        return app.heads.v[k].url;
    return app.art_url[0] != '\0' ? app.art_url : NULL;
}

// ---- Events -------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const char *target = ((const ui_view_link *)arg)->target;
    // A link to another Guardian article opens here, not in the browser (17.16c).
    char abs[URL_MAX];
    if (resolve_link(target, app.art_url, abs, sizeof abs)) {
        char *id = news_id_from_url(abs);
        if (id != NULL) {
            open_article(id, id);
            free(id);
            send_menu();
            return;
        }
    }
    open_link(target, app.art_url);
}

static void select_section(int i)
{
    app.sec = i;
    app.query[0] = '\0';
    ui_widget_set_text(app.search, "");
    request_list(1, false);
}

static void on_sections(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int i = ui_list_selected(app.seclist);
    if (i >= 0)
        select_section(i);
}

static void on_heads(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int row = ui_list_selected(app.headlist);
    if (row >= 0 && ui_list_data(app.headlist, row) == MORE_ROW) {
        request_list(app.heads.page + 1, true);
        return;
    }
    int k = head_selected();
    if (k >= 0) {
        open_article(app.heads.v[k].id, app.heads.v[k].title);
    }
    send_menu();
}

static void on_head_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    const char *link = article_link();
    if (link != NULL && head_selected() >= 0)
        open_link(link, NULL);
}

// Enter in the search box, or the Search button: an empty box goes back to the section.
static void do_search(void)
{
    const char *text = ui_widget_text(app.search);
    while (*text == ' ')
        text++;
    snprintf(app.query, sizeof app.query, "%s", text);
    size_t n = strlen(app.query);
    while (n > 0 && app.query[n - 1] == ' ')
        app.query[--n] = '\0';
    request_list(1, false);
}

static void on_search(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    do_search();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_REFRESH: request_list(1, false); break;
    case M_STOP:
        if (app.job != NULL)
            news_job_cancel(app.job);   // NJ_CANCELLED follows
        break;
    case M_KEY: ask_key(); break;
    case M_QUIT: ui_quit(); break;
    case M_OPEN: {
        const char *link = article_link();
        if (link != NULL)
            open_link(link, NULL);
        break;
    }
    case M_COPYLINK: {
        const char *link = article_link();
        if (link != NULL)
            ui_clip_set_text(link, strlen(link));
        break;
    }
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "news", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.view, &t);
        break;
    }
    case M_HELP: {
        char *argv[] = { HELP_PROG, HELP_PAGE, NULL };
        int err = spawn(argv);
        if (err != 0)
            status("Can't start %s: %s", argv[0], strerror(err));
        break;
    }
    default: break;
    }
}

// ---- Layout -------------------------------------------------------------------------------------

static void layout_panes(void)
{
    static bool busy;   // moving vsplit makes it report its own layout
    if (busy)
        return;
    busy = true;
    int w, h;
    ui_widget_rect(ui_split_pane(app.hsplit, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.seclist, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.hsplit, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.vsplit, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.vsplit, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.headlist, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.vsplit, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.view, 0, 0, w, h);
    busy = false;
}

static void on_split(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    layout_panes();
}

static void layout(int w, int h)
{
    ui_widget_move(app.root, 0, 0, w, h);
    ui_widget_move(app.go, w - 4 - 70, 3, 70, 24);
    ui_widget_move(app.search, 4, 4, w - 4 - 70 - 8 > 40 ? w - 4 - 70 - 8 : 40, 22);
    int sh = h - TB_H - app.status_h;
    ui_widget_move(app.hsplit, 0, TB_H, w, sh > 60 ? sh : 60);   // UI_SPLIT_LAYOUT follows
    ui_widget_move(app.status, 4, h - app.status_h + 2, w > 12 ? w - 8 : 4, app.status_h - 3);
    layout_panes();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

// ---- Start --------------------------------------------------------------------------------------

static bool build(void)
{
    int w = WIN_W, h = WIN_H;
    const wm_info *scr = wm_screen();
    if (scr != NULL) {
        if (w > scr->width - 16)
            w = scr->width - 16;
        if (h > scr->height - 64)
            h = scr->height - 64;
    }
    app.win = ui_window_new("News", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.root = ui_widget_new(app.win, ui_default_proc, 0, 0, w, h, 0);
    if (app.root == NULL)
        return false;
    app.search = ui_field_new(app.root, 0, 0, 1, 0);
    app.go = ui_button_new(app.root, 0, 0, 1, 1, "Search");
    app.hsplit = ui_split_new(app.root, 0, TB_H, w, h - TB_H, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.search == NULL || app.go == NULL || app.hsplit == NULL || app.status == NULL)
        return false;
    app.vsplit = ui_split_new(ui_split_pane(app.hsplit, 1), 0, 0, 100, 100, UI_SPLIT_TOP_BOTTOM);
    app.seclist = ui_list_new(ui_split_pane(app.hsplit, 0), 0, 0, SECTIONS_W, 100, 0);
    if (app.vsplit == NULL || app.seclist == NULL)
        return false;
    app.headlist = ui_list_new(ui_split_pane(app.vsplit, 0), 0, 0, 100, HEADS_H, 0);
    app.view = ui_view_new(ui_split_pane(app.vsplit, 1), 0, 0, 100, 100, 0);
    if (app.headlist == NULL || app.view == NULL)
        return false;
    ui_text_theme theme;
    ui_theme_for("news", "light", &theme);
    ui_view_set_theme(app.view, &theme);
    const ui_list_column cols[] = { { "Time", TIME_W, UI_ALIGN_LEFT }, { "Headline", 0, UI_ALIGN_LEFT } };
    ui_list_set_columns(app.headlist, cols, 2);
    for (int i = 0; i < news_section_count; i++)
        ui_list_add(app.seclist, news_sections[i].name, i);
    ui_split_set_min(app.hsplit, 60, 160);
    ui_split_set_size(app.hsplit, SECTIONS_W);
    ui_split_set_min(app.vsplit, 48, 60);
    ui_split_set_size(app.vsplit, HEADS_H);
    app.status_h = ui_font_height(app.win) + 6;
    ui_on(app.seclist, UI_CHANGED, on_sections, NULL);
    ui_on(app.headlist, UI_CHANGED, on_heads, NULL);
    ui_on(app.headlist, UI_ACTIVATE, on_head_activate, NULL);
    ui_on(app.search, UI_ACTIVATE, on_search, NULL);
    ui_on(app.go, UI_CLICKED, on_search, NULL);
    ui_on(app.view, UI_LINK, on_link, NULL);
    ui_on(app.view, UI_IMAGE, on_image, NULL);
    ui_on(app.view, UI_IMAGE_DONE, on_image_done, NULL);
    ui_on(app.hsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.vsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_timer(1000, true, reap, NULL);
    layout(w, h);
    return true;
}

// Once the window is up: the first page, or the key message when there is no key.
static void first_request(int id, void *user)
{
    (void)id;
    (void)user;
    if (app.key[0] == '\0') {
        status("No API key: choose News > API Key...");
        key_box();
        return;
    }
    request_list(1, false);
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: news\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "news: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.watch_id = -1;
    app.iwatch_id = -1;
    app.imgs = rss_images_new();
    if (app.imgs == NULL) {
        fprintf(stderr, "news: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    const char *base = getenv("NEWS_API_URL");
    app.base = base != NULL && base[0] != '\0' ? base : NULL;
    load_key();
    if (!build()) {
        fprintf(stderr, "news: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_list_select(app.seclist, 0, true);   // Latest
    send_menu();
    ui_timer(300, false, first_request, NULL);
    ui_run();
    drop_job();
    images_drop();
    rss_images_free(app.imgs);
    news_list_free(&app.heads);
    for (int i = 0; i < CACHE_N; i++)
        news_article_free(&app.cache[i]);
    ui_exit();
    return 0;
}
