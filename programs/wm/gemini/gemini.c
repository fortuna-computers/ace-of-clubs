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
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "gemini_hist.h"
#include "gemini_info.h"
#include "gemini_job.h"
#include "gemini_known.h"
#include "gemini_marks.h"
#include "gemini_md.h"
#include "gemini_resp.h"
#include "gemini_text.h"
#include "gemini_url.h"
#include "image.h"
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
#define HID_F3 0x3C
#define HID_HOME 0x4A
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F

enum {
    M_OPEN = 1, M_QUIT, M_COPY, M_SELALL, M_COPYURL,
    M_BACK, M_FORWARD, M_HOME, M_RELOAD, M_STOP, M_HELP,
    M_SAVEAS, M_FIND, M_FINDNEXT, M_INFO,
    M_BM_ADD, M_BM_ORG, M_BM_MORE, M_THEME,
    M_BM_FIRST = 100   // M_BM_FIRST + i: the i-th bookmark in the menu
};

// How a page that arrives joins the history.
typedef enum {
    NAV_NEW,      // a link, the address, Home: the current page goes Back, Forward is cleared
    NAV_BACK,     // the current page goes Forward
    NAV_FORWARD,  // the current page goes Back
    NAV_RELOAD,   // replaces the current page, same scroll
} nav_t;

