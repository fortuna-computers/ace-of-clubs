// gemini: the Gemini browser window (task 17.19c1). Gemtext pages shown in the Markdown view;
// Back, Forward, Home, Reload/Stop and an address field; fetches run on a worker thread
// (gemini_job.h) so the window never freezes. Built like gopherwin (programs/wm/gopherwin).
//
//   gemini [URL]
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

#include "gemini_hist.h"
#include "gemini_job.h"
#include "gemini_known.h"
#include "gemini_md.h"
#include "gemini_resp.h"
#include "gemini_text.h"
#include "gemini_url.h"
#include "ui.h"
#include "ui_view.h"

#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/gemini.md"
#define GOPHER_PROG "/sys/wm/gopherwin"
#define WEB_PROG "/sys/wm/web"
#define HOME_DEFAULT "gemini://geminiprotocol.net/"
#define KNOWN_FILE ".gemini-known-hosts"
#define MAX_REDIRECTS 5
#define WIN_W 640
#define WIN_H 400
#define TB_H 30   // the toolbar row

#define HID_BACKSPACE 0x2A
#define HID_ESC 0x29
#define HID_HOME 0x4A
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F

enum {
    M_OPEN = 1, M_QUIT, M_COPY, M_SELALL, M_COPYURL,
    M_BACK, M_FORWARD, M_HOME, M_RELOAD, M_STOP, M_HELP,
};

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
    // The page shown: its URL and its Markdown (the history keeps it when we leave).
    bool has_cur;
    char cur[GEMINI_URL_MAX];
    char *cur_md;
    size_t cur_md_len;
    gemini_hist_t back, fwd;
    // The fetch running, if any.
    gemini_job *job;
    int msg_fd, watch_id;
    char want[GEMINI_URL_MAX];   // what it fetches (also: what Reload retries before any page)
    gemini_url_t wanted;         // want, parsed
    nav_t nav;
    int scroll;                  // where to put the page that arrives (Back/Forward/Reload)
    int redirects;               // followed so far for this navigation
    gemini_entry_t from;         // Back/Forward: the entry popped, put back if the fetch fails
    // The trust-on-first-use store.
    gemini_known_list known;
    char known_path[256];        // empty without $HOME: nothing is saved
} app;

// ---- Small helpers ------------------------------------------------------------------------------

