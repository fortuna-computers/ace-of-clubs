// wiki: the Wikipedia window (task 17.15c). Search with suggestions, the article in the
// document view, its contents beside it, links, Back and Forward. Calls the MediaWiki API
// through the shared fetcher (sdk/http/http_fetch.h): the answers come on the UI thread
// through a pipe it watches, so the window never freezes.
//
//   wiki [TITLE]
//
// The window's state is one tab (wiki_tab): its language, history and the article shown.
// 17.15g adds more of them.
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "http_fetch.h"
#include "http_pool.h"
#include "ui.h"
#include "ui_view.h"
#include "wiki_api.h"
#include "wiki_cache.h"
#include "wiki_clean.h"
#include "wiki_hist.h"
#include "wiki_options.h"

#define WEB_PROG "/sys/wm/web"
#define WIN_W 640
#define WIN_H 400
#define TB_H 30
#define LIST_W 170
#define SUGGEST_MS 300
#define SUGGEST_MIN 2          // characters before suggestions are asked for
#define FETCH_MAX (4 << 20)    // an answer is cut at 4 MB

#define HID_BACKSPACE 0x2A
#define HID_ESC 0x29
#define HID_DOWN 0x51
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F
#define HID_F3 0x3C

enum { TAG_ARTICLE = 1, TAG_SUGGEST = 2, TAG_SEARCH = 3, TAG_RANDOM = 4 };   // the low 4 bits of a request's tag; the rest is a sequence

enum {
    M_BACK = 1, M_FORWARD, M_FIND, M_FINDNEXT, M_COPYLINK, M_WEB, M_QUIT, M_COPY, M_SELALL, M_CONTENTS,
    M_RANDOM, M_LANG_EN, M_LANG_PT, M_OPTIONS
};

// How an article that arrives joins the history.
typedef enum { NAV_NEW, NAV_BACK, NAV_FORWARD } nav_t;

// What the left list shows.
typedef enum { LIST_CONTENTS, LIST_SUGGEST } list_mode;

extern char **environ;

// What the tab's view shows.
typedef enum { K_NONE, K_ARTICLE, K_SEARCH } page_kind;

typedef struct {
    char lang[WIKI_LANG_MAX];
    wiki_hist hist;
    page_kind kind;
    char title[WIKI_TITLE_MAX];   // the page shown ("" before the first)
    char other[WIKI_TITLE_MAX];   // the article's title in the other language, "" when none
} wiki_tab;

static struct {
    ui_window *win;
    ui_widget *root, *b_back, *b_fwd, *b_random, *b_lang, *search, *split, *list, *view, *status;
    int status_h;
    wiki_tab tab;
    wiki_cache cache;     // cleaned HTML of the last articles (owns it)
    wiki_options opts;
    list_mode mode;
    bool show_list;
    // The fetches.
    http_pool *pool;
    http_fetcher *fetch;
    int msg_fd;
    // The article being fetched, if loading.
    bool loading;
    unsigned article_seq;
    wiki_entry want;
    nav_t nav;
    long long t_start;            // ms, when the article was asked for
    struct {                      // the last article's timing line
        long long fetch, json, clean;
        size_t raw, cleaned;
        bool cached;
    } tm;
    // Suggestions.
    unsigned suggest_seq;
    int suggest_timer;
    ui_find_req find;
    bool has_find;
} app;

