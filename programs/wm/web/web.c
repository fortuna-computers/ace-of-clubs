// web: the web browser (tasks 14.3h, 17.5c1). One page at a time in the document view, a toolbar
// with Back, Forward, Reload/Stop, Home and the address field, a status line. Each request runs
// on its own thread (web_load.c) and the UI collects it through a pipe it watches.
//
//   web [URL]
//
// Forms (UI_FORM), a cookie jar kept in /sd/etc/web/cookies.txt, downloads of what the view
// can't show, and words in the address field going to a search page (task 14.3i).
#include <ace/config.h>
#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include <http_cookie.h>
#include <http_pool.h>

#include "ui.h"
#include "ui_view.h"
#include "web_cache.h"
#include "web_img.h"
#include "web_load.h"
#include "web_marks.h"
#include "web_pages.h"
#include "web_util.h"

#define WIN_W 480
#define WIN_H 320
#define TB_H 28
#define ST_H 16
#define HID_F5 0x3E
#define HID_F3 0x3C
#define HID_ESC 0x29
#define HID_HOME 0x4A
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define BLANK "about:blank"
#define COOKIE_DIR "/sd/etc/web"
#define COOKIE_FILE COOKIE_DIR "/cookies.txt"
#define SEARCH_DEFAULT "https://html.duckduckgo.com/html/?q=%s"
#define READER_DEFAULT "https://r.jina.ai/"

enum { M_LOC = 1, M_RELOAD, M_STOP, M_READER, M_QUIT, M_BACK, M_FWD, M_HOME, M_COPY, M_SELALL, M_IMAGES,
       M_SOURCE, M_FIND, M_FINDNEXT, M_BM_ADD, M_BM_ORG, M_BM_MORE, M_THEME,
       M_BM_FIRST = 100 };   // M_BM_FIRST + i: the i-th bookmark in the menu

static struct {
    ui_window *win;
    ui_widget *back, *fwd, *reload, *home, *reader_btn, *addr, *md, *status;
    web_hist hist;
    char url[WEB_URL_MAX];          // the page shown ("" before the first one)
    char home_url[WEB_URL_MAX];
    char search[WEB_URL_MAX];       // [web] search: the template for words in the address field
    char reader[WEB_URL_MAX];       // [web] reader: the prefix of the reader view service
    bool reading;                   // the job in flight fetches the reader view of `url`
    bool reader_on;                 // the box shows the reader view of `url`
    web_cache *cache;               // converted pictures, by URL (17.5d)
    web_pages *pages;               // the pages of the history, for Back and Forward (17.5e1)
    web_img *img;                   // the page's pictures: queue and jobs
    bool images;                    // View > Load Images
    http_pool *pool;                // kept-alive connections, shared by the jobs (17.5a)
    long long started;              // when the job in flight started (ms)
    int layout_ms;                  // how long the last page took from ui_view_load_html to UI_LOADED
    // A page ui_view_load_html is laying out (18.16.5c): until UI_LOADED the view still holds the
    // old one, so the place, the title, the timing line and the pictures' start wait for it.
    bool view_loading;
    long long load_t0;
    char timing[WEB_URL_MAX + 160]; // the timing line without its layout figure ("": none waits)
    bool settle;                    // web_img_settled waits for UI_LOADED
    http_jar *jar;                  // the session's cookies, NULL when it couldn't be made
    char *req_body;                 // the request in flight (a copy), kept to repeat it for a download
    size_t req_len;
    bool saving;                    // the job in flight writes a download to a file
    bool picture;                   // the page shown is a picture: it has no source
    char save_path[256];
    web_job *job;                   // the request in flight, or NULL
    int watch_id, tick_id;
    char loading[WEB_URL_MAX];      // what the job is loading
    bool push;                      // the finished load is a new history entry
    int scroll;                     // where to put the page when it shows
    char anchor[128];               // or the heading to scroll to ("" none)
    char *src;                      // the body of a page the page cache did not keep (View Source)
    size_t src_len;
    char src_path[48];              // the View Source file, "" until one is written
    ui_find_req find;               // the last Find, for F3
    bool has_find;
} app;

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// The host part of an http(s) URL, for the status line.
static void web_host_of(const char *url, char *out, size_t size)
{
    const char *p = strstr(url, "://");
    p = p != NULL ? p + 3 : url;
    snprintf(out, size, "%.*s", (int)strcspn(p, "/?#"), p);
}

static void say(const char *fmt, const char *a, const char *b)
{
    char text[WEB_URL_MAX + 160];
    snprintf(text, sizeof text, fmt, a, b);
    ui_widget_set_text(app.status, text);
}

// ---- Window state -----------------------------------------------------------------------------