static void status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void status(const char *fmt, ...)
{
    char text[GEMINI_URL_MAX + 64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

// Children are not waited for: a timer reaps them (as mdview does).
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

static void start_help(void)
{
    char *argv[] = { HELP_PROG, HELP_PAGE, NULL };
    int err = spawn(argv);
    if (err != 0)
        status("Can't start %s: %s", argv[0], strerror(err));
}

// text with "gemini://" in front when it names no scheme: "host/path" is a Gemini address.
static void with_scheme(const char *text, char *out, size_t size)
{
    if (strstr(text, "://") != NULL)
        snprintf(out, size, "%s", text);
    else
        snprintf(out, size, "gemini://%s", text);
}

// ---- Toolbar, menus, title ----------------------------------------------------------------------

static void send_menu(void)
{
    unsigned back = app.back.n > 0 ? 0 : WM_MENU_DISABLED;
    unsigned fwd = app.fwd.n > 0 ? 0 : WM_MENU_DISABLED;
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    unsigned page = app.has_cur ? 0 : WM_MENU_DISABLED;   // the empty start page has no URL to copy
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, WM_MOD_CTRL, 'l', "Open Location..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, page, M_COPYURL, 0, 0, "Copy Page URL" },
        { 0, 0, 0, 0, 0, "Go" },
        { 1, back, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, fwd, M_FORWARD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_HOME, WM_MOD_ALT, WM_KEY_HID(HID_HOME), "Home" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_RELOAD, WM_MOD_CTRL, 'r', "Reload" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "Gemini Help" },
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

static void set_title(void)
{
    char title[GEMINI_URL_MAX + 16];
    snprintf(title, sizeof title, "Gemini - %s", app.cur);
    ui_window_set_title(app.win, title);
}

// ---- Pages and history --------------------------------------------------------------------------

// A Back/Forward entry whose page could not be shown goes back where it came from, without its
// Markdown (the next try fetches it). The entry is spent after this.
static void restore_entry(nav_t nav, gemini_entry_t *e)
{
    if ((nav == NAV_BACK || nav == NAV_FORWARD) && e->url[0] != '\0')
        gemini_hist_push(nav == NAV_BACK ? &app.back : &app.fwd, e->url, e->scroll, NULL, 0);
    free(e->md);
    memset(e, 0, sizeof *e);
}

// md (ours from now on) for url becomes the current page: the old one is filed by nav.
static void commit(nav_t nav, const char *url, char *md, size_t md_len, int scroll, int old_scroll)
{
    if (app.has_cur) {
        if (nav == NAV_RELOAD)
            free(app.cur_md);
        else
            gemini_hist_push(nav == NAV_BACK ? &app.fwd : &app.back, app.cur, old_scroll, app.cur_md,
                             app.cur_md_len);
    }
    if (nav == NAV_NEW)
        gemini_hist_clear(&app.fwd);
    snprintf(app.cur, sizeof app.cur, "%s", url);
    app.cur_md = md;
    app.cur_md_len = md_len;
    app.has_cur = true;
    ui_view_set_scroll(app.md, scroll);
    set_title();
    ui_widget_set_text(app.addr, app.cur);
}

// Show md (ours from now on) for url and file the old page by nav. false: out of memory (md is
// freed, the old page stays).
static bool show(nav_t nav, const char *url, char *md, size_t md_len, int scroll)
{
    int old_scroll = ui_view_scroll(app.md);   // set_markdown scrolls to the top
    if (md == NULL || ui_view_set_markdown(app.md, md, md_len) < 0) {
        free(md);
        status("Out of memory");
        return false;
    }
    commit(nav, url, md, md_len, scroll, old_scroll);
    update_ui();
    return true;
}

static void on_msg(int fd, short revents, void *user);

// Wait for the job's last message and finish it, giving its results (see gemini_job_finish).
static gj_kind end_job(char **data, size_t *len, int *truncated, gemini_resp_t *resp, int *verdict,
                       char *hostport, char *err, size_t err_size, gj_kind last)
{
    gj_msg m = { last, 0 };
    while (m.kind == GJ_PROGRESS)
        if (read(app.msg_fd, &m, sizeof m) != (ssize_t)sizeof m)
            m.kind = GJ_FAILED;   // the pipe broke: the join still waits for the thread
    ui_unwatch_fd(app.watch_id);
    gemini_job_finish(app.job, data, len, truncated, resp, verdict, hostport, err, err_size);
    app.job = NULL;
    app.watch_id = -1;
    return m.kind;
}

// Stop the fetch running, if any, and forget it (its Back/Forward entry goes back).
static void drop_job(void)
{
    if (app.job == NULL)
        return;
    gemini_job_cancel(app.job);
    end_job(NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, GJ_PROGRESS);
    restore_entry(app.nav, &app.from);
}

// Fetch url (a copy is made: it may point into app.want). redirects: how many 3x answers led here.
static void fetch(const char *given, nav_t nav, int scroll, int redirects)
{
    char url[GEMINI_URL_MAX];
    snprintf(url, sizeof url, "%s", given);
    drop_job();
    gemini_url_t u;
    const char *why;
    if (gemini_url_parse(url, &u, &why) != 0) {
        status("Can't open %s: %s", url, why);
        restore_entry(nav, &app.from);
        update_ui();
        return;
    }
    if (gemini_url_format(&u, app.want, sizeof app.want) >= sizeof app.want) {
        app.want[0] = '\0';
        status("Can't open %.60s...: URL too long", url);
        restore_entry(nav, &app.from);
        update_ui();
        return;
    }
    app.wanted = u;
    app.nav = nav;
    app.scroll = scroll;
    app.redirects = redirects;
    app.job = gemini_job_start(&u, &app.known, &app.msg_fd);
    if (app.job == NULL) {
        status("Can't start the fetch: %s", strerror(errno));
        restore_entry(nav, &app.from);
        update_ui();
        return;
    }
    app.watch_id = ui_watch_fd(app.msg_fd, POLLIN, on_msg, NULL);
    ui_widget_set_text(app.addr, app.want);
    status("Loading %s...", u.host);
    update_ui();
}

// ---- What an answer becomes ---------------------------------------------------------------------

// The page md (ours) is the answer: show it, or put the Back/Forward entry back.
static void present(char *md, size_t md_len, const char *summary)
{
    if (!show(app.nav, app.want, md, md_len, app.scroll)) {
        restore_entry(app.nav, &app.from);
        return;
    }
    free(app.from.md);   // a Back/Forward entry fetched again had no Markdown
    memset(&app.from, 0, sizeof app.from);
    status("%s", summary);
}

// An error or notice page for the URL fetched.
static void present_notice(const char *title, const char *text, const char *summary)
{
    size_t n = 0;
    char *md = gmd_notice(title, text, app.want, &n);
    present(md, n, summary);
}

static void count_gemtext(const char *body, size_t len, int *lines, int *links)
{
    gt_state st = { 0 };
    gt_line l;
    const char *p = body;
    *lines = *links = 0;
    while (gemini_text_next(&st, &p, body + len, &l)) {
        (*lines)++;
        if (l.kind == GT_LINK)
            (*links)++;
    }
}

// Status 10/11: ask, then fetch the same URL with the answer as its query. Cancel leaves the
// page as it was.
static void answer_input(const gemini_resp_t *r)
{
    char answer[GEMINI_META_MAX + 1], prompt[GEMINI_META_MAX + 1];
    nav_t nav = app.nav;
    int scroll = app.scroll;
    gemini_url_t u = app.wanted;
    snprintf(prompt, sizeof prompt, "%s", r->meta[0] != '\0' ? r->meta : "Input:");
    if (ui_input_box_run(app.win, "Input", prompt, "", r->status == 11 ? UI_IB_PASSWORD : 0, answer,
                         sizeof answer) != UI_ID_OK
        || answer[0] == '\0') {
        restore_entry(nav, &app.from);
        status("Input cancelled");
        return;
    }
    gemini_query_encode(answer, u.query, sizeof u.query);
    char url[GEMINI_URL_MAX];
    gemini_url_format(&u, url, sizeof url);
    fetch(url, nav, scroll, 0);
}

// Status 3x: follow it, to a gemini:// target only, at most MAX_REDIRECTS times.
static void follow_redirect(const gemini_resp_t *r)
{
    char target[GEMINI_URL_MAX], scheme[16];
    if (app.redirects >= MAX_REDIRECTS) {
        present_notice("Too many redirects", "The server sent the browser round in circles.", "Too many redirects");
        return;
    }
    if (gemini_url_resolve(&app.wanted, r->meta, target, sizeof target) != 0) {
        present_notice("Bad redirect", r->meta, "Bad redirect");
        return;
    }
    if (gemini_url_scheme(target, scheme, sizeof scheme) == NULL || strcmp(scheme, "gemini") != 0) {
        char text[GEMINI_URL_MAX + 64];
        snprintf(text, sizeof text, "The server redirects to a page that is not on Gemini: %s", target);
        present_notice("Redirect not followed", text, "Redirect not followed");
        return;
    }
    fetch(target, app.nav, app.scroll, app.redirects + 1);
}

// A 2x answer by its MIME type; data is ours.
static void show_success(char *data, size_t len, int truncated, const gemini_resp_t *r)
{
    char type[64], charset[32], summary[96];
    gemini_mime(r->meta, type, sizeof type, charset, sizeof charset);
    size_t n = 0;
    char *md;
    if (strcmp(type, "text/gemini") == 0) {
        int lines, links;
        count_gemtext(data, len, &lines, &links);
        snprintf(summary, sizeof summary, "%d line%s, %d link%s%s", lines, lines == 1 ? "" : "s", links,
                 links == 1 ? "" : "s", truncated ? ", cut at 1 MB" : "");
        md = gmd_page(data, len, &app.wanted, &n);
    } else if (strncmp(type, "text/", 5) == 0) {
        snprintf(summary, sizeof summary, "%s, %zu KB%s", type, (len + 1023) / 1024, truncated ? ", cut at 1 MB" : "");
        md = gmd_plain(data, len, &n);
    } else {
        // Saving other types and showing images is task 17.19c2.
        status("Not yet: %s", type);
        restore_entry(app.nav, &app.from);
        free(data);
        return;
    }
    free(data);
    if (md == NULL) {
        status("Out of memory");
        restore_entry(app.nav, &app.from);
        return;
    }
    present(md, n, summary);
}

// A changed or new certificate: what the store learns from this handshake.
static void remember(int verdict, const char *hostport, const gemini_resp_t *r)
{
    if (verdict != GK_NEW && verdict != GK_EXPIRED_REPLACED)
        return;
    if (verdict == GK_EXPIRED_REPLACED)
        fprintf(stderr, "gemini: %s: certificate replaced an expired one\n", hostport);
    if (gemini_known_set(&app.known, hostport, r->tls.fingerprint, r->tls.not_after) != 0) {
        fprintf(stderr, "gemini: %s: can't remember the certificate: %s\n", hostport, strerror(errno));
        return;
    }
    if (app.known_path[0] != '\0' && gemini_known_save(&app.known, app.known_path) != 0)
        fprintf(stderr, "gemini: %s: %s\n", app.known_path, strerror(errno));
}

static void on_msg(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    gj_msg m;
    if (read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        return;
    if (m.kind == GJ_PROGRESS) {
        status("Loading %s... %zu KB", app.wanted.host, m.total / 1024);
        return;
    }
    char *data = NULL, err[256] = "", hostport[270];
    size_t len = 0;
    int truncated = 0, verdict = -1;
    gemini_resp_t r;
    end_job(&data, &len, &truncated, &r, &verdict, hostport, err, sizeof err, m.kind);
    remember(verdict, hostport, &r);
    if (m.kind == GJ_DONE) {
        fprintf(stderr, "gemini: %s: %d, %zu bytes\n", app.want, r.status, len);
        switch (r.status / 10) {
        case 1:
            free(data);
            answer_input(&r);
            break;
        case 2:
            show_success(data, len, truncated, &r);
            break;
        case 3:
            free(data);
            follow_redirect(&r);
            break;
        default: {
            free(data);
            char summary[GEMINI_META_MAX + 32];
            snprintf(summary, sizeof summary, "%d %s", r.status, gemini_status_text(r.status));
            size_t n = 0;
            char *md = gmd_error(r.status, r.meta, app.want, &n);
            present(md, n, summary);
            break;
        }
        }
    } else if (m.kind == GJ_UNTRUSTED) {
        free(data);
        fprintf(stderr, "gemini: %s: certificate changed\n", hostport);
        present_notice("Certificate changed",
                       "The certificate of this server is not the one saved in ~/" KNOWN_FILE ". The page was not loaded.",
                       "Certificate changed");
    } else {
        free(data);
        if (m.kind == GJ_CANCELLED) {
            fprintf(stderr, "gemini: %s: stopped\n", app.want);
            status("Stopped");
        } else {
            fprintf(stderr, "gemini: %s: %s\n", app.want, err);
            status("%s", err);
        }
        restore_entry(app.nav, &app.from);
    }
    if (app.has_cur && app.job == NULL)
        ui_widget_set_text(app.addr, app.cur);
    update_ui();
}

// ---- Navigation ---------------------------------------------------------------------------------

// A new page: from a link, the address, Home or a bookmark.
static void open_url(const char *url)
{
    drop_job();   // before app.from changes: a Back/Forward fetch running puts its entry back
    memset(&app.from, 0, sizeof app.from);
    fetch(url, NAV_NEW, 0, 0);
}

static void copy_text(const char *what, const char *url, const char *note)
{
    if (ui_clip_set_text(url, strlen(url)) < 0)
        status("Can't copy the %s: %s", what, strerror(errno));
    else
        status("Copied: %s%s", url, note);
}

// Open a link or an address by its scheme: Gemini here, Gopher and the web in their programs.
static void follow(const char *url)
{
    char scheme[16];
    if (gemini_url_scheme(url, scheme, sizeof scheme) == NULL) {
        status("Can't open %s", url);
        return;
    }
    if (strcmp(scheme, "gemini") == 0) {
        open_url(url);
    } else if (strcmp(scheme, "gopher") == 0 || ((strcmp(scheme, "http") == 0 || strcmp(scheme, "https") == 0)
                                                  && access(WEB_PROG, X_OK) == 0)) {
        char *argv[] = { strcmp(scheme, "gopher") == 0 ? GOPHER_PROG : WEB_PROG, (char *)url, NULL };
        int err = spawn(argv);
        if (err != 0)
            status("Can't start %s: %s", argv[0], strerror(err));
    } else if (strcmp(scheme, "http") == 0 || strcmp(scheme, "https") == 0) {
        copy_text("URL", url, " (no web browser)");
    } else {
        copy_text("URL", url, "");
    }
}

static void go(nav_t nav)
{
    drop_job();
    gemini_entry_t e;
    if (gemini_hist_pop(nav == NAV_BACK ? &app.back : &app.fwd, &e) < 0) {
        update_ui();
        return;
    }
    if (e.md != NULL) {
        if (!show(nav, e.url, e.md, e.md_len, e.scroll)) {
            e.md = NULL;   // show freed it
            restore_entry(nav, &e);
            update_ui();
        }
        return;
    }
    app.from = e;
    fetch(e.url, nav, e.scroll, 0);
}

static void reload(void)
{
    drop_job();
    if (app.has_cur) {
        memset(&app.from, 0, sizeof app.from);
        fetch(app.cur, NAV_RELOAD, ui_view_scroll(app.md), 0);
    } else if (app.want[0] != '\0') {
        open_url(app.want);
    }
}

static void go_home(void)
{
    char text[ACE_CONFIG_VALUE_MAX + 1], url[ACE_CONFIG_VALUE_MAX + 16];
    ace_config_get("gemini", "home", HOME_DEFAULT, text, sizeof text);
    with_scheme(text, url, sizeof url);
    open_url(url);
}

static void copy_page_url(void)
{
    if (app.has_cur)
        copy_text("URL", app.cur, "");
}

// ---- Events -------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    follow(arg);
}

static void on_address(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    char url[GEMINI_URL_MAX + 16];
    with_scheme(ui_widget_text(app.addr), url, sizeof url);
    ui_widget_focus(app.md);
    follow(url);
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
    case M_COPYURL: copy_page_url(); break;
    case M_BACK: go(NAV_BACK); break;
    case M_FORWARD: go(NAV_FORWARD); break;
    case M_HOME: go_home(); break;
    case M_RELOAD: reload(); break;
    case M_STOP:
        if (app.job != NULL)
            gemini_job_cancel(app.job);   // GJ_CANCELLED follows
        break;
    case M_HELP: start_help(); break;
    default: break;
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
        gemini_job_cancel(app.job);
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
    app.win = ui_window_new("Gemini", w, h, UI_RESIZABLE);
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
    app.md = ui_view_new(app.root, 0, TB_H, w, 100, 0);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.b_back == NULL || app.b_fwd == NULL || app.b_home == NULL || app.b_reload == NULL || app.addr == NULL
        || app.md == NULL || app.status == NULL)
        return false;
    ui_field_set_max_length(app.addr, GEMINI_URL_MAX - 1);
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

// The known-hosts store from $HOME; without $HOME an empty one that is never saved.
static void load_known(void)
{
    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0') {
        fprintf(stderr, "gemini: HOME is not set: certificates are not saved\n");
        return;
    }
    snprintf(app.known_path, sizeof app.known_path, "%s%s%s", home, strcmp(home, "/") == 0 ? "" : "/", KNOWN_FILE);
    if (gemini_known_load(&app.known, app.known_path) != 0)
        fprintf(stderr, "gemini: %s: %s\n", app.known_path, strerror(errno));
}

int main(int argc, char **argv)
{
    char start[GEMINI_URL_MAX + 16] = "";
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) {
        fprintf(stderr, "usage: gemini [URL]\n");
        return 2;
    }
    if (argc == 2) {
        gemini_url_t u;
        const char *why;
        with_scheme(argv[1], start, sizeof start);
        if (gemini_url_parse(start, &u, &why) != 0) {
            fprintf(stderr, "gemini: %s: %s\nusage: gemini [URL]\n", argv[1], why);
            return 2;
        }
    }
    if (ui_init() != 0) {
        fprintf(stderr, "gemini: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.watch_id = -1;
    load_known();
    gemini_hist_init(&app.back, GEMINI_HIST_MEM);
    gemini_hist_init(&app.fwd, GEMINI_HIST_MEM);
    if (!build()) {
        fprintf(stderr, "gemini: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    update_ui();
    ui_widget_focus(app.md);
    if (start[0] != '\0')
        open_url(start);
    else
        go_home();
    ui_run();
    drop_job();
    gemini_hist_clear(&app.back);
    gemini_hist_clear(&app.fwd);
    free(app.cur_md);
    gemini_known_free(&app.known);
    ui_exit();
    return 0;
}
