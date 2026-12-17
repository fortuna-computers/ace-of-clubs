// web: the web browser (task 14.3h). One page at a time in the Markdown/HTML view, a toolbar
// with Back, Forward, Reload/Stop, Home and the address field, a status line. Each request runs
// on its own thread (web_load.c) and the UI collects it through a pipe it watches.
//
//   web [URL]
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wm_client.h>

#include "ui.h"
#include "ui_md.h"
#include "web_load.h"
#include "web_util.h"

#define WIN_W 480
#define WIN_H 320
#define TB_H 28
#define ST_H 16
#define HID_F5 0x3E
#define HID_ESC 0x29
#define HID_HOME 0x4A
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define BLANK "about:blank"

enum { M_LOC = 1, M_RELOAD, M_STOP, M_QUIT, M_BACK, M_FWD, M_HOME, M_COPY, M_SELALL };

static struct {
    ui_window *win;
    ui_widget *back, *fwd, *reload, *home, *addr, *md, *status;
    web_hist hist;
    char url[WEB_URL_MAX];          // the page shown ("" before the first one)
    char home_url[WEB_URL_MAX];
    web_job *job;                   // the request in flight, or NULL
    int watch_id, tick_id;
    char loading[WEB_URL_MAX];      // what the job is loading
    bool push;                      // the finished load is a new history entry
    int scroll;                     // where to put the page when it shows
    char anchor[128];               // or the heading to scroll to ("" none)
} app;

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
        { 0, 0, 0, 0, 0, "Page" },
        { 1, 0, M_LOC, WM_MOD_CTRL, 'l', "Open Location..." },
        { 1, 0, M_RELOAD, 0, WM_KEY_HID(HID_F5), "Reload" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Go" },
        { 1, back, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, fwd, M_FWD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_HOME, WM_MOD_ALT, WM_KEY_HID(HID_HOME), "Home" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static void sync_ui(void)
{
    ui_widget_enable(app.back, web_hist_can_back(&app.hist));
    ui_widget_enable(app.fwd, web_hist_can_forward(&app.hist));
    ui_widget_set_text(app.reload, app.job != NULL ? "Stop" : "Reload");
    send_menu();
}

static void layout(int w, int h)
{
    ui_widget_move(app.back, 2, 3, 24, 22);
    ui_widget_move(app.fwd, 28, 3, 24, 22);
    ui_widget_move(app.reload, 54, 3, 56, 22);
    ui_widget_move(app.home, 112, 3, 44, 22);
    ui_widget_move(app.addr, 160, 3, w - 162 > 40 ? w - 162 : 40, 22);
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

// Shows body as HTML (NULL charset: sniff). false: the box said nothing, the status did.
static bool show_html(const char *html, size_t len, const char *charset)
{
    if (ui_md_set_html(app.md, html, len, charset) < 0) {
        say("Can't show the page: %s%s", strerror(errno), "");
        return false;
    }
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
        ui_md_scroll_to_anchor(app.md, app.anchor);
    else
        ui_md_set_scroll(app.md, app.scroll);
}

static void shown(const char *url, bool ok_status, int status)
{
    snprintf(app.url, sizeof app.url, "%s", url);
    ui_widget_set_text(app.addr, url);
    if (app.push) {
        if (web_hist_visit(&app.hist, url) < 0)
            say("Not kept in the history: %s%s", strerror(errno), "");
    }
    place();
    set_title(ui_md_title(app.md));
    if (ok_status && status >= 400) {
        char text[32];
        snprintf(text, sizeof text, "HTTP %d", status);
        say("%s%s", text, "");
    } else if (ok_status) {
        say("Done%s%s", "", "");
    }
    sync_ui();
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
    const char *body = res->body != NULL ? res->body : "";
    switch (web_kind_of(type, body, res->body_len)) {
    case WEB_HTML:
        show_html(body, res->body_len, charset[0] != '\0' ? charset : NULL);
        break;
    case WEB_TEXT: {
        char *html = web_plain_html(body, res->body_len);
        if (html != NULL) {
            show_html(html, strlen(html), charset[0] != '\0' ? charset : NULL);
            free(html);
        }
        break;
    }
    case WEB_MARKDOWN:
        if (ui_md_set_text(app.md, body, res->body_len) < 0)
            say("Can't show the page: %s%s", strerror(errno), "");
        break;
    default: {
        char line[160];
        snprintf(line, sizeof line, "web can't show %s yet (downloads come later).", type);
        show_notice("Can't show this", line);
    }
    }
    shown(res->url, true, res->status);
}

// ---- Loading ----------------------------------------------------------------------------------

static void stop_job(void)
{
    if (app.job == NULL)
        return;
    ui_unwatch_fd(app.watch_id);
    ui_timer_cancel(app.tick_id);
    web_job_cancel(app.job);
    app.job = NULL;
}

static void on_done(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    web_result res;
    ui_unwatch_fd(app.watch_id);
    ui_timer_cancel(app.tick_id);
    web_job_finish(app.job, &res);
    app.job = NULL;
    show_result(&res);
    web_result_free(&res);
}

static void on_tick(int id, void *user)
{
    (void)id;
    (void)user;
    if (app.job == NULL)
        return;
    char text[WEB_URL_MAX + 40];
    snprintf(text, sizeof text, "Loading %s... %u KB", app.loading,
             (unsigned)(web_job_bytes(app.job) / 1024));
    ui_widget_set_text(app.status, text);
}

// Shows url. push: a new history entry; scroll/anchor: where the page lands.
static void navigate(const char *url, bool push, int scroll, const char *anchor)
{
    stop_job();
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
    app.job = web_job_start(url);
    if (app.job == NULL) {
        int e = errno;
        show_error(url, strerror(e));
        shown(url, false, 0);
        say("Can't start the request: %s%s", strerror(e), "");
        return;
    }
    app.watch_id = ui_watch_fd(web_job_fd(app.job), POLLIN, on_done, NULL);
    app.tick_id = ui_timer(250, true, on_tick, NULL);
    ui_widget_set_text(app.addr, url);
    on_tick(0, NULL);
    sync_ui();
}

static void remember_scroll(void)
{
    web_hist_set_scroll(&app.hist, ui_md_scroll(app.md));
}

static void go_typed(const char *text)
{
    char url[WEB_URL_MAX];
    if (web_address(text, url, sizeof url) < 0) {
        say("Can't open %s: %s", text, strerror(errno));
        return;
    }
    remember_scroll();
    navigate(url, true, 0, "");
    ui_widget_focus(app.md);
}

static void go_entry(const web_hist_entry *e)
{
    if (e != NULL)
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

static void do_reload(void)
{
    if (app.url[0] != '\0')
        navigate(app.url, false, ui_md_scroll(app.md), "");
}

static void do_stop(void)
{
    if (app.job == NULL)
        return;
    stop_job();
    ui_widget_set_text(app.addr, app.url);
    say("Stopped%s%s", "", "");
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
    const char *target = arg;
    if (target[0] == '#') {
        ui_md_scroll_to_anchor(app.md, target + 1);     // ENOENT: nothing to do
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
    case M_QUIT: ui_quit(); break;
    case M_BACK: do_back(); break;
    case M_FWD: do_forward(); break;
    case M_HOME: do_home(); break;
    case M_COPY: ui_widget_edit(app.md, UI_EDIT_COPY); break;
    case M_SELALL: ui_widget_edit(app.md, UI_EDIT_SELECT_ALL); break;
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
    app.win = ui_window_new("Web", WIN_W, WIN_H, UI_RESIZABLE);
    if (app.win != NULL) {
        app.back = tool("<");
        app.fwd = tool(">");
        app.reload = tool("Reload");
        app.home = tool("Home");
        app.addr = ui_field_new(app.win, 0, 0, 10, 10);
        app.md = ui_md_new(app.win, 0, 0, 10, 10, 0);
        app.status = ui_label_new(app.win, 0, 0, 10, ST_H, "");
    }
    if (app.win == NULL || app.back == NULL || app.fwd == NULL || app.reload == NULL || app.home == NULL
        || app.addr == NULL || app.md == NULL || app.status == NULL) {
        fprintf(stderr, "web: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ace_config_get("web", "home", BLANK, app.home_url, sizeof app.home_url);
    char home[WEB_URL_MAX];
    snprintf(home, sizeof home, "%s", app.home_url);
    if (web_address(home, app.home_url, sizeof app.home_url) < 0)
        snprintf(app.home_url, sizeof app.home_url, BLANK);

    ui_on(app.md, UI_LINK, on_link, NULL);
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
    web_hist_free(&app.hist);
    ui_exit();
    return 0;
}