// ---- Helpers ------------------------------------------------------------------------------------

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void status(const char *fmt, ...)
{
    char text[WIKI_TITLE_MAX + 96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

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

// Open url in the web browser, when there is one (the RSS rule, modules/apps/rss.md).
static void open_in_browser(const char *url)
{
    struct stat st;
    if (stat(WEB_PROG, &st) != 0) {
        status("No web browser installed (%s): %s", WEB_PROG, url);
        return;
    }
    char *argv[] = { WEB_PROG, (char *)url, NULL };
    int err = spawn(argv);
    if (err != 0)
        status("Can't start %s: %s", WEB_PROG, strerror(err));
}

static int utf8_chars(const char *s)
{
    int n = 0;
    for (; *s != '\0'; s++)
        n += ((unsigned char)*s & 0xC0) != 0x80;
    return n;
}

// ---- Menus and toolbar --------------------------------------------------------------------------

// The other language is reachable: an article needs its langlink; with no article open the
// switch only changes the language of the next search.
static bool can_switch_language(void)
{
    return app.tab.kind != K_ARTICLE || app.tab.other[0] != '\0';
}

static void send_menu(void)
{
    unsigned back = wiki_hist_peek(&app.tab.hist, -1) != NULL ? 0 : WM_MENU_DISABLED;
    unsigned fwd = wiki_hist_peek(&app.tab.hist, 1) != NULL ? 0 : WM_MENU_DISABLED;
    unsigned art = app.tab.kind == K_ARTICLE ? 0 : WM_MENU_DISABLED;
    bool en = strcmp(app.tab.lang, "en") == 0;
    bool can_switch = can_switch_language();
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Article" },
        { 1, back, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, fwd, M_FORWARD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_RANDOM, WM_MOD_CTRL, 'r', "Random" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_FIND, WM_MOD_CTRL, 'f', "Find..." },
        { 1, 0, M_FINDNEXT, 0, WM_KEY_HID(HID_F3), "Find Next" },
        { 1, art, M_COPYLINK, 0, 0, "Copy Link" },
        { 1, art, M_WEB, 0, 0, "Open in Web Browser" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, app.show_list ? WM_MENU_CHECKED : 0, M_CONTENTS, 0, 0, "Contents Pane" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, (en ? WM_MENU_CHECKED : 0) | (can_switch ? 0 : (en ? 0 : WM_MENU_DISABLED)), M_LANG_EN, 0, 0, "English" },
        { 1, (en ? 0 : WM_MENU_CHECKED) | (can_switch ? 0 : (en ? WM_MENU_DISABLED : 0)), M_LANG_PT, 0, 0, "Portuguese" },
        { 0, 0, 0, 0, 0, "Wiki" },
        { 1, 0, M_OPTIONS, 0, 0, "Options..." },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static void update_ui(void)
{
    ui_widget_enable(app.b_back, wiki_hist_peek(&app.tab.hist, -1) != NULL);
    ui_widget_enable(app.b_fwd, wiki_hist_peek(&app.tab.hist, 1) != NULL);
    ui_widget_set_text(app.b_lang, strcmp(app.tab.lang, "pt") == 0 ? "Portuguese" : "English");
    ui_widget_enable(app.b_lang, can_switch_language());
    send_menu();
}

static void set_title(void)
{
    char title[WIKI_TITLE_MAX + 16];
    snprintf(title, sizeof title, "Wikipedia - %s", app.tab.title);
    ui_window_set_title(app.win, app.tab.title[0] != '\0' ? title : "Wikipedia");
}

// ---- The left list: contents or suggestions -----------------------------------------------------

static void fill_contents(void)
{
    app.mode = LIST_CONTENTS;
    ui_list_clear(app.list);
    int n = ui_view_heading_count(app.view);
    for (int i = 0; i < n; i++) {
        int level;
        const char *text;
        if (ui_view_heading(app.view, i, &level, &text, NULL) != 0)
            continue;
        char row[WIKI_TITLE_MAX];
        int indent = level > 2 ? (level - 2) * 2 : 0;
        snprintf(row, sizeof row, "%*s%s", indent, "", text);
        ui_list_add(app.list, row, i);
    }
}

static void fill_suggestions(char **titles, int n)
{
    app.mode = LIST_SUGGEST;
    ui_list_clear(app.list);
    for (int i = 0; i < n; i++)
        ui_list_add(app.list, titles[i], i);
}

// ---- Articles -----------------------------------------------------------------------------------

static void stop_loading(void)
{
    if (!app.loading)
        return;
    http_fetch_clear(app.fetch);   // no result comes for anything it held
    app.loading = false;
}

static const char *other_lang(const char *lang)
{
    return strcmp(lang, "en") == 0 ? "pt" : "en";
}

// Show a page (an article's cleaned HTML, or a results page) and join the history the way
// app.nav says. title is what the history keeps (the redirect's target for an article).
static void show_page(const char *title, bool search, const char *display, const char *other, const char *html,
                      size_t len)
{
    long long t0 = now_ms();
    int old_scroll = ui_view_scroll(app.view);   // where the page being left stays
    if (ui_view_set_html(app.view, html, len, "UTF-8") < 0) {
        status("Can't show %s: %s", title, strerror(errno));
        return;
    }
    long long layout_ms = now_ms() - t0;
    wiki_hist *h = &app.tab.hist;
    wiki_entry *old = wiki_hist_cur(h);
    if (old != NULL)
        old->scroll = old_scroll;
    switch (app.nav) {
    case NAV_NEW: wiki_hist_push(h, app.want.lang, title, app.want.anchor); break;
    case NAV_BACK: wiki_hist_go(h, -1); break;
    case NAV_FORWARD: wiki_hist_go(h, 1); break;
    }
    wiki_entry *cur = wiki_hist_cur(h);
    snprintf(cur->title, sizeof cur->title, "%s", title);
    cur->search = search;
    if (cur->anchor[0] != '\0') {
        if (ui_view_scroll_to_anchor(app.view, cur->anchor) != 0)
            status("No section \"%s\" in %s", cur->anchor, title);
    } else {
        ui_view_set_scroll(app.view, cur->scroll);
    }
    snprintf(app.tab.lang, sizeof app.tab.lang, "%s", cur->lang);
    snprintf(app.tab.other, sizeof app.tab.other, "%s", other);
    snprintf(app.tab.title, sizeof app.tab.title, "%s", display);
    app.tab.kind = search ? K_SEARCH : K_ARTICLE;
    fill_contents();
    set_title();
    update_ui();
    status("%s", app.tab.title);
    if (!search) {
        if (app.tm.cached)
            fprintf(stderr, "wiki: %s cached (%zu KB) layout %lld ms\n", title, len / 1024, layout_ms);
        else
            fprintf(stderr, "wiki: %s fetch %lld ms (%zu KB) json %lld ms clean %lld ms (%zu KB -> %zu KB) layout %lld ms\n",
                    title, app.tm.fetch, app.tm.raw / 1024, app.tm.json, app.tm.clean, app.tm.raw / 1024,
                    app.tm.cleaned / 1024, layout_ms);
    }
}

// Ask for the page in entry (its scroll and anchor are where to put it when it arrives): from
// the cache when it is there, else from the API.
static void load(const wiki_entry *want, nav_t nav)
{
    char url[WIKI_URL_MAX];
    int rc = want->search ? wiki_url_search(url, sizeof url, want->lang, want->title)
                          : wiki_url_parse(url, sizeof url, want->lang, want->title);
    if (rc != 0) {
        status("Can't open \"%s\": the title is too long", want->title);
        return;
    }
    http_fetch_clear(app.fetch);   // stale answers never land (suggestions are dropped too)
    app.suggest_seq++;
    app.loading = false;
    app.want = *want;
    app.nav = nav;
    app.article_seq++;
    if (!want->search) {
        wiki_cached *c = wiki_cache_get(&app.cache, want->lang, want->title);
        if (c != NULL) {
            app.tm.cached = true;
            show_page(c->title, false, c->display, c->other, c->html, c->len);
            return;
        }
    }
    if (http_fetch_add(app.fetch, url, (want->search ? TAG_SEARCH : TAG_ARTICLE) | (int)(app.article_seq << 4)) != 0) {
        status("Can't start the fetch: %s", strerror(errno));
        return;
    }
    app.loading = true;
    app.t_start = now_ms();
    status("%s %s...", want->search ? "Searching for" : "Loading", want->title);
}

static void open_title(const char *title, const char *anchor)
{
    wiki_entry e;
    memset(&e, 0, sizeof e);
    snprintf(e.lang, sizeof e.lang, "%s", app.tab.lang);
    snprintf(e.title, sizeof e.title, "%s", title);
    snprintf(e.anchor, sizeof e.anchor, "%s", anchor != NULL ? anchor : "");
    load(&e, NAV_NEW);
}

static void go(int delta)
{
    wiki_entry *e = wiki_hist_peek(&app.tab.hist, delta);
    if (e == NULL)
        return;
    wiki_entry want = *e;
    load(&want, delta < 0 ? NAV_BACK : NAV_FORWARD);
}

static void random_article(void)
{
    char url[WIKI_URL_MAX];
    if (wiki_url_random(url, sizeof url, app.tab.lang) != 0)
        return;
    http_fetch_clear(app.fetch);
    app.suggest_seq++;
    app.article_seq++;
    if (http_fetch_add(app.fetch, url, TAG_RANDOM | (int)(app.article_seq << 4)) != 0) {
        app.loading = false;
        status("Can't start the fetch: %s", strerror(errno));
        return;
    }
    app.loading = true;
    status("Choosing an article...");
}

// Switch to language lang: an article becomes its translation; with no article open (or a
// results page) only the language of the next search changes.
static void set_language(const char *lang)
{
    if (strcmp(lang, app.tab.lang) == 0)
        return;
    if (app.tab.kind == K_ARTICLE) {
        if (app.tab.other[0] == '\0') {
            status("This article has no %s version", strcmp(lang, "pt") == 0 ? "Portuguese" : "English");
            return;
        }
        wiki_entry e;
        memset(&e, 0, sizeof e);
        snprintf(e.lang, sizeof e.lang, "%s", lang);
        snprintf(e.title, sizeof e.title, "%s", app.tab.other);
        load(&e, NAV_NEW);
        return;
    }
    snprintf(app.tab.lang, sizeof app.tab.lang, "%s", lang);
    update_ui();
    status("Searches are now in %s", strcmp(lang, "pt") == 0 ? "Portuguese" : "English");
}

// ---- Fetch results ------------------------------------------------------------------------------

static bool fetch_failed(const http_fetch_result *r, const char *what)
{
    if (r->status == 0) {
        status("Can't load %s: %s", what, r->err);
        return true;
    }
    if (r->status != 200) {
        status("Can't load %s: HTTP %d", what, r->status);
        return true;
    }
    return false;
}

static void got_article(http_fetch_result *r)
{
    app.loading = false;
    app.tm.cached = false;
    app.tm.fetch = now_ms() - app.t_start;
    if (fetch_failed(r, app.want.title))
        return;
    long long t0 = now_ms();
    wiki_article art;
    char err[WIKI_ERR_MAX];
    int rc = wiki_read_parse(r->body != NULL ? r->body : "", r->len, &art, err, sizeof err);
    if (rc == -2 && strcmp(err, "missingtitle") == 0) {
        wiki_entry e = app.want;   // no such article: the results page for the same text
        e.search = true;
        e.anchor[0] = '\0';
        load(&e, app.nav);
        return;
    }
    if (rc != 0) {
        status("Can't read %s: %s", app.want.title, err);
        return;
    }
    app.tm.json = now_ms() - t0;
    t0 = now_ms();
    size_t clen = 0;
    char *clean = wiki_clean(art.html, art.html_len, app.want.lang, &clen);
    if (clean == NULL) {   // out of memory: the raw HTML is better than nothing
        clean = art.html;
        clen = art.html_len;
        art.html = NULL;
    }
    app.tm.clean = now_ms() - t0;
    app.tm.raw = art.html_len;
    app.tm.cleaned = clen;
    const wiki_langlink *ol = wiki_article_lang(&art, other_lang(app.want.lang));
    wiki_cached *c = wiki_cache_put(&app.cache, app.want.lang, art.title, art.display[0] != '\0' ? art.display : art.title,
                                    ol != NULL ? ol->title : "", clean, clen);
    if (c == NULL)
        status("Can't keep %s: out of memory", art.title);
    else
        show_page(c->title, false, c->display, c->other, c->html, c->len);
    wiki_article_free(&art);
}

static void got_search(http_fetch_result *r)
{
    app.loading = false;
    if (fetch_failed(r, app.want.title))
        return;
    char err[WIKI_ERR_MAX], *html;
    size_t len;
    int hits;
    if (wiki_read_search(r->body != NULL ? r->body : "", r->len, app.want.title, &html, &len, &hits, err,
                         sizeof err) != 0) {
        status("Can't search for %s: %s", app.want.title, err);
        return;
    }
    char display[WIKI_TITLE_MAX + 16];
    snprintf(display, sizeof display, "Search: %s", app.want.title);
    show_page(app.want.title, true, display, "", html, len);
    free(html);
    if (hits == 0)
        status("No results for %s", app.want.title);
    else
        status("%d result%s for %s", hits, hits == 1 ? "" : "s", app.want.title);
}

static void got_random(http_fetch_result *r)
{
    app.loading = false;
    if (fetch_failed(r, "a random article"))
        return;
    char title[WIKI_TITLE_MAX], err[WIKI_ERR_MAX];
    if (wiki_read_random(r->body != NULL ? r->body : "", r->len, title, sizeof title, err, sizeof err) != 0) {
        status("Can't choose an article: %s", err);
        return;
    }
    open_title(title, NULL);
}

static void got_suggest(http_fetch_result *r)
{
    char **titles;
    int n;
    char err[WIKI_ERR_MAX];
    if (r->status != 200 || r->body == NULL || wiki_read_suggest(r->body, r->len, &titles, &n, err, sizeof err) != 0)
        return;   // a failed suggestion is not worth a message
    if (n > 0 && strcmp(ui_widget_text(app.search), "") != 0) {
        fill_suggestions(titles, n);
        status("Suggestions");
    }
    wiki_free_strings(titles, n);
}

static void on_fetch(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    http_fetch_result r;
    while (http_fetch_next(app.fetch, &r)) {
        unsigned seq = (unsigned)r.tag >> 4;
        bool current = seq == app.article_seq && app.loading;
        if ((r.tag & 15) == TAG_ARTICLE && current)
            got_article(&r);
        else if ((r.tag & 15) == TAG_SEARCH && current)
            got_search(&r);
        else if ((r.tag & 15) == TAG_RANDOM && current)
            got_random(&r);
        else if ((r.tag & 15) == TAG_SUGGEST && seq == app.suggest_seq)
            got_suggest(&r);
        free(r.body);
    }
}

// ---- Search -------------------------------------------------------------------------------------

static void suggest_fire(int id, void *user)
{
    (void)id;
    (void)user;
    app.suggest_timer = -1;
    const char *text = ui_widget_text(app.search);
    if (utf8_chars(text) < SUGGEST_MIN) {
        if (app.mode == LIST_SUGGEST)
            fill_contents();
        return;
    }
    char url[WIKI_URL_MAX];
    if (wiki_url_suggest(url, sizeof url, app.tab.lang, text) != 0)
        return;
    app.suggest_seq++;
    http_fetch_add(app.fetch, url, TAG_SUGGEST | (int)(app.suggest_seq << 4));
}

static void on_search_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    if (app.suggest_timer >= 0)
        ui_timer_cancel(app.suggest_timer);
    app.suggest_timer = ui_timer(SUGGEST_MS, false, suggest_fire, NULL);
}

static void on_search_enter(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    const char *text = ui_widget_text(app.search);
    if (text[0] == '\0')
        return;
    open_title(text, NULL);
    ui_widget_focus(app.view);
}

static void on_list_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    if (app.mode != LIST_CONTENTS)
        return;   // a suggestion opens on Enter or a double click, not on every arrow key
    int row = ui_list_selected(app.list);
    const char *anchor;
    if (row >= 0 && ui_view_heading(app.view, (int)ui_list_data(app.list, row), NULL, NULL, &anchor) == 0)
        ui_view_scroll_to_anchor(app.view, anchor);
}

static void on_list_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int row = ui_list_selected(app.list);
    if (row < 0)
        return;
    if (app.mode == LIST_SUGGEST) {
        open_title(ui_list_text(app.list, row), NULL);
        ui_widget_focus(app.view);
    } else {
        on_list_changed(NULL, 0, NULL, NULL);
    }
}

