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
#include <strings.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "bookmarks.h"
#include "file_util.h"
#include "rss.h"
#include "image.h"
#include "rss_images.h"
#include "rss_job.h"
#include "rss_page.h"
#include "rss_read.h"
#include "ui.h"
#include "ui_bookmarks.h"
#include "ui_view.h"
#include "url.h"

#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/rss.md"
#define WEB_PROG "/sys/wm/web"
#define FEEDS_FILE ".rss-feeds"
#define READ_FILE ".rss-read"
#define DEFAULT_FEEDS "/sys/etc/rss/feeds"
#define DOT 8   // the unread dot is DOT x DOT pixels
#define WIN_W 700
#define WIN_H 440
#define FEEDS_W 150
#define ITEMS_H 130
#define DATE_GAP 20   // the dot icon's gap and the cell padding, around the widest date text
#define URL_MAX 1024

#define HID_ESC 0x29
#define HID_F5 0x3E
#define MAX_ROW 200
#define MAX_TODAY 500   // articles in the Today list

enum {
    M_ADD = 1, M_ORGANIZE, M_IMPORT, M_EXPORT, M_REFRESH, M_REFRESH_ALL, M_STOP, M_QUIT, M_OPEN, M_COPYLINK, M_IMAGES, M_UNREAD, M_ALLREAD, M_HELP, M_THEME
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
    char read_path[PATH_MAX];
    rss_read *read;         // which items were read
    int dot_unread, dot_read;   // the card slots of the two icons of the items list
    int all;                // Refresh All: the feed being fetched, -1: no run
    bool only_missing;      // the run loads the feeds not loaded yet (opening Today), not all
    bool today;             // the Today row is selected (then sel is -1)
    rss_today_ref tlist[MAX_TODAY];   // the rows of the items list while Today is shown
    int ntoday;
    bool rebuilding;        // show_today is filling the items list
    bool usable;            // $HOME is set: the list can be read and saved
    feed_t feeds[BM_MAX];
    int nfeeds;
    int sel;                // the selected feed, -1: none
    // The fetch running, if any.
    rss_job *job;
    int msg_fd, watch_id;
    char job_url[URL_MAX];
    char job_title[BM_TITLE_MAX + 1];
    // The pictures of the item page (17.14e): one raw fetch at a time, never while a feed loads.
    rss_images *imgs;
    rss_job *ijob;
    int imsg_fd;
    int iwatch_id;
    bool load_images;       // Item > Load Images; for the session only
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

// The row of the feeds list that is selected: 0 is Today, feed i is row i + 1; -1: none.
static int feed_row_index(void)
{
    return app.today ? 0 : app.sel >= 0 ? app.sel + 1 : -1;
}

// The item selected in the items list: its feed and index in it. False when none is.
static bool cur_item(int *feed, int *k)
{
    int row = ui_list_selected(app.itemlist);
    if (row < 0)
        return false;
    if (app.today) {
        if (row >= app.ntoday)
            return false;
        *feed = app.tlist[row].feed;
        *k = app.tlist[row].item;
        return true;
    }
    if (app.sel < 0 || app.feeds[app.sel].doc == NULL)
        return false;
    *feed = app.sel;
    *k = row;
    return true;
}

// The row of the items list showing item k of feed i, -1: it is not listed.
static int item_row(int i, int k)
{
    if (app.today) {
        for (int r = 0; r < app.ntoday; r++)
            if (app.tlist[r].feed == i && app.tlist[r].item == k)
                return r;
        return -1;
    }
    return i == app.sel ? k : -1;
}

static void send_menu(void)
{
    unsigned feed = app.sel >= 0 || app.today ? 0 : WM_MENU_DISABLED;
    unsigned add = app.usable ? 0 : WM_MENU_DISABLED;
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    unsigned all = app.nfeeds > 0 ? 0 : WM_MENU_DISABLED;
    int cf, ck;
    bool it = cur_item(&cf, &ck);
    unsigned item = it && app.feeds[cf].doc->items[ck].link[0] != '\0' ? 0 : WM_MENU_DISABLED;
    unsigned mark = it ? 0 : WM_MENU_DISABLED;
    unsigned markall = (app.sel >= 0 && app.feeds[app.sel].doc != NULL) || (app.today && app.ntoday > 0)
                           ? 0 : WM_MENU_DISABLED;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Feeds" },
        { 1, add, M_ADD, 0, 0, "Add Feed..." },
        { 1, add, M_ORGANIZE, 0, 0, "Organize Feeds..." },
        { 1, add, M_IMPORT, 0, 0, "Import OPML..." },
        { 1, all, M_EXPORT, 0, 0, "Export OPML..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, feed, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, all, M_REFRESH_ALL, WM_MOD_SHIFT, WM_KEY_HID(HID_F5), "Refresh All" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Item" },
        { 1, item, M_OPEN, 0, 0, "Open in Browser" },
        { 1, item, M_COPYLINK, 0, 0, "Copy Link" },
        { 1, app.load_images ? WM_MENU_CHECKED : 0, M_IMAGES, 0, 0, "Load Images" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, mark, M_UNREAD, 0, 0, "Mark Unread" },
        { 1, markall, M_ALLREAD, 0, 0, "Mark All Read" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "RSS Help" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// ---- Read state ---------------------------------------------------------------------------------

static bool item_read(int feed, int k)
{
    return rss_read_is(app.read, app.feeds[feed].url, app.feeds[feed].doc->items[k].key);
}

static int unread_count(int feed)
{
    const rss_doc *d = app.feeds[feed].doc;
    int n = 0;
    for (int k = 0; d != NULL && k < d->nitems; k++)
        if (!item_read(feed, k))
            n++;
    return n;
}

// The text of feed i in the feeds list: "Title (5)" with 5 items unread.
static void feed_row(int i, char *out, size_t size)
{
    int n = unread_count(i);
    if (n > 0)
        snprintf(out, size, "%s (%d)", feed_name(i), n);
    else
        snprintf(out, size, "%s", feed_name(i));
}

static void update_feed_row(int i)
{
    char text[MAX_ROW + 16];
    feed_row(i, text, sizeof text);
    ui_list_set_text(app.feedlist, i + 1, text);   // row 0 is Today
}

static void save_read(void)
{
    if (app.usable && rss_read_dirty(app.read) && rss_read_save(app.read, app.read_path) != 0)
        fprintf(stderr, "rss: %s: %s\n", app.read_path, strerror(errno));
}

// Mark item k of feed i read or unread, in the memory and on screen.
static void mark_item(int i, int k, bool read)
{
    if (rss_read_set(app.read, app.feeds[i].url, app.feeds[i].doc->items[k].key, read) != 0) {
        status("Can't remember the item: %s", strerror(errno));
        return;
    }
    int row = item_row(i, k);
    if (row >= 0)
        ui_list_set_icon(app.itemlist, row, item_read(i, k) ? app.dot_read : app.dot_unread);
    update_feed_row(i);
}

// ---- Items and the item page --------------------------------------------------------------------

static void images_drop(void);

static void clear_view(void)
{
    images_drop();
    ui_view_set_html(app.view, "", 0, "UTF-8");
}

static void show_page(int feed, int item)
{
    const rss_doc *d = app.feeds[feed].doc;
    size_t n = 0;
    images_drop();   // the old page's pictures
    char *html = rss_page_html(d, item, &n);
    if (html == NULL) {
        status("Can't show the item: %s", strerror(errno));
        return;
    }
    if (ui_view_set_html(app.view, html, n, "UTF-8") < 0)
        status("Can't show the item: %s", strerror(errno));
    free(html);
}

// Fill the items list with the loaded feed i and clear the page.
static void show_items(int i)
{
    const rss_doc *d = app.feeds[i].doc;
    ui_list_clear(app.itemlist);
    clear_view();
    const time_t now = time(NULL);
    for (int k = 0; k < d->nitems; k++) {
        char row[RSS_MAX_FIELD + 64], date[32];
        rss_date_text(d->items[k].date, d->items[k].date_raw, now, date, sizeof date);
        snprintf(row, sizeof row, "%s\t%s", date, d->items[k].title);
        if (ui_list_add(app.itemlist, row, k) < 0)
            break;
        ui_list_set_icon(app.itemlist, k, item_read(i, k) ? app.dot_read : app.dot_unread);
    }
}

// Fill the items list with today's articles of the loaded feeds. A selected article that is still
// there stays selected, with its page; otherwise the page is cleared.
static void show_today(void)
{
    const rss_doc *docs[BM_MAX];
    for (int i = 0; i < app.nfeeds; i++)
        docs[i] = app.feeds[i].doc;
    int pf = -1, pk = -1;
    cur_item(&pf, &pk);
    const time_t now = time(NULL);
    app.ntoday = rss_today_items(docs, app.nfeeds, now, app.tlist, MAX_TODAY);
    app.rebuilding = true;   // the reselect below must not show the page again
    ui_list_clear(app.itemlist);
    int keep = -1;
    for (int r = 0; r < app.ntoday; r++) {
        int f = app.tlist[r].feed, k = app.tlist[r].item;
        const rss_item *it = &app.feeds[f].doc->items[k];
        char row[BM_TITLE_MAX + RSS_MAX_FIELD + 80], date[32];
        rss_date_text(it->date, it->date_raw, now, date, sizeof date);
        snprintf(row, sizeof row, "%s\t%s: %s", date, feed_name(f), it->title);
        if (ui_list_add(app.itemlist, row, r) < 0) {
            app.ntoday = r;
            break;
        }
        ui_list_set_icon(app.itemlist, r, item_read(f, k) ? app.dot_read : app.dot_unread);
        if (f == pf && k == pk)
            keep = r;
    }
    if (keep >= 0)
        ui_list_select(app.itemlist, keep, true);
    else if (pf >= 0)
        clear_view();
    app.rebuilding = false;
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

// The status line while a fetch runs; kb < 0: no byte count yet.
static void fetching_status(long kb)
{
    char more[32] = "";
    if (kb >= 0)
        snprintf(more, sizeof more, " %ld KB", kb);
    if (app.all >= 0 && app.only_missing)
        status("Loading feeds %d/%d: %s...%s", app.all + 1, app.nfeeds, app.job_title, more);
    else if (app.all >= 0)
        status("Refreshing %d/%d: %s...%s", app.all + 1, app.nfeeds, app.job_title, more);
    else
        status("Fetching %s...%s", app.job_title, more);
}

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
    app.all = -1;   // a run of Refresh All ends with the fetch
    rss_job_cancel(app.job);
    end_job(NULL, NULL, 0, RJ_PROGRESS);
}

static void start_job(const char *url, const char *title, bool adding)
{
    drop_job();
    images_drop();   // feeds first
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
    fetching_status(-1);
    send_menu();
}

// ---- Pictures -----------------------------------------------------------------------------------

#define IMAGE_MAX (1024 * 1024)

static void on_imsg(int fd, short revents, void *user);

static void images_status(void)
{
    int done, total;
    if (rss_images_progress(app.imgs, &done, &total))
        status("Images %d/%d", done, total);
}

// Wait for the picture job's last message and finish it (the arguments as rss_job_finish_raw).
static rj_kind end_ijob(char **data, size_t *len, char *ctype, size_t ctype_size, char *err, size_t err_size,
                        rj_kind last)
{
    rj_msg m = { last, 0 };
    while (m.kind == RJ_PROGRESS)
        if (read(app.imsg_fd, &m, sizeof m) != (ssize_t)sizeof m)
            m.kind = RJ_FAILED;
    ui_unwatch_fd(app.iwatch_id);
    rss_job_finish_raw(app.ijob, data, len, ctype, ctype_size, err, err_size);
    app.ijob = NULL;
    app.iwatch_id = -1;
    return m.kind;
}

// Forget the page's pictures: stop the fetch in flight and empty the queue.
static void images_drop(void)
{
    if (app.ijob != NULL) {
        rss_job_cancel(app.ijob);
        end_ijob(NULL, NULL, NULL, 0, NULL, 0, RJ_PROGRESS);
    }
    rss_images_reset(app.imgs);
}

// Start the next queued picture, unless a job runs. A picture that can't even start fails here.
static void images_pump(void)
{
    ri_req r;
    while (app.ijob == NULL && app.job == NULL && rss_images_next(app.imgs, &r)) {
        app.ijob = rss_job_start_raw(r.url, IMAGE_MAX, &app.imsg_fd);
        if (app.ijob != NULL) {
            app.iwatch_id = ui_watch_fd(app.imsg_fd, POLLIN, on_imsg, NULL);
            images_status();
            return;
        }
        fprintf(stderr, "rss: image %s: %s\n", r.url, strerror(errno));
        ui_view_image_failed(app.view, r.index);
        rss_images_done(app.imgs, NULL, 0);
    }
}

// A picture's job ended: convert it for the view (here, on the UI thread), then the next one.
static void on_imsg(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    rj_msg m;
    if (read(app.imsg_fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = RJ_FAILED;
    if (m.kind == RJ_PROGRESS)
        return;
    const ri_req *r = rss_images_running(app.imgs);
    int index = r != NULL ? r->index : -1, max_w = r != NULL ? r->max_w : 0, max_h = r != NULL ? r->max_h : 0;
    char url[URL_MAX] = "";
    if (r != NULL)
        snprintf(url, sizeof url, "%s", r->url);
    char *data = NULL, ctype[96], err[256] = "";
    size_t len = 0;
    rj_kind kind = end_ijob(&data, &len, ctype, sizeof ctype, err, sizeof err, m.kind);
    void *fvb = NULL;
    size_t fvb_n = 0;
    if (kind != RJ_DONE || data == NULL) {
        if (err[0] == '\0')
            snprintf(err, sizeof err, "failed");
    } else if (strncasecmp(ctype, "text/", 5) == 0) {
        snprintf(err, sizeof err, "not an image (%.60s)", ctype);
    } else if (img_convert(data, len, max_w, max_h, ui_color(UI_COLOR_FIELD), IMG_DITHER_FS, &fvb, &fvb_n, NULL,
                           NULL) < 0) {
        snprintf(err, sizeof err, "can't decode it: %s", strerror(errno));
    }
    free(data);
    if (fvb != NULL && ui_view_set_image(app.view, index, fvb, fvb_n) < 0) {
        snprintf(err, sizeof err, "can't show it: %s", strerror(errno));
        free(fvb);
        fvb = NULL;
    }
    if (fvb == NULL) {
        fprintf(stderr, "rss: image %s: %s\n", url, err);
        ui_view_image_failed(app.view, index);
    }
    rss_images_done(app.imgs, fvb, fvb_n);
    free(fvb);
    images_status();
    images_pump();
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
    ui_list_add(app.feedlist, "Today", -1);   // row 0: not a feed, not in the file
    for (int i = 0; i < app.nfeeds; i++) {
        char text[MAX_ROW + 16];
        feed_row(i, text, sizeof text);
        ui_list_add(app.feedlist, text, i);
    }
    app.sel = want[0] != '\0' ? find_feed(want) : -1;
    if (app.today) {   // the feeds' numbers changed: list the articles again
        ui_list_select(app.feedlist, 0, true);
        show_today();
    } else if (app.sel >= 0) {
        ui_list_select(app.feedlist, app.sel + 1, true);
    } else {
        ui_list_clear(app.itemlist);
        clear_view();
    }
}

// The feed i became the selected one: its items, or a fetch.
static void select_feed(int i)
{
    save_read();   // the feed changes: not on every click, the SD card is slow
    if (app.all >= 0 && app.only_missing)
        drop_job();   // the load for Today ends when the selection leaves it
    app.sel = i;
    app.today = false;
    app.ntoday = 0;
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
static void refresh_all_from(int from, bool only_missing);

static void refresh(void)
{
    if (app.today)
        refresh_all_from(0, false);
    else if (app.sel >= 0)
        start_job(app.feeds[app.sel].url, feed_name(app.sel), false);
}

// Refresh All: fetch feed `from` and then, as each ends, the next ones. A feed that can't start
// is skipped; the run ends after the last. only_missing: only the feeds not loaded yet (what
// opening Today does).
static void refresh_all_from(int from, bool only_missing)
{
    for (int i = from; i < app.nfeeds; i++) {
        if (only_missing && app.feeds[i].doc != NULL)
            continue;
        start_job(app.feeds[i].url, feed_name(i), false);
        if (app.job != NULL) {
            app.all = i;   // start_job ended any run: this is the new position
            app.only_missing = only_missing;
            fetching_status(-1);
            return;
        }
    }
    app.all = -1;
    save_read();
    if (app.today)
        status("Today: %d article%s", app.ntoday, app.ntoday == 1 ? "" : "s");
    else
        status("Refreshed %d feed%s", app.nfeeds, app.nfeeds == 1 ? "" : "s");
}

// The Today row became the selected one: today's articles of the loaded feeds, and a load of
// the feeds that are not loaded yet.
static void select_today(void)
{
    save_read();
    app.sel = -1;
    app.today = true;
    app.ntoday = 0;
    ui_list_clear(app.itemlist);
    clear_view();
    show_today();
    refresh_all_from(0, true);   // ends at once, with the count in the status line, when all are loaded
    send_menu();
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
    update_feed_row(i);
    ui_list_select(app.feedlist, i + 1, true);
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
        fetching_status((long)(m.total / 1024));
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
            images_pump();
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
            update_feed_row(i);
            if (app.today) {
                show_today();   // the new articles join the list
            } else if (i == app.sel) {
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
        app.all = -1;
        save_read();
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
    if (app.all >= 0)
        refresh_all_from(app.all + 1, app.only_missing);
    images_pump();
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
        ui_list_select(app.feedlist, i + 1, true);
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
        ui_list_select(app.feedlist, pick + 1, true);
        select_feed(pick);
    } else if (!app.today) {
        select_feed(app.sel);
    }
}

// ---- OPML ---------------------------------------------------------------------------------------

#define OPML_FILTER "OPML|*.opml;*.xml|All files|*"
#define OPML_MAX (1024 * 1024)

// The list may have grown during this import, before reload_feeds: ask the bookmarks.
static bool in_marks(const char *url)
{
    for (int i = 0; i < bm_count(app.marks); i++)
        if (strcmp(bm_url(app.marks, i), url) == 0)
            return true;
    return false;
}

static void import_opml(void)
{
    char path[256] = "";
    if (ui_file_dialog_run(app.win, UI_FILE_OPEN, "Import OPML", OPML_FILTER, path, sizeof path) != UI_ID_OK)
        return;
    size_t len;
    char *text = file_read_all(path, OPML_MAX, &len);
    if (text == NULL) {
        char msg[300];
        snprintf(msg, sizeof msg, "Can't read %s: %s", path, strerror(errno));
        ui_message_box_run(app.win, "Import OPML", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    rss_outline *o;
    int n;
    char err[128];
    int rc = rss_opml_parse(text, len, &o, &n, err, sizeof err);
    int saved_errno = errno;
    free(text);
    if (rc != 0) {
        char msg[300];
        snprintf(msg, sizeof msg, "%.100s: %.127s", path, saved_errno == EBADMSG ? err : strerror(saved_errno));
        ui_message_box_run(app.win, "Import OPML", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    int added = 0, known = 0, full = 0;
    for (int i = 0; i < n; i++) {
        if (strncmp(o[i].url, "http://", 7) != 0 && strncmp(o[i].url, "https://", 8) != 0)
            continue;   // not something this reader can fetch
        if (in_marks(o[i].url)) {
            known++;
        } else if (bm_add(app.marks, o[i].url, o[i].title[0] ? o[i].title : o[i].url) == 0) {
            added++;
        } else {
            full++;
        }
    }
    rss_opml_free(o, n);
    if (added > 0 && bm_save(app.marks, app.path) != 0) {
        char msg[300];
        snprintf(msg, sizeof msg, "Can't save the feed list: %s", strerror(errno));
        ui_message_box_run(app.win, "Import OPML", msg, UI_MB_OK | UI_MB_ERROR);
    }
    if (added > 0)
        reload_feeds();
    char msg[200];
    int k = snprintf(msg, sizeof msg, "Imported %d feed%s (%d already in the list)", added, added == 1 ? "" : "s", known);
    if (full > 0)
        snprintf(msg + k, sizeof msg - (size_t)k, ".\nThe list is full (%d feeds): %d not imported", BM_MAX, full);
    ui_message_box_run(app.win, "Import OPML", msg, UI_MB_OK | (full > 0 ? UI_MB_WARNING : UI_MB_INFO));
}

static void export_opml(void)
{
    int n = bm_count(app.marks);
    rss_outline *o = calloc((size_t)n + 1, sizeof *o);
    char path[256] = "feeds.opml";
    if (o == NULL) {
        status("Out of memory");
        return;
    }
    if (ui_file_dialog_run(app.win, UI_FILE_SAVE, "Export OPML", OPML_FILTER, path, sizeof path) != UI_ID_OK) {
        free(o);
        return;
    }
    for (int i = 0; i < n; i++) {
        o[i].url = (char *)bm_url(app.marks, i);
        o[i].title = (char *)bm_title(app.marks, i);
    }
    size_t len;
    char *text = rss_opml_write(o, n, "Ace of Clubs feeds", &len);
    free(o);
    char tmp[300];
    FILE *f = NULL;
    bool ok = false;
    if (text != NULL && snprintf(tmp, sizeof tmp, "%s.tmp", path) < (int)sizeof tmp && (f = fopen(tmp, "w")) != NULL) {
        ok = fwrite(text, 1, len, f) == len;
        ok = fclose(f) == 0 && ok;
        ok = ok && rename(tmp, path) == 0;
        if (!ok)
            remove(tmp);
    }
    int saved_errno = errno;
    free(text);
    char msg[300];
    if (ok) {
        snprintf(msg, sizeof msg, "Exported %d feed%s to %s", n, n == 1 ? "" : "s", path);
        ui_message_box_run(app.win, "Export OPML", msg, UI_MB_OK | UI_MB_INFO);
    } else {
        snprintf(msg, sizeof msg, "Can't write %s: %s", path, strerror(saved_errno));
        ui_message_box_run(app.win, "Export OPML", msg, UI_MB_OK | UI_MB_ERROR);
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
    int f, k;
    return cur_item(&f, &k) ? app.feeds[f].doc->items[k].link : NULL;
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

// The view wants a picture of the item page: from the cache, or queued for the picture job.
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_view_image_req *r = arg;
    const void *fvb = NULL;
    size_t n = 0;
    const char *why = "Load Images is off";
    ri_result res = app.load_images
        ? rss_images_request(app.imgs, r->index, item_link(), r->src, r->max_w, r->max_h, &fvb, &n, &why)
        : RI_FAIL;
    if (res == RI_QUEUED) {
        images_pump();
        return;
    }
    if (res == RI_HIT && ui_view_set_image(w, r->index, fvb, n) == 0)
        return;
    if (app.load_images && res == RI_FAIL)
        fprintf(stderr, "rss: image %s: %s\n", r->src, why);
    ui_view_image_failed(w, r->index);
}

static void on_feeds(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int row = ui_list_selected(app.feedlist);
    if (row == feed_row_index())
        return;
    if (row == 0)
        select_today();
    else
        select_feed(row - 1);
}

static void on_items(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    if (app.rebuilding)
        return;
    int f, k;
    if (cur_item(&f, &k)) {
        show_page(f, k);
        mark_item(f, k, true);
    }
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
    case M_IMPORT: import_opml(); break;
    case M_EXPORT: export_opml(); break;
    case M_REFRESH: refresh(); break;
    case M_REFRESH_ALL: refresh_all_from(0, false); break;
    case M_UNREAD: {
        int f, k;
        if (cur_item(&f, &k))
            mark_item(f, k, false);
        break;
    }
    case M_ALLREAD:
        if (app.today)
            for (int r = 0; r < app.ntoday; r++)
                mark_item(app.tlist[r].feed, app.tlist[r].item, true);
        else if (app.sel >= 0 && app.feeds[app.sel].doc != NULL)
            for (int k = 0; k < app.feeds[app.sel].doc->nitems; k++)
                mark_item(app.sel, k, true);
        break;
    case M_STOP:
        if (app.job != NULL)
            rss_job_cancel(app.job);   // RJ_CANCELLED follows
        break;
    case M_QUIT: ui_quit(); break;
    case M_OPEN: open_item(); break;
    case M_COPYLINK: copy_link(); break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "rss", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.view, &t);
        break;
    }
    case M_IMAGES: {
        app.load_images = !app.load_images;
        send_menu();
        int f, k;
        if (cur_item(&f, &k))
            show_page(f, k);   // the page asks for its pictures again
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

// ---- Icons --------------------------------------------------------------------------------------

// The two icons of the items list as FVB images (4 bits a pixel, color 0 transparent): a dot
// for an unread item, and nothing for a read one, so the Date column lines up.
static int upload_dot(int *slot, bool dot)
{
    unsigned char img[9 + DOT / 2 * DOT] = { 'F', 'B', 1, DOT, 0, DOT, 0, 0, 0 };
    if (dot) {
        static const char *art[DOT] = { "..bbbb..", ".bbbbbb.", "bbbbbbbb", "bbbbbbbb",
                                        "bbbbbbbb", "bbbbbbbb", ".bbbbbb.", "..bbbb.." };
        for (int y = 0; y < DOT; y++)
            for (int x = 0; x < DOT; x++)
                if (art[y][x] == 'b')
                    img[9 + y * (DOT / 2) + x / 2] |= (unsigned char)(x % 2 == 0 ? 8 << 4 : 8);   // palette 8: red
    }
    if (*slot < 0)
        *slot = wm_image_alloc();
    return *slot < 0 ? -1 : wm_upload(*slot, img, sizeof img);
}

static void upload_icons(void)
{
    if (upload_dot(&app.dot_unread, true) < 0 || upload_dot(&app.dot_read, false) < 0)
        fprintf(stderr, "rss: icons: %s\n", strerror(errno));
}

// The WM lost the card's images (kshell): upload them again.
static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    upload_icons();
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
    ui_text_theme theme;
    ui_theme_for("rss", "light", &theme);
    ui_view_set_theme(app.view, &theme);
    const ui_list_column cols[] = { { "Date", ui_text_width(app.itemlist, "0000-00-00 00:00") + DOT + DATE_GAP, UI_ALIGN_LEFT }, { "Title", 0, UI_ALIGN_LEFT } };
    ui_list_set_columns(app.itemlist, cols, 2);
    app.dot_unread = app.dot_read = -1;
    upload_icons();
    if (app.dot_unread >= 0 && app.dot_read >= 0)
        ui_list_set_icon_size(app.itemlist, DOT, DOT);
    else
        app.dot_unread = app.dot_read = -1;   // no icons: the rows show no dot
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
    ui_on(app.win, UI_LOST, on_lost, NULL);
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
    // A missing list starts as a copy of the ROM's default feeds.
    bool from_rom = false;
    if (bm_load_or_default(app.marks, app.path, DEFAULT_FEEDS, &from_rom) != 0)
        fprintf(stderr, "rss: %s: %s\n", app.path, strerror(errno));
    else if (from_rom && bm_save(app.marks, app.path) != 0)
        fprintf(stderr, "rss: %s: %s\n", app.path, strerror(errno));
    app.usable = true;
    if (snprintf(app.read_path, sizeof app.read_path, "%s/" READ_FILE, home) < (int)sizeof app.read_path
        && rss_read_load(app.read, app.read_path) != 0)
        fprintf(stderr, "rss: %s: %s\n", app.read_path, strerror(errno));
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
    app.all = -1;
    app.iwatch_id = -1;
    app.load_images = true;
    app.imgs = rss_images_new();
    app.read = rss_read_new();
    if (app.read == NULL || app.imgs == NULL) {
        fprintf(stderr, "rss: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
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
        ui_list_select(app.feedlist, 1, true);   // row 0 is Today
        select_feed(0);
    } else {
        status(app.usable ? "No feeds: Feeds > Add Feed..." : "No HOME: the feed list is off");
    }
    ui_run();
    drop_job();
    images_drop();
    rss_images_free(app.imgs);
    save_read();
    for (int i = 0; i < app.nfeeds; i++)
        free_feed(&app.feeds[i]);
    bm_free(app.marks);
    rss_read_free(app.read);
    ui_exit();
    return 0;
}
