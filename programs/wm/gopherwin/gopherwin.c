// gopherwin: the Gopher browser window (task 17.1d). Menus and text pages
// shown in the Markdown view; Back, Forward, Home, Reload/Stop and an
// address field; fetches run on a worker thread (gopher_job.h) so the
// window never freezes.
//
//   gopherwin [URL]
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wm_client.h>

#include "gopher_hist.h"
#include "gopher_job.h"
#include "gopher_md.h"
#include "gopher_menu.h"
#include "gopher_net.h"
#include "gopher_url.h"
#include "ui.h"
#include "ui_md.h"

#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/gopher.md"
#define HOME_DEFAULT "gopher://gopher.floodgap.com/"
#define WIN_W 640
#define WIN_H 400
#define TB_H 30   // the toolbar row

#define HID_BACKSPACE 0x2A
#define HID_ESC 0x29
#define HID_HOME 0x4A
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F

enum { M_OPEN = 1, M_QUIT, M_COPY, M_SELALL, M_BACK, M_FORWARD, M_HOME, M_RELOAD, M_STOP, M_HELP };

// How a page that arrives joins the history.
typedef enum {
    NAV_NEW,      // a link, the address, Home: the current page goes Back, Forward is cleared
    NAV_BACK,     // the current page goes Forward
    NAV_FORWARD,  // the current page goes Back
    NAV_RELOAD,   // replaces the current page, same scroll
} nav_t;

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *root, *b_back, *b_fwd, *b_home, *b_reload, *addr, *md, *status;
    int status_h;
    // The page shown.
    bool has_cur;
    gopher_url_t cur;
    gopher_page_t *page;
    gopher_hist_t back, fwd;
    // The fetch running, if any.
    gopher_job *job;
    int msg_fd, watch_id;
    gopher_url_t want;     // what it fetches (also: what Reload retries before any page)
    bool has_want;
    nav_t nav;
    int scroll;            // where to put the page that arrives (Back/Forward/Reload)
    gopher_entry_t from;   // Back/Forward: the entry popped, put back if the fetch fails
} app;

// ---- Small helpers ------------------------------------------------------------------------------