static void send_menu(void)
{
    unsigned back = web_hist_can_back(&app.hist) ? 0 : WM_MENU_DISABLED;
    unsigned fwd = web_hist_can_forward(&app.hist) ? 0 : WM_MENU_DISABLED;
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_LOC, WM_MOD_CTRL, 'l', "Open Address..." },
        { 1, 0, M_READER, WM_MOD_CTRL, 'r', "Reader View" },
        { 1, app.url[0] != '\0' ? 0 : WM_MENU_DISABLED, M_SOURCE, 0, 0, "View Source" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_RELOAD, 0, WM_KEY_HID(HID_F5), "Reload" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, app.images ? WM_MENU_CHECKED : 0, M_IMAGES, 0, 0, "Load Images" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
        { 0, 0, 0, 0, 0, "Go" },
        { 1, back, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, fwd, M_FWD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_HOME, WM_MOD_ALT, WM_KEY_HID(HID_HOME), "Home" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_FIND, WM_MOD_CTRL, 'f', "Find..." },
        { 1, 0, M_FINDNEXT, 0, WM_KEY_HID(HID_F3), "Find Next" },
    };
    const wm_menu_item marks[] = {
        { 0, 0, 0, 0, 0, "Bookmarks" },
        { 1, marks_usable() && app.url[0] != '\0' ? 0 : WM_MENU_DISABLED, M_BM_ADD, WM_MOD_CTRL, 'b',
          "Add Bookmark" },
        { 1, marks_usable() ? 0 : WM_MENU_DISABLED, M_BM_ORG, 0, 0, "Organize Bookmarks..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
    };
    enum { NF = sizeof items / sizeof items[0], NM = sizeof marks / sizeof marks[0] };
    wm_menu_item all[NF + NM + MARKS_MENU_MAX + 1];
    int n = NF;
    memcpy(all, items, sizeof items);
    memcpy(all + n, marks, sizeof marks);
    n += NM;
    n += marks_menu_items(all + n, M_BM_FIRST, M_BM_MORE);
    ui_window_set_menu(app.win, all, n);
}

static void sync_ui(void)
{
    ui_widget_enable(app.back, web_hist_can_back(&app.hist));
    ui_widget_enable(app.fwd, web_hist_can_forward(&app.hist));
    ui_widget_set_text(app.reload, app.job != NULL ? "Stop" : "Reload");
    ui_widget_set_text(app.reader_btn, app.reader_on || app.reading ? "Original" : "Reader");
    send_menu();
}

static void layout(int w, int h)
{
    ui_widget_move(app.back, 2, 3, 24, 22);
    ui_widget_move(app.fwd, 28, 3, 24, 22);
    ui_widget_move(app.reload, 54, 3, 56, 22);
    ui_widget_move(app.home, 112, 3, 44, 22);
    ui_widget_move(app.reader_btn, 158, 3, 60, 22);
    ui_widget_move(app.addr, 222, 3, w - 224 > 40 ? w - 224 : 40, 22);
    ui_widget_move(app.md, 0, TB_H, w, h - TB_H - ST_H);
    ui_widget_move(app.status, 2, h - ST_H, w - 4, ST_H);
}

static void set_title(const char *page_title)
{
    char title[WEB_URL_MAX + 16];
    snprintf(title, sizeof title, "%s - Web", page_title[0] != '\0' ? page_title : app.url);
    ui_window_set_title(app.win, title);
}

// ---- Showing a page ---------------------------------------------------------------------------

// Forgets a page being laid out: the view is about to get another one by ui_view_set_*, which
// drops it.
static void drop_load(void)
{
    app.view_loading = false;
    app.timing[0] = '\0';
    app.settle = false;
}

// Shows body as HTML (NULL charset: sniff), laid out on the view's worker: a big page takes
// seconds and the window keeps answering; on_loaded finishes it. false: the box said nothing,
// the status did.
static bool show_html(const char *html, size_t len, const char *charset)
{
    drop_load();
    app.layout_ms = 0;
    if (ui_view_load_html(app.md, html, len, charset) < 0) {
        say("Can't show the page: %s%s", strerror(errno), "");
        return false;
    }
    app.view_loading = true;
    app.load_t0 = now_ms();
    return true;
}

static void show_notice(const char *title, const char *line)
{
    char *html = web_notice_html(title, line);
    if (html != NULL) {
        show_html(html, strlen(html), "utf-8");
        free(html);
    }
}

static void show_error(const char *url, const char *msg)
{
    char *html = web_error_html(url, msg);
    if (html != NULL) {
        show_html(html, strlen(html), "utf-8");
        free(html);
    }
}

// What the page's scroll position is on arrival: the anchor if there is one, else the saved y.
static void place(void)
{
    if (app.anchor[0] != '\0')
        ui_view_scroll_to_anchor(app.md, app.anchor);
    else
        ui_view_set_scroll(app.md, app.scroll);
}