// A page that arrived, on its way to the screen: show takes md and raw.
typedef struct {
    char *md;
    size_t md_len;
    char *raw;        // the body as it came, for Save Page As
    size_t raw_len;
    bool raw_ok;      // raw is the whole body (an empty one is NULL, 0): else it is freed, Save fetches again
    gemini_pageinfo_t info;
} gpage_t;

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
    // The fetch behind the page shown and behind the answer that just arrived (Page > Info).
    gemini_pageinfo_t cur_info, fetch_info;
    bool accepted_retry;         // the fetch running is the retry after the user trusted a new certificate
    // The job is a download (file mode): not a page, nothing joins the history.
    bool saving;
    char save_name[64];
    char save_dir[256];          // the folder of the last save: where the next dialog starts
    char save_path[256];         // what the download writes (kept for a redirect)
    int save_redirects;
    // The body of the page shown, for Save Page As. A page shown again from the history has none:
    // Save fetches it again.
    bool has_raw;
    char *raw;
    size_t raw_len;
    // The page shown is an image page (as gopherwin 17.1g): raw holds the file, the view asks for
    // the picture (UI_IMAGE). img_cut: the answer was cut at 1 MB, there is no picture.
    bool img_page, img_cut;
    char img_name[64];
    int img_sw, img_sh;   // the picture's size in the file, for the status line when it is shown
    ui_find_req find;            // the last Find, for F3
    bool has_find;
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
    unsigned page = app.has_cur ? 0 : WM_MENU_DISABLED;   // the empty start page has no URL to copy, save or describe
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, WM_MOD_CTRL, 'l', "Open Location..." },
        { 1, page, M_SAVEAS, WM_MOD_CTRL, 's', "Save Page As..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, page, M_COPYURL, 0, 0, "Copy Page URL" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_FIND, WM_MOD_CTRL, 'f', "Find..." },
        { 1, 0, M_FINDNEXT, 0, WM_KEY_HID(HID_F3), "Find Next" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
        { 0, 0, 0, 0, 0, "Go" },
        { 1, back, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, fwd, M_FORWARD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_HOME, WM_MOD_ALT, WM_KEY_HID(HID_HOME), "Home" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_RELOAD, WM_MOD_CTRL, 'r', "Reload" },
        { 1, stop, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
    };
    const wm_menu_item bm_fixed[] = {
        { 0, 0, 0, 0, 0, "Bookmarks" },
        { 1, marks_usable() && app.has_cur ? 0 : WM_MENU_DISABLED, M_BM_ADD, WM_MOD_CTRL, 'd', "Add Bookmark" },
        { 1, marks_usable() ? 0 : WM_MENU_DISABLED, M_BM_ORG, 0, 0, "Organize Bookmarks..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
    };
    const wm_menu_item tail[] = {
        { 0, 0, 0, 0, 0, "Page" },
        { 1, page, M_INFO, WM_MOD_CTRL, 'i', "Page Info..." },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "Gemini Help" },
    };
    enum { NF = sizeof items / sizeof items[0], NB = sizeof bm_fixed / sizeof bm_fixed[0],
           NT = sizeof tail / sizeof tail[0] };
    wm_menu_item all[NF + NB + MARKS_MENU_MAX + 1 + NT];
    int n = NF;
    memcpy(all, items, sizeof items);
    memcpy(all + n, bm_fixed, sizeof bm_fixed);
    n += NB;
    n += marks_menu_items(all + n, M_BM_FIRST, M_BM_MORE);
    memcpy(all + n, tail, sizeof tail);
    n += NT;
    ui_window_set_menu(app.win, all, n);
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
        gemini_hist_push(nav == NAV_BACK ? &app.back : &app.fwd, e->url, e->scroll, NULL, 0, &e->info);
    free(e->md);
    memset(e, 0, sizeof *e);
}

// p->md (ours from now on, may be NULL for an image page) for url becomes the current page: the
// old one is filed by nav.
static void commit(nav_t nav, const char *url, gpage_t *p, int scroll, int old_scroll)
{
    if (app.has_cur) {
        if (nav == NAV_RELOAD)
            free(app.cur_md);
        else
            gemini_hist_push(nav == NAV_BACK ? &app.fwd : &app.back, app.cur, old_scroll, app.cur_md,
                             app.cur_md_len, &app.cur_info);
    }
    if (nav == NAV_NEW)
        gemini_hist_clear(&app.fwd);
    snprintf(app.cur, sizeof app.cur, "%s", url);
    app.cur_md = p->md;
    app.cur_md_len = p->md_len;
    app.cur_info = p->info;
    app.has_cur = true;
    ui_view_set_scroll(app.md, scroll);
    set_title();
    ui_widget_set_text(app.addr, app.cur);
}

static void drop_raw(void)
{
    free(app.raw);
    app.raw = NULL;
    app.raw_len = 0;
    app.has_raw = false;
}

// Show p (it and its md and raw are ours from now on) for url and file the old page by nav.
// false: out of memory (p's buffers are freed, the old page stays).
static bool show(nav_t nav, const char *url, gpage_t *p, int scroll)
{
    int old_scroll = ui_view_scroll(app.md);   // set_markdown scrolls to the top
    bool old_img = app.img_page;
    app.img_page = false;   // a text page has no pictures ("![" is escaped): the view asks for none
    if (p->md == NULL || ui_view_set_markdown(app.md, p->md, p->md_len) < 0) {
        app.img_page = old_img;
        free(p->md);
        free(p->raw);
        status("Out of memory");
        return false;
    }
    drop_raw();
    app.img_cut = false;
    if (p->raw_ok) {
        app.raw = p->raw;
        app.raw_len = p->raw_len;
        app.has_raw = true;
    } else {
        free(p->raw);
    }
    commit(nav, url, p, scroll, old_scroll);
    update_ui();
    return true;
}

// The last part of the URL's path, or "image"/the host; with the characters FAT does not take
// replaced, and ext added when the name has no dot.
static void save_name(const gemini_url_t *u, const char *ext, bool image, char *name, size_t size)
{
    const char *slash = strrchr(u->path, '/');
    const char *last = slash != NULL ? slash + 1 : u->path;
    snprintf(name, size, "%.*s", (int)size - 1, last[0] != '\0' ? last : image ? "image" : u->host);
    for (char *p = name; *p != '\0'; p++)
        if ((unsigned char)*p < 0x20 || strchr("/\\:*?\"<>|", *p) != NULL)
            *p = '_';
    if (ext != NULL && strchr(name, '.') == NULL && strlen(name) + strlen(ext) < size)
        strcat(name, ext);
}

// Show the picture data (the file as it came; ours) for the URL fetched: a one-image Markdown
// page whose UI_IMAGE request (on_image) converts it. false: out of memory (data is freed, the
// old page stays).
static bool show_image(char *data, size_t len, int truncated)
{
    int old_scroll = ui_view_scroll(app.md);
    char name[64];
    save_name(&app.wanted, NULL, true, name, sizeof name);
    size_t md_len = 0;
    char *md = gmd_image(name, app.want, &md_len);
    // The view may ask for the picture inside set_markdown: the new state is in place before it.
    char *old_raw = app.raw;
    size_t old_raw_len = app.raw_len;
    bool old_has = app.has_raw, old_page = app.img_page, old_cut = app.img_cut;
    char old_name[sizeof app.img_name];
    memcpy(old_name, app.img_name, sizeof old_name);
    app.raw = data;
    app.raw_len = len;
    app.has_raw = !truncated;
    app.img_page = true;
    app.img_cut = truncated != 0;
    snprintf(app.img_name, sizeof app.img_name, "%s", name);
    if (md == NULL || ui_view_set_markdown(app.md, md, md_len) < 0) {
        free(md);
        app.raw = old_raw;
        app.raw_len = old_raw_len;
        app.has_raw = old_has;
        app.img_page = old_page;
        app.img_cut = old_cut;
        memcpy(app.img_name, old_name, sizeof old_name);
        free(data);
        status("Out of memory");
        return false;
    }
    free(md);
    free(old_raw);
    gpage_t p = { .info = app.fetch_info };   // no Markdown kept: Back fetches the picture again
    commit(app.nav, app.want, &p, app.scroll, old_scroll);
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
    app.saving = false;
    return m.kind;
}

// Stop the fetch running, if any, and forget it (its Back/Forward entry goes back).
static void drop_job(void)
{
    app.accepted_retry = false;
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

// The page p is the answer: show it, or put the Back/Forward entry back.
static void present(gpage_t *p, const char *summary)
{
    p->info = app.fetch_info;
    if (!show(app.nav, app.want, p, app.scroll)) {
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
    gpage_t p = { 0 };
    p.md = gmd_notice(title, text, app.want, &p.md_len);
    present(&p, summary);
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

static void remember(int verdict, const char *hostport, const gemini_resp_t *r);

// Write data to path (the file of Save): the status line says how it went.
static void write_file(const char *path, const char *data, size_t len, const char *name)
{
    FILE *f = fopen(path, "wb");
    bool ok = f != NULL && (len == 0 || fwrite(data, 1, len, f) == len);
    if (f != NULL && fclose(f) != 0)
        ok = false;
    if (ok) {
        status("Saved %s (%zu KB)", name, (len + 1023) / 1024);
        return;
    }
    int e = errno;
    status("Can't save %s: %s", name, strerror(e));
    if (f != NULL)
        unlink(path);
}

// The Save dialog, starting in the folder of the last save. false: cancelled.
static bool ask_save_path(const char *name, char *path, size_t size)
{
    if (app.save_dir[0] != '\0')
        snprintf(path, size, "%.150s/%.63s", strcmp(app.save_dir, "/") == 0 ? "" : app.save_dir, name);
    else
        snprintf(path, size, "%.63s", name);
    if (ui_file_dialog_run(app.win, UI_FILE_SAVE, "Save", NULL, path, size) != UI_ID_OK)
        return false;
    snprintf(app.save_dir, sizeof app.save_dir, "%s", path);
    char *slash = strrchr(app.save_dir, '/');
    if (slash == app.save_dir)
        slash[1] = '\0';
    else if (slash != NULL)
        *slash = '\0';
    return true;
}

// Fetch u into path, with the progress on the status line; the page stays as it is.
// redirects: how many 3x answers led here.
static void start_save(const gemini_url_t *u, const char *path, const char *name, int redirects)
{
    drop_job();
    memset(&app.from, 0, sizeof app.from);   // nothing for drop_job to put back
    app.nav = NAV_NEW;
    app.wanted = *u;
    snprintf(app.save_name, sizeof app.save_name, "%s", name);
    snprintf(app.save_path, sizeof app.save_path, "%s", path);
    app.save_redirects = redirects;
    app.job = gemini_job_start_file(u, &app.known, path, &app.msg_fd);
    if (app.job == NULL) {
        status("Can't save %s: %s", name, strerror(errno));
        update_ui();
        return;
    }
    app.saving = true;
    app.watch_id = ui_watch_fd(app.msg_fd, POLLIN, on_msg, NULL);
    status("Saving %s...", name);
    update_ui();
}

// The download's last message: the file is done, or says why not. A 3x answer is followed
// (gemini:// only) like a page's.
static void finish_save(gj_kind kind, size_t total)
{
    char err[256] = "", name[sizeof app.save_name], hostport[270];
    snprintf(name, sizeof name, "%s", app.save_name);
    gemini_resp_t r;
    int verdict = -1;
    end_job(NULL, NULL, NULL, &r, &verdict, hostport, err, sizeof err, kind);
    remember(verdict, hostport, &r);
    if (kind == GJ_DONE && r.status / 10 == 2) {
        status("Saved %s (%zu KB)", name, (total + 1023) / 1024);
        fprintf(stderr, "gemini: saved %s: %zu bytes\n", name, total);
    } else if (kind == GJ_DONE && r.status / 10 == 3 && app.save_redirects < MAX_REDIRECTS) {
        char target[GEMINI_URL_MAX], scheme[16];
        gemini_url_t u;
        const char *why;
        if (gemini_url_resolve(&app.wanted, r.meta, target, sizeof target) == 0
            && gemini_url_scheme(target, scheme, sizeof scheme) != NULL && strcmp(scheme, "gemini") == 0
            && gemini_url_parse(target, &u, &why) == 0) {
            start_save(&u, app.save_path, name, app.save_redirects + 1);
            return;
        }
        status("%s not saved: redirect to %.200s", name, r.meta);
    } else if (kind == GJ_DONE) {
        status("%s not saved: %d %s", name, r.status, r.meta[0] != '\0' ? r.meta : gemini_status_text(r.status));
    } else if (kind == GJ_CANCELLED) {
        status("Stopped: %s not saved", name);
    } else if (kind == GJ_UNTRUSTED) {
        status("%s not saved: the certificate changed (open the page to decide)", name);
    } else {
        fprintf(stderr, "gemini: saving %s: %s\n", name, err);
        status("%s", err);
    }
    update_ui();
}

// A 2x answer of a type the window does not show: the Save dialog. A body that came whole is
// written from memory; a cut one (over 1 MB) is fetched again into the file. The page stays.
static void offer_save(char *data, size_t len, int truncated, const char *type)
{
    restore_entry(app.nav, &app.from);
    char name[64], path[256];
    save_name(&app.wanted, NULL, false, name, sizeof name);
    if (!ask_save_path(name, path, sizeof path)) {
        free(data);
        status("Not saved: %s (%s)", name, type);
        return;
    }
    if (truncated)
        start_save(&app.wanted, path, name, 0);
    else
        write_file(path, data, len, name);
    free(data);
}

// A 2x answer by its MIME type; data is ours.
static void show_success(char *data, size_t len, int truncated, const gemini_resp_t *r)
{
    char type[64], charset[32], summary[96];
    gemini_mime(r->meta, type, sizeof type, charset, sizeof charset);
    if (strncmp(type, "image/", 6) == 0) {
        if (!show_image(data, len, truncated)) {
            restore_entry(app.nav, &app.from);
            return;
        }
        free(app.from.md);
        memset(&app.from, 0, sizeof app.from);
        status("%s, %zu KB%s", type, (len + 1023) / 1024, truncated ? ", cut at 1 MB" : "");
        return;
    }
    gpage_t p = { .raw = data, .raw_len = len, .raw_ok = !truncated };
    if (strcmp(type, "text/gemini") == 0) {
        int lines, links;
        count_gemtext(data, len, &lines, &links);
        snprintf(summary, sizeof summary, "%d line%s, %d link%s%s", lines, lines == 1 ? "" : "s", links,
                 links == 1 ? "" : "s", truncated ? ", cut at 1 MB" : "");
        p.md = gmd_page(data, len, &app.wanted, &p.md_len);
    } else if (strncmp(type, "text/", 5) == 0) {
        snprintf(summary, sizeof summary, "%s, %zu KB%s", type, (len + 1023) / 1024, truncated ? ", cut at 1 MB" : "");
        p.md = gmd_plain(data, len, &p.md_len);
    } else {
        offer_save(data, len, truncated, type);
        return;
    }
    if (p.md == NULL) {
        free(data);
        status("Out of memory");
        restore_entry(app.nav, &app.from);
        return;
    }
    present(&p, summary);
}

// Keep r's certificate as the one of hostport, in memory and in the file.
static void store_cert(const char *hostport, const gemini_resp_t *r)
{
    if (gemini_known_set(&app.known, hostport, r->tls.fingerprint, r->tls.not_after) != 0) {
        fprintf(stderr, "gemini: %s: can't remember the certificate: %s\n", hostport, strerror(errno));
        return;
    }
    if (app.known_path[0] != '\0' && gemini_known_save(&app.known, app.known_path) != 0)
        fprintf(stderr, "gemini: %s: %s\n", app.known_path, strerror(errno));
}

// What the store learns from a handshake: a new certificate, or one that replaces an expired one.
static void remember(int verdict, const char *hostport, const gemini_resp_t *r)
{
    if (verdict != GK_NEW && verdict != GK_EXPIRED_REPLACED)
        return;
    if (verdict == GK_EXPIRED_REPLACED)
        fprintf(stderr, "gemini: %s: certificate replaced an expired one\n", hostport);
    store_cert(hostport, r);
}

// What Page Info will say about the answer that arrived.
static void fill_info(const gemini_resp_t *r, int verdict, bool accepted)
{
    gemini_pageinfo_t *i = &app.fetch_info;
    memset(i, 0, sizeof *i);
    i->status = r->status;
    snprintf(i->meta, sizeof i->meta, "%.255s", r->meta);
    snprintf(i->version, sizeof i->version, "%.15s", r->tls.version);
    snprintf(i->cipher, sizeof i->cipher, "%.63s", r->tls.cipher);
    snprintf(i->subject, sizeof i->subject, "%.127s", r->tls.subject);
    memcpy(i->fingerprint, r->tls.fingerprint, sizeof i->fingerprint);
    switch (verdict) {
    case GK_NEW: i->trust = GI_FIRST_SEEN; break;
    case GK_EXPIRED_REPLACED: i->trust = GI_REPLACED; break;
    case GK_CHANGED: i->trust = GI_CHANGED_REFUSED; break;
    default: i->trust = accepted ? GI_CHANGED_ACCEPTED : GI_KNOWN; break;
    }
}

// The server's certificate is not the saved one: ask. Yes keeps the new one and fetches the page
// again (once: the retry does not ask again); No shows a page, and Reload asks again.
static void answer_changed(const char *hostport, const gemini_resp_t *r)
{
    char date[16] = "unknown", text[400];
    for (size_t i = 0; i < app.known.n; i++) {
        if (strcmp(app.known.v[i].hostport, hostport) != 0)
            continue;
        time_t t = (time_t)app.known.v[i].not_after;
        struct tm tm;
        if (gmtime_r(&t, &tm) != NULL)
            strftime(date, sizeof date, "%Y-%m-%d", &tm);
    }
    snprintf(text, sizeof text, "The certificate of %.200s changed. The old one expires %s. Trust the new one?",
             hostport, date);
    if (ui_message_box_run(app.win, "Certificate changed", text, UI_MB_YES_NO | UI_MB_WARNING | UI_MB_DEFAULT2)
        == UI_ID_YES) {
        fprintf(stderr, "gemini: %s: new certificate trusted\n", hostport);
        store_cert(hostport, r);
        fetch(app.want, app.nav, app.scroll, app.redirects);
        if (app.job != NULL)
            app.accepted_retry = true;
        return;
    }
    present_notice("Certificate changed",
                   "The certificate of this server is not the one saved in ~/" KNOWN_FILE
                   ". The page was not loaded. Reload to be asked again whether to trust the new one.",
                   "Certificate changed");
}

static void on_msg(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    gj_msg m;
    if (read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        return;
    if (m.kind == GJ_PROGRESS) {
        if (app.saving)
            status("Saving %s... %zu KB", app.save_name, m.total / 1024);
        else
            status("Loading %s... %zu KB", app.wanted.host, m.total / 1024);
        return;
    }
    if (app.saving) {
        finish_save(m.kind, m.total);
        return;
    }
    char *data = NULL, err[256] = "", hostport[270];
    size_t len = 0;
    int truncated = 0, verdict = -1;
    gemini_resp_t r;
    end_job(&data, &len, &truncated, &r, &verdict, hostport, err, sizeof err, m.kind);
    remember(verdict, hostport, &r);
    bool retry = app.accepted_retry;
    app.accepted_retry = false;
    if (m.kind == GJ_DONE || m.kind == GJ_UNTRUSTED)
        fill_info(&r, verdict, retry);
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
            gpage_t p = { 0 };
            p.md = gmd_error(r.status, r.meta, app.want, &p.md_len);
            present(&p, summary);
            break;
        }
        }
    } else if (m.kind == GJ_UNTRUSTED) {
        free(data);
        fprintf(stderr, "gemini: %s: certificate changed\n", hostport);
        if (retry)   // it changed again at once: no second question
            present_notice("Certificate changed", "The certificate of this server changed again. The page was not loaded.",
                           "Certificate changed");
        else
            answer_changed(hostport, &r);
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
        gpage_t p = { .md = e.md, .md_len = e.md_len, .info = e.info };
        if (!show(nav, e.url, &p, e.scroll)) {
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

// ---- Bookmarks ----------------------------------------------------------------------------------

// A bookmark picked in the menu or in Organize.
static void open_bookmark(int i)
{
    const char *url = marks_url(i);
    if (url != NULL)
        follow(url);
}

static void add_bookmark(void)
{
    if (!app.has_cur || !marks_usable())
        return;
    char heading[BM_TITLE_MAX + 1] = "", initial[BM_TITLE_MAX + 1];
    if (app.cur_md != NULL)
        gmd_title(app.cur_md, app.cur_md_len, heading, sizeof heading);
    marks_default_title(app.cur, heading, initial, sizeof initial);
    marks_add(app.win, app.cur, initial);
    send_menu();
}

static void organize_bookmarks(void)
{
    int pick = marks_organize(app.win);
    send_menu();
    if (pick >= 0)
        open_bookmark(pick);
}

static void copy_page_url(void)
{
    if (app.has_cur)
        copy_text("URL", app.cur, "");
}

// ---- Save, Page Info, Find and pictures ----------------------------------------------------------

// File > Save Page As: the body as it came, or (a page shown again from the history) fetched
// again into the file.
static void save_page(void)
{
    if (!app.has_cur)
        return;
    if (app.cur_info.status / 10 != 2) {
        status("This page has nothing to save");
        return;
    }
    gemini_url_t u;
    const char *why;
    if (gemini_url_parse(app.cur, &u, &why) != 0) {
        status("Can't save %s: %s", app.cur, why);
        return;
    }
    char type[64], charset[32], name[64], path[256];
    gemini_mime(app.cur_info.meta, type, sizeof type, charset, sizeof charset);
    save_name(&u, strcmp(type, "text/gemini") == 0 ? ".gmi" : strncmp(type, "text/", 5) == 0 ? ".txt" : NULL,
              strncmp(type, "image/", 6) == 0, name, sizeof name);
    if (!ask_save_path(name, path, sizeof path))
        return;
    if (app.has_raw)
        write_file(path, app.raw != NULL ? app.raw : "", app.raw_len, name);
    else
        start_save(&u, path, name, 0);
}

static void page_info(void)
{
    if (!app.has_cur)
        return;
    if (app.cur_info.status == 0) {
        status("No information for this page");
        return;
    }
    char text[2048];
    gemini_info_text(&app.cur_info, app.cur, text, sizeof text);
    ui_message_box_run(app.win, "Page Info", text, UI_MB_OK | UI_MB_INFO);
}

static const char *image_reason(int e)
{
    switch (e) {
    case EINVAL: return "not an image this viewer reads";
    case EFBIG: return "too large (over 50 megapixels for JPEG and PNG, 1 for the other formats)";
    case ENOMEM: return "out of memory";
    case ENOSPC: return "not enough graphics memory";
    default: return strerror(e);
    }
}

static void image_failed(ui_widget *w, int index, int e)
{
    fprintf(stderr, "gemini: image: %s\n", image_reason(e));
    status("Can't show %s: %s", app.img_name, image_reason(e));
    ui_view_image_failed(w, index);
}

// The view finished the picture it was given (on its worker): say how it went. The view wrote
// the stderr line of a failure.
static void on_image_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_view_image_done *d = arg;
    if (d->err != 0) {
        status("Can't show %s: %s", app.img_name, image_reason(d->err));
        return;
    }
    fprintf(stderr, "gemini: image %dx%d -> %dx%d\n", app.img_sw, app.img_sh, d->w, d->h);
    status("%s  %dx%d -> %dx%d, %zu KB", app.img_name, app.img_sw, app.img_sh, d->w, d->h,
           (app.raw_len + 1023) / 1024);
}

// The view asks for the picture of an image page: hand the raw answer to the view to convert on its worker.
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_view_image_req *r = arg;
    if (!app.img_page) {   // "![" is escaped: a page of text has no images
        ui_view_image_failed(w, r->index);
        return;
    }
    if (app.img_cut) {
        fprintf(stderr, "gemini: image: over 1 MB\n");
        status("Image over 1 MB: use Save Page As");
        ui_view_image_failed(w, r->index);
        return;
    }
    const char *data = app.raw != NULL ? app.raw : "";
    int sw = 0, sh = 0;
    if (img_info(data, app.raw_len, &sw, &sh) < 0 || ui_view_set_image_data(w, r->index, data, app.raw_len) < 0) {
        image_failed(w, r->index, errno);
        return;
    }
    app.img_sw = sw;
    app.img_sh = sh;
}

static void find_run(const ui_find_req *r)
{
    if (ui_view_find(app.md, r->what, r->flags) != 1)
        status("Not found: %s", r->what);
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

// ---- Events -------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    follow(((const ui_view_link *)arg)->target);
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
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "gemini", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.md, &t);
        break;
    }
    case M_COPY: edit(UI_EDIT_COPY); break;
    case M_SELALL: edit(UI_EDIT_SELECT_ALL); break;
    case M_COPYURL: copy_page_url(); break;
    case M_SAVEAS: save_page(); break;
    case M_FIND: open_find(); break;
    case M_FINDNEXT: find_again(); break;
    case M_INFO: page_info(); break;
    case M_BACK: go(NAV_BACK); break;
    case M_FORWARD: go(NAV_FORWARD); break;
    case M_HOME: go_home(); break;
    case M_RELOAD: reload(); break;
    case M_STOP:
        if (app.job != NULL)
            gemini_job_cancel(app.job);   // GJ_CANCELLED follows
        break;
    case M_HELP: start_help(); break;
    case M_BM_ADD: add_bookmark(); break;
    case M_BM_ORG: case M_BM_MORE: organize_bookmarks(); break;
    default:
        if (*(int *)arg >= M_BM_FIRST)
            open_bookmark(*(int *)arg - M_BM_FIRST);
        break;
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
    ui_text_theme theme;
    ui_theme_for("gemini", "light", &theme);
    ui_view_set_theme(app.md, &theme);
    app.status_h = ui_font_height(app.win) + 6;
    ui_on(app.b_back, UI_CLICKED, on_button, NULL);
    ui_on(app.b_fwd, UI_CLICKED, on_button, NULL);
    ui_on(app.b_home, UI_CLICKED, on_button, NULL);
    ui_on(app.b_reload, UI_CLICKED, on_button, NULL);
    ui_on(app.addr, UI_ACTIVATE, on_address, NULL);
    ui_on(app.md, UI_LINK, on_link, NULL);
    ui_on(app.md, UI_IMAGE, on_image, NULL);
    ui_on(app.md, UI_IMAGE_DONE, on_image_done, NULL);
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
    marks_load();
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
    drop_raw();
    gemini_known_free(&app.known);
    ui_exit();
    return 0;
}
