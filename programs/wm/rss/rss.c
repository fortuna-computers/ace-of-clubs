// rss: the RSS reader window (task 17.14b). Three panes: the feeds, the items of the selected
// feed and the selected item in a document view. A feed is fetched and parsed on a worker
// thread (rss_job.h) when first selected, so the window never freezes.
//
//   rss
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

#include "bookmarks.h"
#include "rss.h"
#include "rss_job.h"
#include "rss_page.h"
#include "ui.h"
#include "ui_bookmarks.h"
#include "ui_view.h"
#include "url.h"

#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/rss.md"
#define WEB_PROG "/sys/wm/web"
#define FEEDS_FILE ".rss-feeds"
#define WIN_W 700
#define WIN_H 440
#define FEEDS_W 150
#define ITEMS_H 130
#define DATE_W 124
#define URL_MAX 1024

#define HID_ESC 0x29
#define HID_F5 0x3E

enum {
    M_ADD = 1, M_ORGANIZE, M_REFRESH, M_STOP, M_QUIT, M_OPEN, M_COPYLINK, M_HELP
};

// What the program keeps per feed, in the order of the list.
typedef struct {
    char *url;
    rss_doc *doc;        // NULL: not loaded
    char err[256];       // why the last fetch failed ("" when it did not)
} feed_t;

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *root, *hsplit, *vsplit, *feedlist, *itemlist, *view, *status;
    int status_h;
    bm_list *marks;
    char path[PATH_MAX];
    bool usable;            // $HOME is set: the list can be read and saved
    feed_t feeds[BM_MAX];
    int nfeeds;
    int sel;                // the selected feed, -1: none
    // The fetch running, if any.
    rss_job *job;
    int msg_fd, watch_id;
    char job_url[URL_MAX];
    char job_title[BM_TITLE_MAX + 1];
    bool adding;            // the fetch is for Add Feed: the feed joins the list when it works
    struct timespec job_start;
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

// The name of feed i in the list: its title in the file, else its URL.
static const char *feed_name(int i)
{
    const char *t = bm_title(app.marks, i);
    return t != NULL && t[0] != '\0' ? t : app.feeds[i].url;
}

// ---- Menus --------------------------------------------------------------------------------------

static int item_selected(void)
{
    return app.sel >= 0 && app.feeds[app.sel].doc != NULL ? ui_list_selected(app.itemlist) : -1;
}