static void shown(const char *url, bool ok_status, int status)
{
    snprintf(app.url, sizeof app.url, "%s", url);
    ui_widget_set_text(app.addr, url);
    if (app.push) {
        if (web_hist_visit(&app.hist, url) < 0)
            say("Not kept in the history: %s%s", strerror(errno), "");
        int ids[WEB_HIST_MAX];
        web_pages_retain(app.pages, ids, web_hist_ids(&app.hist, ids));    // a dropped entry's page goes
    }
    if (!app.view_loading) {   // else on_loaded does it, when the page is in the view
        place();
        set_title(ui_view_title(app.md));
    }
    if (ok_status && status >= 400) {
        char text[32];
        snprintf(text, sizeof text, "HTTP %d", status);
        say("%s%s", text, "");
    } else if (ok_status) {
        say("Done%s%s", "", "");
    }
    sync_ui();
}

static unsigned kb(size_t n)
{
    return (unsigned)((n + 1023) / 1024);
}

// The status line after a page (unless it is an HTTP error) and the timing line on stderr.
static void report(const web_result *res)
{
    int total = res->ms_connect + res->ms_tls + res->ms_first + res->ms_body;
    if (res->status < 400) {
        char text[WEB_URL_MAX];
        if (res->inflated)
            snprintf(text, sizeof text, "Done: %u KB in %d.%d s (gzip, %u KB sent)", kb(res->body_len),
                     total / 1000, total % 1000 / 100, kb(res->wire_bytes));
        else
            snprintf(text, sizeof text, "Done: %u KB in %d.%d s", kb(res->body_len), total / 1000,
                     total % 1000 / 100);
        ui_widget_set_text(app.status, text);
    }
    snprintf(app.timing, sizeof app.timing, "web: timing %s connect=%dms tls=%dms first=%dms body=%dms (%u KB wire, %u KB)",
             res->url, res->ms_connect, res->ms_tls, res->ms_first, res->ms_body, kb(res->wire_bytes),
             kb(res->body_len));
    if (!app.view_loading) {
        fprintf(stderr, "%s layout=%dms\n", app.timing, app.layout_ms);
        app.timing[0] = '\0';
    }
}

// Lays out a page body by its type (the pictures of the old page stop first). false: web can't
// show the type (a notice stands in), so there is nothing to keep for Back.
static bool show_body(const char *url, const char *type, const char *charset, const char *body, size_t len)
{
    const char *cs = charset[0] != '\0' ? charset : NULL;
    web_img_page(app.img, url, app.images);
    drop_load();
    app.layout_ms = 0;
    app.picture = false;
    switch (web_kind_of(type, body, len)) {
    case WEB_HTML:
        show_html(body, len, cs);
        return true;
    case WEB_TEXT: {
        char *html = web_plain_html(body, len);
        if (html != NULL) {
            show_html(html, strlen(html), cs);
            free(html);
        }
        return true;
    }
    case WEB_MARKDOWN:
        if (ui_view_set_markdown(app.md, body, len) < 0)
            say("Can't show the page: %s%s", strerror(errno), "");
        return true;
    case WEB_IMAGE: {
        char *html = web_image_html(url);
        if (html == NULL) {
            say("Can't show the page: %s%s", strerror(errno), "");
            return true;
        }
        web_img_page(app.img, url, true);       // asked for by its address: Load Images is not about it
        if (web_img_give(app.img, url, body, len) < 0)
            fprintf(stderr, "web: image %s: fetched again (%s)\n", url, strerror(errno));
        app.picture = true;
        show_html(html, strlen(html), "utf-8");
        free(html);
        return true;
    }
    default: {
        char line[160];
        snprintf(line, sizeof line, "web can't show %s.", type);
        show_notice("Can't show this", line);
        return false;
    }
    }
}

// Puts the page just shown in the page cache under its history entry (a reload replaces it).
static void keep_page(const char *url, const char *type, const char *charset, const char *body, size_t len)
{
    const web_hist_entry *e = web_hist_current(&app.hist);
    if (e == NULL || strcmp(e->url, url) != 0)      // the history refused the entry: not ours
        return;
    if (web_pages_put(app.pages, e->id, url, type, charset, body, len) < 0 && errno != EFBIG)
        fprintf(stderr, "web: page not kept: %s\n", strerror(errno));
}

// View Source reads the page cache; a page it did not keep (an error, over 1 MB) is copied here.
static void keep_source(const char *url, const char *body, size_t len)
{
    free(app.src);
    app.src = NULL;
    app.src_len = 0;
    const web_hist_entry *e = web_hist_current(&app.hist);
    if (e != NULL && strcmp(e->url, url) == 0 && web_pages_get(app.pages, e->id) != NULL)
        return;
    app.src = malloc(len + 1);
    if (app.src == NULL)
        return;
    memcpy(app.src, body, len);
    app.src_len = len;
}