// ---- Links --------------------------------------------------------------------------------------

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const char *href = ((const ui_view_link *)arg)->target;
    char title[WIKI_TITLE_MAX], anchor[WIKI_TITLE_MAX];
    switch (wiki_classify_link(href, title, sizeof title, anchor, sizeof anchor)) {
    case WIKI_LINK_ANCHOR:
        if (ui_view_scroll_to_anchor(app.view, anchor) != 0)
            status("No section \"%s\"", anchor);
        break;
    case WIKI_LINK_ARTICLE:
        open_title(title, anchor);
        break;
    case WIKI_LINK_SKIP:
        status("Not followed: %s", href);
        break;
    case WIKI_LINK_EXTERNAL: {
        char url[WIKI_URL_MAX];
        if (href[0] == '/' && href[1] == '/')
            snprintf(url, sizeof url, "https:%s", href);
        else if (href[0] == '/')
            snprintf(url, sizeof url, "https://%s.wikipedia.org%s", app.tab.lang, href);
        else
            snprintf(url, sizeof url, "%s", href);
        open_in_browser(url);
        break;
    }
    }
}

// ---- Menu commands ------------------------------------------------------------------------------

static void find_run(const ui_find_req *r)
{
    if (ui_view_find(app.view, r->what, r->flags) != 1)
        status("Not found: %s", r->what);
}