static void send_menu(void)
{
    unsigned feed = app.sel >= 0 ? 0 : WM_MENU_DISABLED;
    unsigned add = app.usable ? 0 : WM_MENU_DISABLED;
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    int it = item_selected();
    unsigned item = it >= 0 && app.feeds[app.sel].doc->items[it].link[0] != '\0' ? 0 : WM_MENU_DISABLED;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Feeds" },
        { 1, add, M_ADD, 0, 0, "Add Feed..." },
        { 1, add, M_ORGANIZE, 0, 0, "Organize Feeds..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, feed, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Item" },
        { 1, item, M_OPEN, 0, 0, "Open in Browser" },
        { 1, item, M_COPYLINK, 0, 0, "Copy Link" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "RSS Help" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// ---- Items and the item page --------------------------------------------------------------------

static void clear_view(void)
{
    ui_view_set_html(app.view, "", 0, "UTF-8");
}

static void show_page(int item)
{
    const rss_doc *d = app.feeds[app.sel].doc;
    size_t n = 0;
    char *html = rss_page_html(d, item, &n);
    if (html == NULL) {
        status("Can't show the item: %s", strerror(errno));
        return;
    }
    if (ui_view_set_html(app.view, html, n, "UTF-8") < 0)
        status("Can't show the item: %s", strerror(errno));
    free(html);
}

// The date column: local time, or the feed's own text when it was not understood.
static void date_text(const rss_item *it, char *out, size_t size)
{
    out[0] = '\0';
    if (it->date != 0) {
        struct tm tm;
        if (localtime_r(&it->date, &tm) != NULL)
            strftime(out, size, "%Y-%m-%d %H:%M", &tm);
    } else {
        snprintf(out, size, "%.30s", it->date_raw);
    }
}

// Fill the items list with the loaded feed i and clear the page.
static void show_items(int i)
{
    const rss_doc *d = app.feeds[i].doc;
    ui_list_clear(app.itemlist);
    clear_view();
    for (int k = 0; k < d->nitems; k++) {
        char row[RSS_MAX_FIELD + 64], date[32];
        date_text(&d->items[k], date, sizeof date);
        snprintf(row, sizeof row, "%s\t%s", date, d->items[k].title);
        if (ui_list_add(app.itemlist, row, k) < 0)
            break;
    }
}

static void show_feed_status(int i)
{
    const feed_t *f = &app.feeds[i];
    if (f->doc == NULL) {
        status("%s", f->err[0] != '\0' ? f->err : feed_name(i));
        return;
    }
    char text[URL_MAX + 128];
    int n = snprintf(text, sizeof text, "%s: %d item%s", feed_name(i), f->doc->nitems, f->doc->nitems == 1 ? "" : "s");
    if (f->doc->error[0] != '\0')
        n += snprintf(text + n, sizeof text - (size_t)n, "; parse stopped: %s", f->doc->error);
    if (!f->doc->charset_known)
        n += snprintf(text + n, sizeof text - (size_t)n, "; charset %s not converted", f->doc->charset);
    if (f->doc->items_dropped)
        snprintf(text + n, sizeof text - (size_t)n, "; only the first %d items", RSS_MAX_ITEMS);
    status("%s", text);
}

// ---- Fetching -----------------------------------------------------------------------------------

static void on_msg(int fd, short revents, void *user);

// Wait for the job's last message and finish it.
static rj_kind end_job(rss_doc **doc, char *err, size_t err_size, rj_kind last)
{
    rj_msg m = { last, 0 };
    while (m.kind == RJ_PROGRESS)
        if (read(app.msg_fd, &m, sizeof m) != (ssize_t)sizeof m)
            m.kind = RJ_FAILED;   // the pipe broke: the join still waits for the thread
    ui_unwatch_fd(app.watch_id);
    rss_job_finish(app.job, doc, err, err_size);
    app.job = NULL;
    app.watch_id = -1;
    app.adding = false;
    return m.kind;
}

// Stop the fetch running, if any, and forget its answer.
static void drop_job(void)
{
    if (app.job == NULL)
        return;
    rss_job_cancel(app.job);
    end_job(NULL, NULL, 0, RJ_PROGRESS);
}

static void start_job(const char *url, const char *title, bool adding)
{
    drop_job();
    snprintf(app.job_url, sizeof app.job_url, "%s", url);
    snprintf(app.job_title, sizeof app.job_title, "%s", title);
    app.job = rss_job_start(url, &app.msg_fd);
    if (app.job == NULL) {
        fprintf(stderr, "rss: %s: %s\n", url, strerror(errno));
        status("Can't start the fetch: %s", strerror(errno));
        send_menu();
        return;
    }
    app.adding = adding;
    clock_gettime(CLOCK_MONOTONIC, &app.job_start);
    app.watch_id = ui_watch_fd(app.msg_fd, POLLIN, on_msg, NULL);
    status("Fetching %s...", title);
    send_menu();
}

static int find_feed(const char *url)
{
    for (int i = 0; i < app.nfeeds; i++)
        if (strcmp(app.feeds[i].url, url) == 0)
            return i;
    return -1;
}

// ---- The feed list ------------------------------------------------------------------------------

static void free_feed(feed_t *f)
{
    free(f->url);
    rss_free(f->doc);
    memset(f, 0, sizeof *f);
}

// Rebuild the feeds from the bookmark list, keeping what is already loaded for the URLs that
// are still there; then the list widget. The selection follows the URL that was selected.
static void reload_feeds(void)
{
    char want[URL_MAX] = "";
    if (app.sel >= 0)
        snprintf(want, sizeof want, "%s", app.feeds[app.sel].url);
    feed_t old[BM_MAX];
    int nold = app.nfeeds;
    memcpy(old, app.feeds, sizeof old);
    memset(app.feeds, 0, sizeof app.feeds);
    app.nfeeds = 0;
    int n = bm_count(app.marks);
    for (int i = 0; i < n && i < BM_MAX; i++) {
        const char *url = bm_url(app.marks, i);
        feed_t *f = &app.feeds[app.nfeeds];
        for (int k = 0; k < nold; k++)
            if (old[k].url != NULL && strcmp(old[k].url, url) == 0) {
                *f = old[k];
                memset(&old[k], 0, sizeof old[k]);
                break;
            }
        if (f->url == NULL) {
            f->url = strdup(url);
            if (f->url == NULL)
                break;
        }
        app.nfeeds++;
    }
    for (int k = 0; k < nold; k++)
        free_feed(&old[k]);
    ui_list_clear(app.feedlist);
    for (int i = 0; i < app.nfeeds; i++)
        ui_list_add(app.feedlist, feed_name(i), i);
    app.sel = want[0] != '\0' ? find_feed(want) : -1;
    if (app.sel >= 0)
        ui_list_select(app.feedlist, app.sel, true);
    else {
        ui_list_clear(app.itemlist);
        clear_view();
    }
}

// The feed i became the selected one: its items, or a fetch.
static void select_feed(int i)
{
    app.sel = i;
    if (i < 0) {
        ui_list_clear(app.itemlist);
        clear_view();
        send_menu();
        return;
    }
    if (app.feeds[i].doc != NULL) {
        show_items(i);
        show_feed_status(i);
    } else {
        ui_list_clear(app.itemlist);
        clear_view();
        start_job(app.feeds[i].url, feed_name(i), false);
    }
    send_menu();
}

// F5: fetch the selected feed again; its old items stay until the new ones arrive.
static void refresh(void)
{
    if (app.sel >= 0)
        start_job(app.feeds[app.sel].url, feed_name(app.sel), false);
}

// A fetch for Add Feed worked: put the feed in the list and file.
static void add_done(rss_doc *doc)
{
    const char *title = doc->title[0] != '\0' ? doc->title : app.job_url;
    if (bm_add(app.marks, app.job_url, title) != 0 || bm_save(app.marks, app.path) != 0) {
        char msg[URL_MAX + 128];
        snprintf(msg, sizeof msg, "Can't add %s:\n%s", app.job_url, strerror(errno));
        ui_message_box_run(app.win, "Add Feed", msg, UI_MB_OK | UI_MB_ERROR);
        rss_free(doc);
        return;
    }
    reload_feeds();
    int i = find_feed(app.job_url);
    if (i < 0) {
        rss_free(doc);
        return;
    }
    app.feeds[i].doc = doc;
    app.feeds[i].err[0] = '\0';
    ui_list_select(app.feedlist, i, true);
    select_feed(i);
}

static void on_msg(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    rj_msg m;
    if (read(app.msg_fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = RJ_FAILED;
    if (m.kind == RJ_PROGRESS) {
        status("Fetching %s... %zu KB", app.job_title, m.total / 1024);
        return;
    }
    char url[URL_MAX], title[BM_TITLE_MAX + 1], err[256] = "";
    snprintf(url, sizeof url, "%s", app.job_url);
    snprintf(title, sizeof title, "%s", app.job_title);
    bool adding = app.adding;
    long ms = ms_since(&app.job_start);
    rss_doc *doc = NULL;
    rj_kind kind = end_job(&doc, err, sizeof err, m.kind);
    if (kind == RJ_DONE && doc != NULL) {
        fprintf(stderr, "rss: GET %s: %d items, %zu bytes, %ld ms\n", url, doc->nitems, m.total, ms);
        if (adding) {
            add_done(doc);
            send_menu();
            return;
        }
        int i = find_feed(url);
        if (i < 0) {
            rss_free(doc);
        } else {
            rss_free(app.feeds[i].doc);
            app.feeds[i].doc = doc;
            app.feeds[i].err[0] = '\0';
            if (i == app.sel) {
                show_items(i);
                char text[URL_MAX + 128];
                snprintf(text, sizeof text, "%d item%s, %zu KB, %.1f s", doc->nitems, doc->nitems == 1 ? "" : "s",
                         (m.total + 1023) / 1024, (double)ms / 1000.0);
                show_feed_status(i);
                if (doc->error[0] == '\0' && doc->charset_known && !doc->items_dropped)
                    status("%s", text);
            }
        }
    } else if (kind == RJ_CANCELLED) {
        status("Stopped");
    } else {
        fprintf(stderr, "rss: %s: %s\n", url, err);
        if (adding) {
            char msg[URL_MAX + 300];
            snprintf(msg, sizeof msg, "Can't add %s:\n%s", url, err);
            ui_message_box_run(app.win, "Add Feed", msg, UI_MB_OK | UI_MB_ERROR);
        } else {
            int i = find_feed(url);
            if (i >= 0)
                snprintf(app.feeds[i].err, sizeof app.feeds[i].err, "%s: %.160s", title, err);
        }
        status("%s: %.160s", title, err);
    }
    send_menu();
}

// ---- Feeds menu ---------------------------------------------------------------------------------

static void add_feed(void)
{
    char url[URL_MAX];
    if (ui_input_box_run(app.win, "Add Feed", "Feed address:", "https://", 0, url, sizeof url) != UI_ID_OK)
        return;
    // Trim the blanks around what was typed.
    char *s = url;
    while (*s == ' ')
        s++;
    size_t n = strlen(s);
    while (n > 0 && s[n - 1] == ' ')
        s[--n] = '\0';
    if (strncmp(s, "http://", 7) != 0 && strncmp(s, "https://", 8) != 0) {
        ui_message_box_run(app.win, "Add Feed", "The address must start with http:// or https://.",
                           UI_MB_OK | UI_MB_WARNING);
        return;
    }
    int i = find_feed(s);
    if (i >= 0) {
        ui_list_select(app.feedlist, i, true);
        select_feed(i);
        return;
    }
    start_job(s, s, true);
}

static void organize(void)
{
    drop_job();
    int pick = ui_bookmarks_run(app.win, "Organize Feeds", app.marks, app.path);
    reload_feeds();
    if (pick >= 0 && pick < app.nfeeds) {
        ui_list_select(app.feedlist, pick, true);
        select_feed(pick);
    } else {
        select_feed(app.sel);
    }
}

// ---- Links --------------------------------------------------------------------------------------

// Open target (an absolute http(s) URL, or relative to the selected item's link) in the browser.
static void open_link(const char *target, const char *base_text)
{
    char abs[URL_MAX];
    if (strncmp(target, "http://", 7) == 0 || strncmp(target, "https://", 8) == 0) {
        snprintf(abs, sizeof abs, "%s", target);
    } else {
        url_t base, out;
        if (target[0] == '#' || base_text == NULL || base_text[0] == '\0' || url_parse(base_text, &base) != URL_OK
            || url_resolve(&base, target, &out) != 0 || url_format(&out, abs, sizeof abs) != 0) {
            status("Can't open %s", target);
            return;
        }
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

static const char *item_link(void)
{
    int it = item_selected();
    return it >= 0 ? app.feeds[app.sel].doc->items[it].link : NULL;
}

static void open_item(void)
{
    const char *link = item_link();
    if (link != NULL && link[0] != '\0')
        open_link(link, NULL);
}

static void copy_link(void)
{
    const char *link = item_link();
    if (link != NULL && link[0] != '\0')
        ui_clip_set_text(link, strlen(link));
}

// ---- Events -------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    open_link(((const ui_view_link *)arg)->target, item_link());
}

// Pictures arrive with 17.14e: until then the view shows the alternative text.
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    ui_view_image_failed(w, ((const ui_view_image_req *)arg)->index);
}

static void on_feeds(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int i = ui_list_selected(app.feedlist);
    if (i != app.sel)
        select_feed(i);
}

static void on_items(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int it = item_selected();
    if (it >= 0)
        show_page(it);
    send_menu();
}

static void on_item_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    open_item();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_ADD: add_feed(); break;
    case M_ORGANIZE: organize(); break;
    case M_REFRESH: refresh(); break;
    case M_STOP:
        if (app.job != NULL)
            rss_job_cancel(app.job);   // RJ_CANCELLED follows
        break;
    case M_QUIT: ui_quit(); break;
    case M_OPEN: open_item(); break;
    case M_COPYLINK: copy_link(); break;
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
    ui_widget_move(app.feedlist, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.hsplit, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.vsplit, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.vsplit, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.itemlist, 0, 0, w, h);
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
    int sh = h - app.status_h;
    ui_widget_move(app.hsplit, 0, 0, w, sh > 60 ? sh : 60);   // UI_SPLIT_LAYOUT follows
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
    app.win = ui_window_new("RSS Reader", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.root = ui_widget_new(app.win, ui_default_proc, 0, 0, w, h, 0);
    if (app.root == NULL)
        return false;
    app.hsplit = ui_split_new(app.root, 0, 0, w, h, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.hsplit == NULL || app.status == NULL)
        return false;
    app.vsplit = ui_split_new(ui_split_pane(app.hsplit, 1), 0, 0, 100, 100, UI_SPLIT_TOP_BOTTOM);
    app.feedlist = ui_list_new(ui_split_pane(app.hsplit, 0), 0, 0, FEEDS_W, 100, 0);
    if (app.vsplit == NULL || app.feedlist == NULL)
        return false;
    app.itemlist = ui_list_new(ui_split_pane(app.vsplit, 0), 0, 0, 100, ITEMS_H, 0);
    app.view = ui_view_new(ui_split_pane(app.vsplit, 1), 0, 0, 100, 100, 0);
    if (app.itemlist == NULL || app.view == NULL)
        return false;
    const ui_list_column cols[] = { { "Date", DATE_W, UI_ALIGN_LEFT }, { "Title", 0, UI_ALIGN_LEFT } };
    ui_list_set_columns(app.itemlist, cols, 2);
    ui_split_set_min(app.hsplit, 60, 160);
    ui_split_set_size(app.hsplit, FEEDS_W);
    ui_split_set_min(app.vsplit, 48, 60);
    ui_split_set_size(app.vsplit, ITEMS_H);
    app.status_h = ui_font_height(app.win) + 6;
    ui_on(app.feedlist, UI_CHANGED, on_feeds, NULL);
    ui_on(app.itemlist, UI_CHANGED, on_items, NULL);
    ui_on(app.itemlist, UI_ACTIVATE, on_item_activate, NULL);
    ui_on(app.view, UI_LINK, on_link, NULL);
    ui_on(app.view, UI_IMAGE, on_image, NULL);
    ui_on(app.hsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.vsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_timer(1000, true, reap, NULL);
    layout(w, h);
    return true;
}

// The feed list: $HOME/.rss-feeds. Without a usable HOME the list stays empty and Add is off.
static void load_feeds(void)
{
    app.marks = bm_new();
    const char *home = getenv("HOME");
    if (app.marks == NULL || home == NULL || home[0] != '/'
        || snprintf(app.path, sizeof app.path, "%s/" FEEDS_FILE, home) >= (int)sizeof app.path) {
        fprintf(stderr, "rss: no HOME: no feed list\n");
        return;
    }
    if (bm_load(app.marks, app.path) != 0)
        fprintf(stderr, "rss: %s: %s\n", app.path, strerror(errno));
    app.usable = true;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: rss\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "rss: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.watch_id = -1;
    app.sel = -1;
    load_feeds();
    if (!build()) {
        fprintf(stderr, "rss: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    reload_feeds();
    send_menu();
    ui_widget_focus(app.feedlist);
    if (app.nfeeds > 0) {
        ui_list_select(app.feedlist, 0, true);
        select_feed(0);
    } else {
        status(app.usable ? "No feeds: Feeds > Add Feed..." : "No HOME: the feed list is off");
    }
    ui_run();
    drop_job();
    for (int i = 0; i < app.nfeeds; i++)
        free_feed(&app.feeds[i]);
    bm_free(app.marks);
    ui_exit();
    return 0;
}