static void show_result(web_result *res)
{
    if (res->err != 0) {
        show_error(app.loading, res->msg);
        shown(app.loading, false, 0);
        say("%s%s", res->msg, "");
        return;
    }
    char type[64], charset[32];
    web_content_type(res->content_type, type, sizeof type, charset, sizeof charset);
    web_guess_type(type, sizeof type, res->url);
    const char *body = res->body != NULL ? res->body : "";
    bool shown_ok = show_body(res->url, type, charset, body, res->body_len);
    shown(res->url, true, res->status);
    if (shown_ok && res->status < 400)
        keep_page(res->url, type, charset, body, res->body_len);
    keep_source(res->url, body, res->body_len);
    report(res);
    if (app.view_loading)
        app.settle = true;          // the view asks for pictures once the page is laid out
    else
        web_img_settled(app.img);   // after report: its status line is the pictures'
}

// The page show_html asked for is in the view, or could not be laid out (the old one stays).
static void on_loaded(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    int err = *(int *)arg;
    if (!app.view_loading)
        return;
    app.view_loading = false;
    app.layout_ms = (int)(now_ms() - app.load_t0);
    if (err != 0) {
        say("Can't show the page: %s%s", strerror(err), "");
    } else {
        place();
        set_title(ui_view_title(app.md));
    }
    if (app.timing[0] != '\0') {
        fprintf(stderr, "%s layout=%dms\n", app.timing, app.layout_ms);
        app.timing[0] = '\0';
    }
    if (app.settle) {
        app.settle = false;
        web_img_settled(app.img);
    }
}

// ---- Loading ----------------------------------------------------------------------------------

static void stop_job(void)
{
    web_img_page(app.img, app.url, app.images);     // the pictures of the old page go with it
    if (app.job == NULL)
        return;
    ui_unwatch_fd(app.watch_id);
    ui_timer_cancel(app.tick_id);
    web_job_cancel(app.job);            // a download's partial file goes with it
    app.job = NULL;
    app.saving = false;
    app.reading = false;
}

static void save_cookies(void)
{
    struct stat st;
    if (app.jar == NULL || stat("/sd", &st) != 0)       // no card: the cookies last the session
        return;
    mkdir("/sd/etc", 0755);                             // EEXIST is fine
    mkdir(COOKIE_DIR, 0755);
    if (http_jar_save(app.jar, COOKIE_FILE, time(NULL)) < 0)
        say("Cookies not saved: %s%s", strerror(errno), "");
}

static void start_job(const web_req *rq);

// A response web can't show: ask where to put it, then run the same request again into the file.
static void ask_download(const web_result *res)
{
    char name[96], path[256];
    struct stat st;
    web_download_name(res->url, name, sizeof name);
    snprintf(path, sizeof path, "%s%s", stat("/sd", &st) == 0 ? "/sd/" : "", name);
    ui_widget_set_text(app.addr, app.url);
    sync_ui();
    if (ui_file_dialog_run(app.win, UI_FILE_SAVE, "Save As", NULL, path, sizeof path) != UI_ID_OK) {
        say("Download cancelled%s%s", "", "");
        return;
    }
    snprintf(app.save_path, sizeof app.save_path, "%s", path);
    snprintf(app.loading, sizeof app.loading, "%s", res->url);
    web_req rq = { .url = res->url, .body = app.req_body, .body_len = app.req_len, .jar = app.jar, .pool = app.pool,
                   .save_path = app.save_path };
    app.saving = true;
    start_job(&rq);
}

static void finish_download(const web_result *res)
{
    ui_widget_set_text(app.addr, app.url);
    if (res->err != 0)
        say("Download failed: %s%s", res->msg, "");
    else {
        char text[WEB_URL_MAX];
        snprintf(text, sizeof text, "Saved %u KB to %s", (unsigned)((res->body_len + 1023) / 1024),
                 app.save_path);
        ui_widget_set_text(app.status, text);
    }
    sync_ui();
}