static void status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void status(const char *fmt, ...)
{
    char text[GOPHER_URL_MAX + 64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

static bool is_menu(const gopher_url_t *u)
{
    return gopher_type_action(u->type) == GOPHER_ACT_MENU;
}

static bool can_show(const gopher_url_t *u)
{
    gopher_action_t a = gopher_type_action(u->type);
    return a == GOPHER_ACT_MENU || a == GOPHER_ACT_TEXT;
}

// Children are not waited for: a timer reaps them (as mdview does).
static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

static void start_help(void)
{
    char *argv[] = { HELP_PROG, HELP_PAGE, NULL };
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int err = posix_spawn(&pid, argv[0], NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    if (err != 0)
        status("Can't start %s: %s", argv[0], strerror(err));
}

// ---- Toolbar, menus, title ----------------------------------------------------------------------

static void send_menu(void)
{
    unsigned back = app.back.n > 0 ? 0 : WM_MENU_DISABLED;
    unsigned fwd = app.fwd.n > 0 ? 0 : WM_MENU_DISABLED;
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, WM_MOD_CTRL, 'l', "Open URL..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 0, 0, 0, 0, 0, "Go" },
        { 1, back, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, fwd, M_FORWARD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_HOME, WM_MOD_ALT, WM_KEY_HID(HID_HOME), "Home" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_RELOAD, WM_MOD_CTRL, 'r', "Reload" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "Gopher Help" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static void update_ui(void)
{
    ui_widget_enable(app.b_back, app.back.n > 0);
    ui_widget_enable(app.b_fwd, app.fwd.n > 0);
    ui_widget_set_text(app.b_reload, app.job != NULL ? "Stop" : "Reload");
    send_menu();
}

static void set_address(const gopher_url_t *u)
{
    char url[GOPHER_URL_MAX];
    gopher_url_format(u, url, sizeof url);
    ui_widget_set_text(app.addr, url);
}

// "HOST:PORT/1/dir - Gopher": the URL without its scheme.
static void set_title(void)
{
    char url[GOPHER_URL_MAX], title[GOPHER_URL_MAX + 16];
    gopher_url_format(&app.cur, url, sizeof url);
    const char *s = strncmp(url, "gopher://", 9) == 0 ? url + 9 : url;
    snprintf(title, sizeof title, "%s - Gopher", s);
    ui_window_set_title(app.win, title);
}

// ---- Pages and history --------------------------------------------------------------------------

// A Back/Forward entry whose page could not be shown goes back where it came from, without
// its page (the next try fetches it).
static void restore_entry(nav_t nav, gopher_entry_t *e)
{
    if (nav == NAV_BACK || nav == NAV_FORWARD)
        gopher_hist_push(nav == NAV_BACK ? &app.back : &app.fwd, &e->url, -1, e->pos, NULL);
    gopher_page_free(e->page);
    e->page = NULL;
}

// Show page (ours from now on) for u and file the old one by nav. false: out of memory (the
// page is freed, the old one stays).
static bool show(nav_t nav, const gopher_url_t *u, gopher_page_t *page, int scroll)
{
    int old_scroll = ui_md_scroll(app.md);   // set_text scrolls to the top
    size_t len = 0;
    char *md = is_menu(u) ? gmd_menu(page, &len) : gmd_text(page, &len);
    if (md == NULL || ui_md_set_text(app.md, md, len) < 0) {
        free(md);
        gopher_page_free(page);
        status("Out of memory");
        return false;
    }
    free(md);
    if (app.has_cur) {
        gopher_pos_t pos = { old_scroll, 0 };
        if (nav == NAV_RELOAD) {
            gopher_page_free(app.page);
        } else {
            gopher_hist_push(nav == NAV_BACK ? &app.fwd : &app.back, &app.cur, -1, pos, app.page);
        }
    }
    if (nav == NAV_NEW)
        gopher_hist_clear(&app.fwd);
    app.cur = *u;
    app.page = page;
    app.has_cur = true;
    ui_md_set_scroll(app.md, scroll);
    set_title();
    set_address(u);
    int items = 0;
    for (int i = 0; i < page->n; i++)
        items += !is_menu(u) || gopher_selectable(page, i);
    if (is_menu(u))
        status("%d item%s%s", items, items == 1 ? "" : "s", page->truncated ? ", cut at 1 MB" : "");
    else
        status("%d line%s%s", page->n, page->n == 1 ? "" : "s", page->truncated ? ", cut at 1 MB" : "");
    update_ui();
    return true;
}

static void on_msg(int fd, short revents, void *user);

// Wait for the job's last message and finish it. With data: its answer (see gopher_job_finish).
static gj_kind end_job(char **data, size_t *len, int *truncated, char *err, size_t err_size, gj_kind last)
{
    gj_msg m = { last, 0 };
    while (m.kind == GJ_PROGRESS)
        if (read(app.msg_fd, &m, sizeof m) != (ssize_t)sizeof m)
            m.kind = GJ_FAILED;   // the pipe broke: the join still waits for the thread
    ui_unwatch_fd(app.watch_id);
    gopher_job_finish(app.job, data, len, truncated, err, err_size);
    app.job = NULL;
    app.watch_id = -1;
    return m.kind;
}

// Stop the fetch running, if any, and forget it (its Back/Forward entry goes back).
static void drop_job(void)
{
    if (app.job == NULL)
        return;
    gopher_job_cancel(app.job);
    end_job(NULL, NULL, NULL, NULL, 0, GJ_PROGRESS);
    restore_entry(app.nav, &app.from);
}

static void fetch(const gopher_url_t *u, nav_t nav, int scroll)
{
    drop_job();
    app.want = *u;
    app.has_want = true;
    app.nav = nav;
    app.scroll = scroll;
    app.job = gopher_job_start(u, &app.msg_fd);
    if (app.job == NULL) {
        status("Can't start the fetch: %s", strerror(errno));
        restore_entry(nav, &app.from);
        update_ui();
        return;
    }
    app.watch_id = ui_watch_fd(app.msg_fd, POLLIN, on_msg, NULL);
    set_address(u);
    status("Loading %s...", u->host);
    update_ui();
}

// The page for a finished answer, or NULL (out of memory).
static gopher_page_t *parse(const gopher_url_t *u, char *data, size_t len, int truncated)
{
    size_t ulen = 0;
    errno = 0;
    char *utf8 = gmd_utf8(data != NULL ? data : "", len, &ulen);
    if (utf8 == NULL && errno != 0)
        return NULL;
    gopher_page_t *p = gopher_page_parse(is_menu(u) ? GOPHER_PARSE_MENU : GOPHER_PARSE_TEXT,
                                         utf8 != NULL ? utf8 : (data != NULL ? data : ""),
                                         utf8 != NULL ? ulen : len, truncated);
    free(utf8);
    return p;
}

static void on_msg(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    gj_msg m;
    if (read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        return;
    if (m.kind == GJ_PROGRESS) {
        status("Loading %s... %zu KB", app.want.host, m.total / 1024);
        return;
    }
    char *data = NULL, err[256] = "";
    size_t len = 0;
    int truncated = 0;
    end_job(&data, &len, &truncated, err, sizeof err, m.kind);
    char url[GOPHER_URL_MAX];
    gopher_url_format(&app.want, url, sizeof url);
    if (m.kind == GJ_DONE) {
        fprintf(stderr, "gopherwin: %s: %zu bytes\n", url, len);
        gopher_page_t *p = parse(&app.want, data, len, truncated);
        free(data);
        gopher_page_free(app.from.page);   // a Back/Forward entry fetched again had no page
        app.from.page = NULL;
        if (p == NULL) {
            status("Out of memory");
            restore_entry(app.nav, &app.from);
        } else if (!show(app.nav, &app.want, p, app.scroll)) {
            restore_entry(app.nav, &app.from);
        }
    } else {
        free(data);
        if (m.kind == GJ_CANCELLED) {
            fprintf(stderr, "gopherwin: %s: stopped\n", url);
            status("Stopped");
        } else {
            fprintf(stderr, "gopherwin: %s: %s\n", url, err);
            status("%s", err);
        }
        restore_entry(app.nav, &app.from);
    }
    if (app.has_cur)
        set_address(&app.cur);
    update_ui();
}

// Open u as a new page; items other than menus and text come in 17.1e.
static void open_url(const gopher_url_t *u)
{
    if (!can_show(u)) {
        char label[8];
        gopher_type_label(u->type, label);
        status("Not yet: %s", label);
        return;
    }
    drop_job();   // before app.from changes: a Back/Forward fetch running puts its entry back
    memset(&app.from, 0, sizeof app.from);
    fetch(u, NAV_NEW, 0);
}

static void go(nav_t nav)
{
    drop_job();
    gopher_entry_t e;
    if (gopher_hist_pop(nav == NAV_BACK ? &app.back : &app.fwd, &e) < 0) {
        update_ui();
        return;
    }
    if (e.page != NULL) {
        if (!show(nav, &e.url, e.page, e.pos.line)) {
            e.page = NULL;   // show freed it
            restore_entry(nav, &e);
            update_ui();
        }
        return;
    }
    app.from = e;
    fetch(&e.url, nav, e.pos.line);
}

static void reload(void)
{
    drop_job();
    if (app.has_cur) {
        memset(&app.from, 0, sizeof app.from);
        fetch(&app.cur, NAV_RELOAD, ui_md_scroll(app.md));
    } else if (app.has_want) {
        open_url(&app.want);
    }
}

static void go_home(void)
{
    char text[ACE_CONFIG_VALUE_MAX + 1];
    ace_config_get("gopher", "home", HOME_DEFAULT, text, sizeof text);
    gopher_url_t u;
    const char *why;
    if (gopher_url_parse(text, &u, &why) != 0) {
        status("Home page %s: %s", text, why);
        return;
    }
    open_url(&u);
}

// ---- Events -------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    gopher_url_t u;
    const char *why;
    if (gopher_url_parse(arg, &u, &why) != 0) {
        status("Can't open %s: %s", (const char *)arg, why);
        return;
    }
    open_url(&u);
}

static void on_address(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    const char *text = ui_widget_text(app.addr);
    gopher_url_t u;
    const char *why;
    if (gopher_url_parse(text, &u, &why) != 0) {
        status("Can't open %s: %s", text, why);
        return;
    }
    ui_widget_focus(app.md);
    open_url(&u);
}

static void focus_address(void)
{
    ui_widget_focus(app.addr);
    ui_field_select(app.addr, 0, strlen(ui_widget_text(app.addr)));
}

static void edit(ui_edit_cmd cmd)
{
    ui_widget *target = ui_window_focused(app.win) == app.addr ? app.addr : app.md;
    ui_widget_edit(target, cmd);   // 0 with nothing selected: harmless
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_OPEN: focus_address(); break;
    case M_QUIT: ui_quit(); break;
    case M_COPY: edit(UI_EDIT_COPY); break;
    case M_SELALL: edit(UI_EDIT_SELECT_ALL); break;
    case M_BACK: go(NAV_BACK); break;
    case M_FORWARD: go(NAV_FORWARD); break;
    case M_HOME: go_home(); break;
    case M_RELOAD: reload(); break;
    case M_STOP:
        if (app.job != NULL)
            gopher_job_cancel(app.job);   // GJ_CANCELLED follows
        break;
    case M_HELP: start_help(); break;
    }
}

static void on_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    if (w == app.b_back)
        go(NAV_BACK);
    else if (w == app.b_fwd)
        go(NAV_FORWARD);
    else if (w == app.b_home)
        go_home();
    else if (app.job != NULL)
        gopher_job_cancel(app.job);
    else
        reload();
}

// Backspace goes Back (the keys the page view and the buttons leave bubble here; the address
// field keeps its own).
static int root_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_KEY_DOWN) {
        const ui_key *k = arg;
        if (k->hid == HID_BACKSPACE && k->mods == 0) {
            go(NAV_BACK);
            return 1;
        }
    }
    return ui_default_proc(w, msg, arg);
}

static void layout(int w, int h)
{
    ui_widget_move(app.root, 0, 0, w, h);
    int x = 4;
    ui_widget *buttons[] = { app.b_back, app.b_fwd, app.b_home, app.b_reload };
    const int widths[] = { 56, 72, 56, 64 };
    for (int i = 0; i < 4; i++) {
        ui_widget_move(buttons[i], x, 3, widths[i], 24);
        x += widths[i] + 4;
    }
    ui_widget_move(app.addr, x, 4, w - x - 4 > 40 ? w - x - 4 : 40, 22);
    int mh = h - TB_H - app.status_h;
    ui_widget_move(app.md, 0, TB_H, w, mh > 40 ? mh : 40);
    ui_widget_move(app.status, 4, h - app.status_h + 2, w > 12 ? w - 8 : 4, app.status_h - 3);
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
    app.win = ui_window_new("Gopher", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.root = ui_widget_new(app.win, root_proc, 0, 0, w, h, 0);
    if (app.root == NULL)
        return false;
    app.b_back = ui_button_new(app.root, 0, 0, 1, 1, "Back");
    app.b_fwd = ui_button_new(app.root, 0, 0, 1, 1, "Forward");
    app.b_home = ui_button_new(app.root, 0, 0, 1, 1, "Home");
    app.b_reload = ui_button_new(app.root, 0, 0, 1, 1, "Reload");
    app.addr = ui_field_new(app.root, 0, 0, 1, 0);
    app.md = ui_md_new(app.root, 0, TB_H, w, 100, 0);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.b_back == NULL || app.b_fwd == NULL || app.b_home == NULL || app.b_reload == NULL || app.addr == NULL
        || app.md == NULL || app.status == NULL)
        return false;
    ui_field_set_max_length(app.addr, GOPHER_URL_MAX - 1);
    app.status_h = ui_font_height(app.win) + 6;
    ui_on(app.b_back, UI_CLICKED, on_button, NULL);
    ui_on(app.b_fwd, UI_CLICKED, on_button, NULL);
    ui_on(app.b_home, UI_CLICKED, on_button, NULL);
    ui_on(app.b_reload, UI_CLICKED, on_button, NULL);
    ui_on(app.addr, UI_ACTIVATE, on_address, NULL);
    ui_on(app.md, UI_LINK, on_link, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_timer(1000, true, reap, NULL);
    layout(w, h);
    return true;
}

int main(int argc, char **argv)
{
    gopher_url_t start;
    const char *why = NULL;
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) {
        fprintf(stderr, "usage: gopherwin [URL]\n");
        return 2;
    }
    if (argc == 2 && gopher_url_parse(argv[1], &start, &why) != 0) {
        fprintf(stderr, "gopherwin: %s: %s\nusage: gopherwin [URL]\n", argv[1], why);
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "gopherwin: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.watch_id = -1;
    gopher_hist_init(&app.back, GOPHER_HIST_MEM);
    gopher_hist_init(&app.fwd, GOPHER_HIST_MEM);
    if (!build()) {
        fprintf(stderr, "gopherwin: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    update_ui();
    ui_widget_focus(app.md);
    if (argc == 2)
        open_url(&start);
    else
        go_home();
    ui_run();
    drop_job();
    gopher_hist_clear(&app.back);
    gopher_hist_clear(&app.fwd);
    gopher_page_free(app.page);
    ui_exit();
    return 0;
}