static void on_find(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    if (event != UI_FIND)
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

static bool page_url(char *url, size_t size)
{
    return app.tab.title[0] != '\0' && wiki_hist_cur(&app.tab.hist) != NULL
           && wiki_url_page(url, size, app.tab.lang, wiki_hist_cur(&app.tab.hist)->title) == 0;
}

static void show_contents_pane(bool on)
{
    app.show_list = on;
    ui_split_show(app.split, 0, on);
    send_menu();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    char url[WIKI_URL_MAX];
    switch (*(int *)arg) {
    case M_BACK: go(-1); break;
    case M_FORWARD: go(1); break;
    case M_FIND: open_find(); break;
    case M_FINDNEXT:
        if (app.has_find)
            find_run(&app.find);
        else
            open_find();
        break;
    case M_COPYLINK:
        if (page_url(url, sizeof url) && ui_clip_set_text(url, strlen(url)) < 0)
            status("Can't copy: %s", strerror(errno));
        break;
    case M_WEB:
        if (page_url(url, sizeof url))
            open_in_browser(url);
        break;
    case M_QUIT: ui_quit(); break;
    case M_COPY:
        ui_widget_edit(ui_window_focused(app.win) == app.search ? app.search : app.view, UI_EDIT_COPY);
        break;
    case M_SELALL:
        ui_widget_edit(ui_window_focused(app.win) == app.search ? app.search : app.view, UI_EDIT_SELECT_ALL);
        break;
    case M_CONTENTS: show_contents_pane(!app.show_list); break;
    case M_RANDOM: random_article(); break;
    case M_LANG_EN: set_language("en"); break;
    case M_LANG_PT: set_language("pt"); break;
    case M_OPTIONS:
        if (wiki_options_dialog(app.win, &app.opts))
            status("Options saved (the language applies at the next start)");
        break;
    }
}

static void on_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    if (w == app.b_random)
        random_article();
    else if (w == app.b_lang)
        set_language(other_lang(app.tab.lang));
    else
        go(w == app.b_back ? -1 : 1);
}