// The reader view's answer (the original page stays the current one: url, history, title of
// the address field). The service's own error pages (a rate limit, a block) show as text too.
static void show_reader(const web_result *res)
{
    ui_widget_set_text(app.addr, app.url);
    if (res->err != 0) {
        say("Reader view failed: %s%s", res->msg, "");
        sync_ui();
        return;
    }
    if (res->download) {
        say("Reader view: the service answered with a type web can't show%s%s", "", "");
        sync_ui();
        return;
    }
    web_img_page(app.img, app.url, app.images);
    drop_load();
    if (ui_view_set_markdown(app.md, res->body != NULL ? res->body : "", res->body_len) < 0) {
        say("Can't show the page: %s%s", strerror(errno), "");
        sync_ui();
        return;
    }
    app.reader_on = true;
    ui_view_set_scroll(app.md, 0);
    set_title(ui_view_title(app.md));
    const char *host = strstr(app.reader, "://");
    host = host != NULL ? host + 3 : app.reader;
    char who[96];
    snprintf(who, sizeof who, "%.*s", (int)strcspn(host, "/"), host);
    if (res->status >= 400) {
        char text[WEB_URL_MAX];
        snprintf(text, sizeof text, "Reader view (%s): HTTP %d", who, res->status);
        ui_widget_set_text(app.status, text);
    } else {
        say("Reader view (%s)%s", who, "");
    }
    sync_ui();
}

static void on_done(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    web_result res;
    bool saving = app.saving, reading = app.reading;
    ui_unwatch_fd(app.watch_id);
    ui_timer_cancel(app.tick_id);
    web_job_finish(app.job, &res);
    app.job = NULL;
    app.saving = false;
    app.reading = false;
    if (saving)
        finish_download(&res);
    else if (reading)
        show_reader(&res);
    else if (res.err == 0 && res.download)
        ask_download(&res);
    else {
        show_result(&res);
        save_cookies();
    }
    web_result_free(&res);
}

static void on_tick(int id, void *user)
{
    (void)id;
    (void)user;
    if (app.job == NULL)
        return;
    char text[WEB_URL_MAX + 40];
    size_t bytes = web_job_bytes(app.job);
    long long ms = now_ms() - app.started;
    if (app.saving) {
        snprintf(text, sizeof text, "Downloading %s... %u KB", app.loading, kb(bytes));
    } else {
        char host[96];
        web_host_of(app.loading, host, sizeof host);
        switch (web_job_stage(app.job)) {
        case WEB_ST_CONNECT: snprintf(text, sizeof text, "Connecting to %s...", host); break;
        case WEB_ST_TLS: snprintf(text, sizeof text, "TLS handshake..."); break;
        case WEB_ST_WAIT: snprintf(text, sizeof text, "Waiting for %s...", host); break;
        default:
            snprintf(text, sizeof text, "Loading %u KB (%u KB/s)", kb(bytes),
                     ms > 0 ? (unsigned)(bytes * 1000 / 1024 / (size_t)ms) : 0u);
        }
    }
    ui_widget_set_text(app.status, text);
}

// Starts the job for rq (the status line and the watch), after the caller has stopped the last.
static void start_job(const web_req *rq)
{
    app.job = web_job_start(rq);
    if (app.job == NULL) {
        int e = errno;
        bool saving = app.saving, reading = app.reading;
        app.saving = false;
        app.reading = false;
        if (!saving && !reading) {
            show_error(rq->url, strerror(e));
            shown(rq->url, false, 0);
        }
        say(saving ? "Can't save the download: %s%s" : "Can't start the request: %s%s", strerror(e), "");
        ui_widget_set_text(app.addr, app.url);
        sync_ui();
        return;
    }
    app.started = now_ms();
    app.watch_id = ui_watch_fd(web_job_fd(app.job), POLLIN, on_done, NULL);
    app.tick_id = ui_timer(250, true, on_tick, NULL);
    if (!app.saving && !app.reading)
        ui_widget_set_text(app.addr, rq->url);
    on_tick(0, NULL);
    sync_ui();
}

// Shows what rq asks for (body NULL: a GET). push: a new history entry; scroll/anchor: where
// the page lands.
static void navigate_req(const char *url, const char *body, size_t body_len, bool push, int scroll,
                         const char *anchor)
{
    stop_job();
    app.reader_on = false;
    free(app.req_body);
    app.req_body = NULL;
    app.req_len = 0;
    app.push = push;
    app.scroll = scroll;
    snprintf(app.anchor, sizeof app.anchor, "%s", anchor);
    snprintf(app.loading, sizeof app.loading, "%s", url);
    if (strcmp(url, BLANK) == 0) {
        show_notice("Blank page", "Type an address above.");
        shown(BLANK, false, 0);
        say("%s%s", "", "");
        return;
    }
    if (body != NULL) {
        app.req_body = malloc(body_len + 1);
        if (app.req_body == NULL) {
            say("Can't send the form: %s%s", strerror(ENOMEM), "");
            return;
        }
        memcpy(app.req_body, body, body_len);
        app.req_body[body_len] = '\0';
        app.req_len = body_len;
    }
    web_req rq = { .url = url, .body = app.req_body, .body_len = app.req_len, .jar = app.jar,
                   .pool = app.pool };
    start_job(&rq);
}

