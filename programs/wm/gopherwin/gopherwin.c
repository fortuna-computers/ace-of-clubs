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
#include "gopher_icons.h"
#include "gopher_job.h"
#include "gopher_md.h"
#include "gopher_marks.h"
#include "gopher_menu.h"
#include "gopher_net.h"
#include "gopher_url.h"
#include "image.h"
#include "ui.h"
#include "ui_view.h"

#define HELP_PROG "/sys/wm/help"
#define TERM_PROG "/sys/wm/term"
#define GEMINI_PROG "/sys/wm/gemini"
#define WEB_PROG "/sys/wm/web"
#define HELP_PAGE "user/apps/gui/gopherwin.md"
#define HOME_DEFAULT "gopher://gopher.floodgap.com/"
#define WIN_W 640
#define WIN_H 400
#define TB_H 30   // the toolbar row

#define HID_BACKSPACE 0x2A
#define HID_ESC 0x29
#define HID_HOME 0x4A
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F

#define HID_F3 0x3C

enum {
    M_OPEN = 1, M_SAVEAS, M_QUIT, M_COPY, M_SELALL, M_COPYURL, M_FIND, M_FINDNEXT,
    M_BACK, M_FORWARD, M_HOME, M_RELOAD, M_STOP, M_HELP,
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
    // The job is a download (job in file mode): not a page, nothing joins the history.
    bool saving;
    char save_name[64];
    char save_dir[256];    // the folder of the last save: where the next dialog starts
    // What the current page's answer was (after gmd_utf8), for Save Page As. Only a page that
    // was fetched has it: one shown again from the history is fetched again to be saved.
    bool has_raw;
    char *raw;
    size_t raw_len;
    // The current page is an image page (17.1g): raw holds the file as it came (not UTF-8), the
    // Markdown view asks for the picture (UI_IMAGE) and it is converted then. img_cut: the answer
    // was cut at 1 MB, so there is no picture (and has_raw is false: Save fetches it again).
    bool img_page, img_cut;
    char img_name[64];
    int img_sw, img_sh;   // the picture's size in the file, for the status line when it is shown
    // The display text of the link that opened the current page (the default bookmark title);
    // empty for the address, Home, Back and Forward. want_title is the one of the fetch running.
    char cur_title[BM_TITLE_MAX + 1], want_title[BM_TITLE_MAX + 1];
    ui_find_req find;      // the last Find, for F3
    bool has_find;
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

// A search answers with a menu.
static bool is_menu(const gopher_url_t *u)
{
    gopher_action_t a = gopher_type_action(u->type);
    return a == GOPHER_ACT_MENU || a == GOPHER_ACT_SEARCH;
}

// Types shown in the window as a picture: GIF, image, and `p` (PNG on some servers).
static bool is_image_type(char t)
{
    return t == 'g' || t == 'I' || t == 'p';
}

// The picture's name: the last part of the selector, or "image".
static void image_name(const gopher_url_t *u, char *name, size_t size)
{
    const char *slash = strrchr(u->selector, '/');
    const char *last = slash != NULL ? slash + 1 : u->selector;
    snprintf(name, size, "%.*s", (int)size - 1, last[0] != '\0' ? last : "image");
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

// ---- Toolbar, menus, title ----------------------------------------------------------------------

static void send_menu(void)
{
    unsigned back = app.back.n > 0 ? 0 : WM_MENU_DISABLED;
    unsigned fwd = app.fwd.n > 0 ? 0 : WM_MENU_DISABLED;
    unsigned stop = app.job != NULL ? 0 : WM_MENU_DISABLED;
    unsigned page = app.has_cur ? 0 : WM_MENU_DISABLED;   // the empty start page has nothing to save
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, WM_MOD_CTRL, 'l', "Open URL..." },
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
    const wm_menu_item help[] = {
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "Gopher Help" },
    };
    enum { NF = sizeof items / sizeof items[0], NB = sizeof bm_fixed / sizeof bm_fixed[0],
           NH = sizeof help / sizeof help[0] };
    wm_menu_item all[NF + NB + MARKS_MENU_MAX + 1 + NH];
    int n = NF;
    memcpy(all, items, sizeof items);
    memcpy(all + n, bm_fixed, sizeof bm_fixed);
    n += NB;
    n += marks_menu_items(all + n, M_BM_FIRST, M_BM_MORE);
    memcpy(all + n, help, sizeof help);
    n += NH;
    ui_window_set_menu(app.win, all, n);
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

// The page u (shown already by set_text) becomes the current one: the old one is filed by nav.
// page is ours from now on (NULL for an image page).
static void commit(nav_t nav, const gopher_url_t *u, gopher_page_t *page, int scroll, int old_scroll)
{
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
    if (nav == NAV_NEW)
        memcpy(app.cur_title, app.want_title, sizeof app.cur_title);
    else if (nav != NAV_RELOAD)
        app.cur_title[0] = '\0';
    app.cur = *u;
    app.page = page;
    app.has_cur = true;
    ui_view_set_scroll(app.md, scroll);
    set_title();
    set_address(u);
}

// Show page (ours from now on) for u and file the old one by nav. false: out of memory (the
// page is freed, the old one stays).
static bool show(nav_t nav, const gopher_url_t *u, gopher_page_t *page, int scroll)
{
    int old_scroll = ui_view_scroll(app.md);   // set_text scrolls to the top
    size_t len = 0;
    char *md = is_menu(u) ? gmd_menu(page, &len) : gmd_text(page, &len);
    bool old_img = app.img_page;
    app.img_page = false;   // the old page's images are answered before set_text returns, if at all
    if (md == NULL || ui_view_set_markdown(app.md, md, len) < 0) {
        app.img_page = old_img;
        free(md);
        gopher_page_free(page);
        status("Out of memory");
        return false;
    }
    free(md);
    free(app.raw);   // the new page's raw answer comes from on_msg, if it was fetched
    app.raw = NULL;
    app.raw_len = 0;
    app.has_raw = false;
    app.img_cut = false;
    commit(nav, u, page, scroll, old_scroll);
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

// Show the picture data (the file as it came; ours on success) for u: a one-image Markdown page
// whose UI_IMAGE request (on_image) converts it. false: out of memory (the old page stays).
static bool show_image(nav_t nav, const gopher_url_t *u, char *data, size_t len, int truncated, int scroll)
{
    int old_scroll = ui_view_scroll(app.md);
    char name[64], url[GOPHER_URL_MAX];
    image_name(u, name, sizeof name);
    gopher_url_format(u, url, sizeof url);
    size_t md_len = 0;
    char *md = gmd_image(name, url, &md_len);
    // The view may ask for the picture inside set_text: the new state is in place before it.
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
        status("Out of memory");
        return false;
    }
    free(md);
    free(old_raw);
    commit(nav, u, NULL, scroll, old_scroll);
    update_ui();
    return true;
}

static void on_msg(int fd, short revents, void *user);
static void finish_save(const gj_msg *m);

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
    app.saving = false;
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

// The page for a finished answer, or NULL (out of memory). Takes data; *raw gets the answer
// as shown (UTF-8), the caller's to free.
static gopher_page_t *parse(const gopher_url_t *u, char *data, size_t len, int truncated, char **raw,
                            size_t *raw_len)
{
    size_t ulen = 0;
    errno = 0;
    char *utf8 = gmd_utf8(data != NULL ? data : "", len, &ulen);
    *raw = NULL;
    *raw_len = 0;
    if (utf8 == NULL && errno != 0) {
        free(data);
        return NULL;
    }
    if (utf8 != NULL) {   // converted: the original is not needed
        free(data);
        *raw = utf8;
        *raw_len = ulen;
    } else {
        *raw = data;
        *raw_len = len;
    }
    gopher_page_t *p = gopher_page_parse(is_menu(u) ? GOPHER_PARSE_MENU : GOPHER_PARSE_TEXT,
                                         *raw != NULL ? *raw : "", *raw_len, truncated);
    if (p == NULL) {
        free(*raw);
        *raw = NULL;
        *raw_len = 0;
    }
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
        if (app.saving)
            status("Saving %s... %zu KB", app.save_name, m.total / 1024);
        else
            status("Loading %s... %zu KB", app.want.host, m.total / 1024);
        return;
    }
    if (app.saving) {
        finish_save(&m);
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
        char *raw;
        size_t raw_len;
        bool image = is_image_type(app.want.type);
        gopher_page_t *p = image ? NULL : parse(&app.want, data, len, truncated, &raw, &raw_len);
        gopher_page_free(app.from.page);   // a Back/Forward entry fetched again had no page
        app.from.page = NULL;
        if (image) {
            if (!show_image(app.nav, &app.want, data, len, truncated, app.scroll)) {
                free(data);
                restore_entry(app.nav, &app.from);
            }
        } else if (p == NULL) {
            status("Out of memory");
            restore_entry(app.nav, &app.from);
        } else if (!show(app.nav, &app.want, p, app.scroll)) {
            free(raw);
            restore_entry(app.nav, &app.from);
        } else {
            app.raw = raw;
            app.raw_len = raw_len;
            app.has_raw = true;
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

// ---- Items: search, downloads, web links, telnet -------------------------------------------------

// The display text of the menu line u points to (the prompt of a search), or NULL.
static const char *display_of(const gopher_url_t *u)
{
    if (app.page == NULL || !is_menu(&app.cur))
        return NULL;
    for (int i = 0; i < app.page->n; i++) {
        gopher_url_t l;
        if (!gopher_selectable(app.page, i))
            continue;
        gopher_line_url(app.page, i, &l);
        if (l.type == u->type && l.port == u->port && strcmp(l.host, u->host) == 0
            && strcmp(l.selector, u->selector) == 0)
            return gopher_text(app.page, i);
    }
    return NULL;
}

// Ask for the search terms. false: cancelled or empty.
static bool ask_query(gopher_url_t *u)
{
    const char *prompt = display_of(u);
    char query[GOPHER_QUERY_MAX + 1];
    if (ui_input_box_run(app.win, "Search", prompt != NULL && prompt[0] != '\0' ? prompt : "Search for:", "", 0,
                         query, sizeof query) != UI_ID_OK
        || query[0] == '\0')
        return false;
    u->has_query = 1;
    snprintf(u->query, sizeof u->query, "%s", query);
    return true;
}

// A file name for what u points to: the last part of the selector (else the host), with the
// characters FAT does not take replaced.
static void save_name(const gopher_url_t *u, const char *ext, char *name, size_t size)
{
    const char *slash = strrchr(u->selector, '/');
    const char *last = slash != NULL ? slash + 1 : u->selector;
    snprintf(name, size, "%.*s", (int)size - 1,
             last[0] != '\0' ? last : is_image_type(u->type) ? "image" : u->host);
    for (char *p = name; *p != '\0'; p++)
        if ((unsigned char)*p < 0x20 || strchr("/\\:*?\"<>|", *p) != NULL)
            *p = '_';
    if (ext != NULL && strchr(name, '.') == NULL && strlen(name) + strlen(ext) < size)
        strcat(name, ext);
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
static void start_save(const gopher_url_t *u, const char *path, const char *name)
{
    drop_job();
    memset(&app.from, 0, sizeof app.from);   // nothing for drop_job to put back
    app.nav = NAV_NEW;
    snprintf(app.save_name, sizeof app.save_name, "%s", name);
    app.job = gopher_job_start_file(u, path, &app.msg_fd);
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

static void finish_save(const gj_msg *m)
{
    char err[256] = "", name[sizeof app.save_name];
    snprintf(name, sizeof name, "%s", app.save_name);
    end_job(NULL, NULL, NULL, err, sizeof err, m->kind);
    if (m->kind == GJ_DONE) {
        status("Saved %s (%zu KB)", name, (m->total + 1023) / 1024);
        fprintf(stderr, "gopherwin: saved %s: %zu bytes\n", name, m->total);
    } else if (m->kind == GJ_CANCELLED) {
        status("Stopped: %s not saved", name);
    } else {
        fprintf(stderr, "gopherwin: saving %s: %s\n", name, err);
        status("%s", err);
    }
    update_ui();
}

static void save_item(const gopher_url_t *u)
{
    char name[64], path[256];
    save_name(u, NULL, name, sizeof name);
    if (ask_save_path(name, path, sizeof path))
        start_save(u, path, name);
}

// File > Save Page As: the answer as it came, or (a page shown again from the history) fetched
// again into the file.
static void save_page(void)
{
    if (!app.has_cur)
        return;
    char name[64], path[256];
    save_name(&app.cur, is_image_type(app.cur.type) ? NULL : is_menu(&app.cur) ? ".gph" : ".txt", name,
              sizeof name);
    if (!ask_save_path(name, path, sizeof path))
        return;
    if (!app.has_raw) {
        start_save(&app.cur, path, name);
        return;
    }
    FILE *f = fopen(path, "wb");
    bool ok = f != NULL && (app.raw_len == 0 || fwrite(app.raw, 1, app.raw_len, f) == app.raw_len);
    if (f != NULL && fclose(f) != 0)
        ok = false;
    if (ok) {
        status("Saved %s (%zu KB)", name, (app.raw_len + 1023) / 1024);
    } else {
        int e = errno;
        status("Can't save %s: %s", name, strerror(e));
        if (f != NULL)
            unlink(path);
    }
}

// A gemini:// address opens in the Gemini window (17.19d). false: url is not one.
static bool open_gemini(const char *url)
{
    if (strncasecmp(url, "gemini://", 9) != 0)
        return false;
    char *argv[] = { GEMINI_PROG, (char *)url, NULL };
    int err = spawn(argv);
    if (err != 0)
        status("Can't start %s: %s", argv[0], strerror(err));
    return true;
}

// An `h` item: a gemini:// address opens in the Gemini window, a web address in the browser
// (17.5e2).
static void open_web_link(const gopher_url_t *u)
{
    char url[GOPHER_URL_MAX];
    if (strncmp(u->selector, "URL:", 4) == 0)
        snprintf(url, sizeof url, "%s", u->selector + 4);
    else
        gopher_url_format(u, url, sizeof url);
    if (open_gemini(url))
        return;
    char *argv[] = { WEB_PROG, url, NULL };
    int err = spawn(argv);
    if (err != 0)
        status("Can't start %s: %s", argv[0], strerror(err));
}

static void telnet_item(const gopher_url_t *u)
{
    char ask[GOPHER_HOST_MAX + GOPHER_SEL_MAX + 64];
    if (u->selector[0] != '\0')
        snprintf(ask, sizeof ask, "Telnet to %s:%d (login: %s)?", u->host, u->port, u->selector);
    else
        snprintf(ask, sizeof ask, "Telnet to %s:%d?", u->host, u->port);
    if (u->host[0] == '-') {   // would be read as an option by telnet
        status("Can't telnet to %s", u->host);
        return;
    }
    if (ui_message_box_run(app.win, "Telnet", ask, UI_MB_YES_NO | UI_MB_QUESTION) != UI_ID_YES)
        return;
    char port[8], host[GOPHER_HOST_MAX + 1];
    snprintf(port, sizeof port, "%d", u->port);
    snprintf(host, sizeof host, "%s", u->host);
    char *argv[] = { TERM_PROG, "telnet", host, port, NULL };
    int err = spawn(argv);
    if (err != 0)
        status("Can't start %s: %s", TERM_PROG, strerror(err));
}

// Open u: a menu, text or search answer in the window, anything else by its type.
static void open_url(const gopher_url_t *given)
{
    gopher_url_t u = *given;   // the dialogs below run the event loop: the caller's copy may go
    switch (is_image_type(u.type) ? GOPHER_ACT_TEXT : gopher_type_action(u.type)) {   // pictures fetch like a page
    case GOPHER_ACT_MENU:
    case GOPHER_ACT_TEXT:
        break;
    case GOPHER_ACT_SEARCH:
        if (!u.has_query && !ask_query(&u))
            return;
        break;
    case GOPHER_ACT_BINARY:
        save_item(&u);
        return;
    case GOPHER_ACT_WWW:
        open_web_link(&u);
        return;
    case GOPHER_ACT_TELNET:
        telnet_item(&u);
        return;
    default: {
        char label[8];
        gopher_type_label(u.type, label);
        status("Can't open %s items", label);
        return;
    }
    }
    drop_job();   // before app.from changes: a Back/Forward fetch running puts its entry back
    memset(&app.from, 0, sizeof app.from);
    const char *shown = display_of(&u);   // the link's text: the bookmark's default title
    snprintf(app.want_title, sizeof app.want_title, "%s", shown != NULL ? shown : "");
    fetch(&u, NAV_NEW, 0);
}

// ---- Pictures -----------------------------------------------------------------------------------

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
    fprintf(stderr, "gopherwin: image: %s\n", image_reason(e));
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
    fprintf(stderr, "gopherwin: image %dx%d -> %dx%d\n", app.img_sw, app.img_sh, d->w, d->h);
    status("%s  %dx%d -> %dx%d, %zu KB", app.img_name, app.img_sw, app.img_sh, d->w, d->h,
           (app.raw_len + 1023) / 1024);
}

// The view asks for the picture of an image page: hand the raw answer to the view to convert on its worker.
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_view_image_req *r = arg;
    if (strncmp(r->src, "icon:", 5) == 0) {   // a menu item's type icon (17.1h2)
        size_t n = 0;
        const void *fvb = gicon_fvb(r->src + 5, &n);
        if (fvb == NULL || ui_view_set_image(w, r->index, fvb, n) < 0)
            ui_view_image_failed(w, r->index);
        return;
    }
    if (!app.img_page) {   // 17.1b escapes "![": a page of text has no images
        ui_view_image_failed(w, r->index);
        return;
    }
    if (app.img_cut) {
        fprintf(stderr, "gopherwin: image: over 1 MB\n");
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

// ---- Find and Copy Page URL ---------------------------------------------------------------------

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

static void copy_page_url(void)
{
    char url[GOPHER_URL_MAX];
    gopher_url_format(&app.cur, url, sizeof url);
    if (ui_clip_set_text(url, strlen(url)) < 0)
        status("Can't copy the URL: %s", strerror(errno));
    else
        status("URL copied");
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
        fetch(&app.cur, NAV_RELOAD, ui_view_scroll(app.md));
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

// ---- Bookmarks ----------------------------------------------------------------------------------

// A bookmark picked in the menu or in Organize.
static void open_bookmark(int i)
{
    const char *text = marks_url(i);
    gopher_url_t u;
    const char *why;
    if (text == NULL)
        return;
    if (gopher_url_parse(text, &u, &why) != 0) {
        char msg[GOPHER_URL_MAX + 32];
        snprintf(msg, sizeof msg, "Bad bookmark: %s", text);
        ui_message_box_run(app.win, "Bookmarks", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    open_url(&u);
}

static void add_bookmark(void)
{
    if (!app.has_cur || !marks_usable())
        return;
    char url[GOPHER_URL_MAX], initial[BM_TITLE_MAX + 1];
    gopher_url_format(&app.cur, url, sizeof url);
    marks_default_title(url, app.cur_title, initial, sizeof initial);
    marks_add(app.win, url, initial);
    send_menu();
}

static void organize_bookmarks(void)
{
    int pick = marks_organize(app.win);
    send_menu();
    if (pick >= 0)
        open_bookmark(pick);
}

// ---- Events -------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const char *target = ((const ui_view_link *)arg)->target;
    gopher_url_t u;
    const char *why;
    if (gopher_url_parse(target, &u, &why) != 0) {
        status("Can't open %s: %s", target, why);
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
    if (open_gemini(text)) {
        ui_widget_focus(app.md);
        return;
    }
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
    case M_SAVEAS: save_page(); break;
    case M_QUIT: ui_quit(); break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "gopherwin", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.md, &t);
        break;
    }
    case M_COPY: edit(UI_EDIT_COPY); break;
    case M_SELALL: edit(UI_EDIT_SELECT_ALL); break;
    case M_COPYURL: copy_page_url(); break;
    case M_FIND: open_find(); break;
    case M_FINDNEXT: find_again(); break;
    case M_BACK: go(NAV_BACK); break;
    case M_FORWARD: go(NAV_FORWARD); break;
    case M_HOME: go_home(); break;
    case M_RELOAD: reload(); break;
    case M_STOP:
        if (app.job != NULL)
            gopher_job_cancel(app.job);   // GJ_CANCELLED follows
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
    app.md = ui_view_new(app.root, 0, TB_H, w, 100, 0);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.b_back == NULL || app.b_fwd == NULL || app.b_home == NULL || app.b_reload == NULL || app.addr == NULL
        || app.md == NULL || app.status == NULL)
        return false;
    ui_field_set_max_length(app.addr, GOPHER_URL_MAX - 1);
    ui_text_theme theme;
    ui_theme_for("gopherwin", "light", &theme);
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
    marks_load();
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
    free(app.raw);
    ui_exit();
    return 0;
}