// ---- Keys and layout ----------------------------------------------------------------------------

// Keys the children leave bubble here: Backspace goes Back, Esc stops a load (or closes the
// suggestions), Down in the search box moves into the list.
static int root_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_KEY_DOWN) {
        const ui_key *k = arg;
        bool in_search = ui_window_focused(app.win) == app.search;
        if (k->hid == HID_BACKSPACE && k->mods == 0 && !in_search) {
            go(-1);
            return 1;
        }
        if (k->hid == HID_ESC && k->mods == 0) {
            if (app.loading) {
                stop_loading();
                status("Stopped");
            } else if (app.mode == LIST_SUGGEST) {
                fill_contents();
                status("%s", app.tab.title);
                ui_widget_focus(app.view);
            }
            return 1;
        }
        if (k->hid == HID_DOWN && k->mods == 0 && in_search && ui_list_count(app.list) > 0) {
            ui_widget_focus(app.list);
            if (ui_list_selected(app.list) < 0)
                ui_list_select(app.list, 0, true);
            return 1;
        }
    }
    return ui_default_proc(w, msg, arg);
}

static void layout_panes(void)
{
    int w, h;
    ui_widget_rect(ui_split_pane(app.split, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.list, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.split, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.view, 0, 0, w, h);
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
    ui_widget_move(app.b_back, 4, 3, 56, 24);
    ui_widget_move(app.b_fwd, 64, 3, 72, 24);
    int right = w - 4 - 84;
    ui_widget_move(app.b_lang, right, 3, 84, 24);
    right -= 64;
    ui_widget_move(app.b_random, right, 3, 60, 24);
    ui_widget_move(app.search, 140, 4, right - 144 > 40 ? right - 144 : 40, 22);
    int sh = h - TB_H - app.status_h;
    ui_widget_move(app.split, 0, TB_H, w, sh > 40 ? sh : 40);   // UI_SPLIT_LAYOUT follows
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
    app.win = ui_window_new("Wikipedia", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.root = ui_widget_new(app.win, root_proc, 0, 0, w, h, 0);
    if (app.root == NULL)
        return false;
    app.b_back = ui_button_new(app.root, 0, 0, 1, 1, "Back");
    app.b_fwd = ui_button_new(app.root, 0, 0, 1, 1, "Forward");
    app.b_random = ui_button_new(app.root, 0, 0, 1, 1, "Random");
    app.b_lang = ui_button_new(app.root, 0, 0, 1, 1, "English");
    app.search = ui_field_new(app.root, 0, 0, 1, 0);
    app.split = ui_split_new(app.root, 0, TB_H, w, 100, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.b_back == NULL || app.b_fwd == NULL || app.b_random == NULL || app.b_lang == NULL || app.search == NULL || app.split == NULL || app.status == NULL)
        return false;
    app.list = ui_list_new(ui_split_pane(app.split, 0), 0, 0, LIST_W, 100, 0);
    app.view = ui_view_new(ui_split_pane(app.split, 1), 0, 0, 100, 100, 0);
    if (app.list == NULL || app.view == NULL)
        return false;
    ui_split_set_min(app.split, 80, 120);
    ui_split_set_size(app.split, LIST_W);
    app.show_list = true;
    app.status_h = ui_font_height(app.win) + 6;
    ui_on(app.b_back, UI_CLICKED, on_button, NULL);
    ui_on(app.b_fwd, UI_CLICKED, on_button, NULL);
    ui_on(app.b_random, UI_CLICKED, on_button, NULL);
    ui_on(app.b_lang, UI_CLICKED, on_button, NULL);
    ui_on(app.search, UI_CHANGED, on_search_changed, NULL);
    ui_on(app.search, UI_ACTIVATE, on_search_enter, NULL);
    ui_on(app.list, UI_CHANGED, on_list_changed, NULL);
    ui_on(app.list, UI_ACTIVATE, on_list_activate, NULL);
    ui_on(app.view, UI_LINK, on_link, NULL);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_timer(1000, true, reap, NULL);
    layout(w, h);
    layout_panes();
    return true;
}

static const char HINT[] = "Type in the search box above to find an article, or choose Article > Random.\n";

int main(int argc, char **argv)
{
    if (argc >= 2 && argv[1][0] == '-') {
        fprintf(stderr, "usage: wiki [TITLE]\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "wiki: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.suggest_timer = -1;
    wiki_options_load(&app.opts);
    snprintf(app.tab.lang, sizeof app.tab.lang, "%s", app.opts.lang);
    wiki_cache_init(&app.cache);
    wiki_hist_init(&app.tab.hist);
    app.pool = http_pool_new(4, 60);
    app.fetch = http_fetcher_new(app.pool, 2, FETCH_MAX, WIKI_USER_AGENT, &app.msg_fd);
    if (app.fetch == NULL) {
        fprintf(stderr, "wiki: can't start the fetcher: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "wiki: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_watch_fd(app.msg_fd, POLLIN, on_fetch, NULL);
    ui_view_set_markdown(app.view, HINT, sizeof HINT - 1);
    update_ui();
    ui_widget_focus(app.search);
    if (argc >= 2) {
        char title[WIKI_TITLE_MAX] = "";
        for (int i = 1; i < argc; i++)
            snprintf(title + strlen(title), sizeof title - strlen(title), "%s%s", i > 1 ? " " : "", argv[i]);
        ui_widget_set_text(app.search, title);
        open_title(title, NULL);
        ui_widget_focus(app.view);
    }
    ui_run();
    http_fetcher_free(app.fetch);
    http_pool_free(app.pool);
    wiki_cache_free(&app.cache);
    ui_exit();
    return 0;
}