static void navigate(const char *url, bool push, int scroll, const char *anchor)
{
    navigate_req(url, NULL, 0, push, scroll, anchor);
}

static void remember_scroll(void)
{
    web_hist_set_scroll(&app.hist, ui_view_scroll(app.md));
}

// Starts argv[0] in a process group of its own. 0, or the error.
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

// A gemini:// address opens in the Gemini window (17.19d), a gopher:// one in the Gopher window
// (17.5e2), as gopherwin does the other way. false: url is neither.
static bool open_other(const char *url)
{
    while (isspace((unsigned char)*url))
        url++;
    const char *prog = strncasecmp(url, "gemini://", 9) == 0   ? "/sys/wm/gemini"
                       : strncasecmp(url, "gopher://", 9) == 0 ? "/sys/wm/gopherwin"
                                                               : NULL;
    if (prog == NULL)
        return false;
    char *argv[] = { (char *)prog, (char *)url, NULL };
    int err = spawn(argv);
    if (err != 0)
        say("Can't start %s: %s", argv[0], strerror(err));
    return true;
}

static void go_typed(const char *text)
{
    if (open_other(text))
        return;
    char url[WEB_URL_MAX];
    if (web_input(text, app.search, url, sizeof url) < 0) {
        say("Can't open %s: %s", text, strerror(errno));
        return;
    }
    remember_scroll();
    navigate(url, true, 0, "");
    ui_widget_focus(app.md);
}

// Shows the history entry e from the page cache, at its saved scroll. false: it is not there.
static bool show_from_memory(const web_hist_entry *e)
{
    const web_page *pg = web_pages_get(app.pages, e->id);
    if (pg == NULL)
        return false;
    stop_job();
    app.reader_on = false;
    app.push = false;
    app.scroll = e->scroll;
    app.anchor[0] = '\0';
    snprintf(app.loading, sizeof app.loading, "%s", pg->url);
    show_body(pg->url, pg->type, pg->charset, pg->body, pg->len);
    shown(pg->url, false, 0);
    say("From memory%s%s", "", "");
    fprintf(stderr, "web: memory %s\n", pg->url);
    web_img_settled(app.img);       // after the status: the pictures' line comes later
    return true;
}

static void go_entry(const web_hist_entry *e)
{
    if (e != NULL && !show_from_memory(e))
        navigate(e->url, false, e->scroll, "");
}

static void do_back(void)
{
    remember_scroll();
    go_entry(web_hist_back(&app.hist));
}

static void do_forward(void)
{
    remember_scroll();
    go_entry(web_hist_forward(&app.hist));
}

static void do_home(void)
{
    remember_scroll();
    navigate(app.home_url, true, 0, "");
}

// Fetches the reader view of the current page (a service that turns a URL into Markdown); the
// answer is shown by show_reader, and the page itself stays the current one.
static void navigate_reader(void)
{
    stop_job();
    app.reader_on = false;
    if (strncmp(app.url, "http://", 7) != 0 && strncmp(app.url, "https://", 8) != 0) {
        say("No page to read%s%s", "", "");
        sync_ui();
        return;
    }
    if (snprintf(app.loading, sizeof app.loading, "%s%s", app.reader, app.url) >= (int)sizeof app.loading) {
        say("Reader view: %s%s", strerror(ENAMETOOLONG), "");
        return;
    }
    app.reading = true;
    web_req rq = { .url = app.loading, .jar = NULL, .pool = app.pool };      // no cookies to a third party
    start_job(&rq);
}

static void do_reader(void)
{
    if (app.reader_on || app.reading) {
        navigate(app.url, false, 0, "");
        return;
    }
    navigate_reader();
}

static void do_reload(void)
{
    if (app.url[0] == '\0')
        return;
    if (app.reader_on)
        navigate_reader();
    else
        navigate(app.url, false, ui_view_scroll(app.md), "");
}

// ---- View Source, Find, Bookmarks -------------------------------------------------------------

// Writes the current page's body to a file in /tmp and opens it in Notepad.
static void view_source(void)
{
    const web_hist_entry *e = web_hist_current(&app.hist);
    const web_page *pg = e != NULL ? web_pages_get(app.pages, e->id) : NULL;
    const char *body = pg != NULL ? pg->body : app.src;
    size_t len = pg != NULL ? pg->len : app.src_len;
    if (body == NULL || app.picture) {
        say("No source to show%s%s", "", "");
        return;
    }
    snprintf(app.src_path, sizeof app.src_path, "/tmp/web-source-%d.html", (int)getpid());
    FILE *f = fopen(app.src_path, "wb");
    bool ok = f != NULL && (len == 0 || fwrite(body, 1, len, f) == len);
    if (f != NULL && fclose(f) != 0)
        ok = false;
    if (!ok) {
        say("Can't write the source: %s%s", strerror(errno), "");
        return;
    }
    char *argv[] = { "/sys/wm/notepad", app.src_path, NULL };
    int err = spawn(argv);
    if (err != 0)
        say("Can't start %s: %s", argv[0], strerror(err));
}

static void find_run(const ui_find_req *r)
{
    if (ui_view_find(app.md, r->what, r->flags) != 1)
        say("Not found: %s%s", r->what, "");
}

static void on_find(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    if (event != UI_FIND)   // UI_DIALOG_DONE comes here too, with the result as its arg
        return;
    app.find = *(const ui_find_req *)arg;
    app.has_find = true;
    find_run(&app.find);
}

static void open_find(void)
{
    ui_find_req req;
    if (app.has_find)
        req = app.find;
    else
        memset(&req, 0, sizeof req);
    req.action = UI_FIND_NEXT;
    ui_find_dialog_run(app.win, false, &req, on_find, NULL);
}

static void find_again(void)
{
    if (app.has_find)
        find_run(&app.find);
    else
        open_find();
}

static void open_bookmark(int i)
{
    const char *url = marks_url(i);
    if (url != NULL)
        go_typed(url);
}

static void add_bookmark(void)
{
    if (app.url[0] == '\0' || !marks_usable())
        return;
    char initial[BM_TITLE_MAX + 1];
    marks_default_title(app.url, ui_view_title(app.md), initial, sizeof initial);
    marks_add(app.win, app.url, initial);
    send_menu();
}

static void organize_bookmarks(void)
{
    int pick = marks_organize(app.win);
    send_menu();
    if (pick >= 0)
        open_bookmark(pick);
}

static void do_stop(void)
{
    if (app.job == NULL)
        return;
    bool saving = app.saving;
    stop_job();
    ui_widget_set_text(app.addr, app.url);
    say(saving ? "Download stopped%s%s" : "Stopped%s%s", "", "");
    sync_ui();
}

static void open_location(void)
{
    ui_widget_focus(app.addr);
    ui_widget_edit(app.addr, UI_EDIT_SELECT_ALL);
}

// ---- Events -----------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const char *target = ((const ui_view_link *)arg)->target;
    if (open_other(target))
        return;
    if (target[0] == '#') {
        ui_view_scroll_to_anchor(app.md, target + 1);     // ENOENT: nothing to do
        return;
    }
    char url[WEB_URL_MAX], frag[128];
    if (web_resolve(app.url, target, url, sizeof url, frag, sizeof frag) < 0) {
        say("Can't open %s: %s", target, strerror(errno));
        return;
    }
    remember_scroll();
    navigate(url, true, 0, frag);
}

// A form was submitted: a GET or a POST, then a normal page load (a history entry).
static void on_form(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_view_submit *s = arg;
    web_form_req fr;
    if (web_form_request(app.url, s->action, s->method, s->data != NULL ? s->data : "", s->data_len,
                         &fr) < 0) {
        say("Can't send the form: %s%s", strerror(errno), "");
        return;
    }
    remember_scroll();
    navigate_req(fr.url, fr.post ? (fr.body != NULL ? fr.body : "") : NULL, fr.body_len, true, 0, "");
}

static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    web_img_request(app.img, arg);
}

static void on_image_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    web_img_done(app.img, arg);
}

static void img_status(const char *text)
{
    ui_widget_set_text(app.status, text);
}

// View > Load Images. Turning it on shows the pictures of the page again by loading it again.
static void toggle_images(void)
{
    app.images = !app.images;
    send_menu();
    if (app.images && app.url[0] != '\0' && app.job == NULL) {
        const web_hist_entry *e = web_hist_current(&app.hist);
        if (e != NULL) {
            web_hist_set_scroll(&app.hist, ui_view_scroll(app.md));
            if (!app.reader_on && show_from_memory(e))
                return;
        }
        do_reload();
    }
}

static void on_addr(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    go_typed(ui_widget_text(app.addr));
}

static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    if (w == app.back)
        do_back();
    else if (w == app.fwd)
        do_forward();
    else if (w == app.home)
        do_home();
    else if (w == app.reader_btn)
        do_reader();
    else if (app.job != NULL)
        do_stop();
    else
        do_reload();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_LOC: open_location(); break;
    case M_RELOAD: do_reload(); break;
    case M_STOP: do_stop(); break;
    case M_READER: do_reader(); break;
    case M_QUIT: ui_quit(); break;
    case M_BACK: do_back(); break;
    case M_FWD: do_forward(); break;
    case M_HOME: do_home(); break;
    case M_COPY: ui_widget_edit(app.md, UI_EDIT_COPY); break;
    case M_SELALL: ui_widget_edit(app.md, UI_EDIT_SELECT_ALL); break;
    case M_IMAGES: toggle_images(); break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "web", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.md, &t);
        break;
    }
    case M_SOURCE: view_source(); break;
    case M_FIND: open_find(); break;
    case M_FINDNEXT: find_again(); break;
    case M_BM_ADD: add_bookmark(); break;
    case M_BM_ORG: case M_BM_MORE: organize_bookmarks(); break;
    default:
        if (*(int *)arg >= M_BM_FIRST)
            open_bookmark(*(int *)arg - M_BM_FIRST);
    }
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static ui_widget *tool(const char *text)
{
    ui_widget *b = ui_button_new(app.win, 0, 0, 10, 10, text);
    if (b != NULL)
        ui_on(b, UI_CLICKED, on_click, NULL);
    return b;
}

int main(int argc, char **argv)
{
    char first[WEB_URL_MAX] = "";
    if (argc > 2) {
        fprintf(stderr, "usage: web [URL]\n");
        return 2;
    }
    if (argc == 2 && web_address(argv[1], first, sizeof first) < 0) {
        fprintf(stderr, "web: can't open %s: %s\n", argv[1], strerror(errno));
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "web: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    web_hist_init(&app.hist);
    marks_load();
    app.win = ui_window_new("Web", WIN_W, WIN_H, UI_RESIZABLE);
    if (app.win != NULL) {
        app.back = tool("<");
        app.fwd = tool(">");
        app.reload = tool("Reload");
        app.home = tool("Home");
        app.reader_btn = tool("Reader");
        app.addr = ui_field_new(app.win, 0, 0, 10, 10);
        app.md = ui_view_new(app.win, 0, 0, 10, 10, 0);
        app.status = ui_label_new(app.win, 0, 0, 10, ST_H, "");
    }
    if (app.win == NULL || app.back == NULL || app.fwd == NULL || app.reload == NULL || app.home == NULL
        || app.reader_btn == NULL || app.addr == NULL || app.md == NULL || app.status == NULL) {
        fprintf(stderr, "web: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_text_theme theme;
    ui_theme_for("web", "light", &theme);
    ui_view_set_theme(app.md, &theme);
    ace_config_get("web", "home", BLANK, app.home_url, sizeof app.home_url);
    char home[WEB_URL_MAX];
    snprintf(home, sizeof home, "%s", app.home_url);
    if (web_address(home, app.home_url, sizeof app.home_url) < 0)
        snprintf(app.home_url, sizeof app.home_url, BLANK);

    ace_config_get("web", "reader", READER_DEFAULT, app.reader, sizeof app.reader);
    ace_config_get("web", "search", SEARCH_DEFAULT, app.search, sizeof app.search);
    char flag[8];
    ace_config_get("web", "images", "yes", flag, sizeof flag);
    app.images = strcasecmp(flag, "no") != 0 && strcasecmp(flag, "off") != 0 && strcmp(flag, "0") != 0
                 && strcasecmp(flag, "false") != 0;
    app.pool = http_pool_new(2, 30);               // NULL: connections are not kept, still works
    app.cache = web_cache_new(512 * 1024);
    app.pages = web_pages_new(1024 * 1024);
    app.img = app.cache != NULL && app.pages != NULL ? web_img_new(app.md, app.pool, app.cache, img_status) : NULL;
    if (app.img == NULL) {
        fprintf(stderr, "web: can't make the picture queue: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    app.jar = http_jar_new();
    if (app.jar != NULL)
        http_jar_load(app.jar, COOKIE_FILE);          // missing file: an empty jar

    ui_on(app.md, UI_LINK, on_link, NULL);
    ui_on(app.md, UI_FORM, on_form, NULL);
    ui_on(app.md, UI_IMAGE, on_image, NULL);
    ui_on(app.md, UI_IMAGE_DONE, on_image_done, NULL);
    ui_on(app.md, UI_LOADED, on_loaded, NULL);
    ui_on(app.addr, UI_ACTIVATE, on_addr, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    layout(WIN_W, WIN_H);
    sync_ui();

    navigate(first[0] != '\0' ? first : app.home_url, true, 0, "");
    if (strcmp(app.url, BLANK) == 0 || app.url[0] == '\0')
        open_location();
    else
        ui_widget_focus(app.md);
    ui_run();
    stop_job();
    save_cookies();
    http_jar_free(app.jar);
    web_img_free(app.img);
    web_cache_free(app.cache);
    web_pages_free(app.pages);
    http_pool_free(app.pool);
    free(app.req_body);
    free(app.src);
    if (app.src_path[0] != '\0')
        unlink(app.src_path);
    web_hist_free(&app.hist);
    ui_exit();
    return 0;
}
