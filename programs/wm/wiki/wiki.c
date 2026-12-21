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
#include "image.h"
#include "ui.h"
#include "ui_view.h"
#include "wiki_api.h"
#include "wiki_cache.h"
#include "wiki_clean.h"
#include "wiki_hist.h"
#include "wiki_imgcache.h"
#include "wiki_options.h"
#include "wiki_sections.h"
#include "wiki_tabs.h"

#define WEB_PROG "/sys/wm/web"
#define WIN_W 640
#define WIN_H 400
#define TB_H 30
#define LIST_W 170
#define SUGGEST_MS 300
#define SUGGEST_MIN 2          // characters before suggestions are asked for
#define FETCH_MAX (4 << 20)    // an answer is cut at 4 MB
#define SECTION_MS 250         // how often the shown article is checked for sections to load
#define IMG_FETCH_MAX (1 << 20)   // a picture is cut at 1 MB
#define IMG_PER_PAGE 40        // pictures asked for in one article; the rest stay [alt]
#define IMG_URL_MAX 512
#define TAB_LABEL_CHARS 22     // a tab's text is cut to this many characters

#define HID_BACKSPACE 0x2A
#define HID_ESC 0x29
#define HID_DOWN 0x51
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F
#define HID_F3 0x3C
#define HID_TAB 0x2B

// A request's tag: kind (4 bits), the tab's id (8 bits; 0 for suggestions, which belong to the
// window) and a sequence (19 bits) that changes with each ask, so an old answer is told apart.
enum { TAG_ARTICLE = 1, TAG_SUGGEST = 2, TAG_SEARCH = 3, TAG_RANDOM = 4, TAG_OUTLINE = 5, TAG_SECTION = 6 };
#define SEQ_MASK 0x7FFFFu
#define MAKE_TAG(kind, id, seq) ((int)((kind) | ((unsigned)(id) << 4) | (((seq) & SEQ_MASK) << 12)))

enum {
    M_BACK = 1, M_FORWARD, M_FIND, M_FINDNEXT, M_COPYLINK, M_WEB, M_QUIT, M_COPY, M_SELALL, M_CONTENTS,
    M_RANDOM, M_LANG_EN, M_LANG_PT, M_OPTIONS, M_NEWTAB, M_CLOSETAB, M_NEXTTAB, M_PREVTAB, M_SELTAB, M_THEME,
    M_IMAGES
};

// What the left list shows.
typedef enum { LIST_CONTENTS, LIST_SUGGEST } list_mode;

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *root, *tabbar, *b_back, *b_fwd, *b_random, *b_lang, *search, *split, *list, *view, *status;
    int status_h;
    int win_w, win_h;     // the window's size at the last layout (0 before the first)
    wiki_tabs tabs;
    wiki_tab *tab;        // the shown tab
    char last_lang[WIKI_LANG_MAX];   // the language chosen last: new tabs start in it
    wiki_cache cache;     // cleaned HTML of the last articles (owns it)
    wiki_options opts;
    list_mode mode;
    bool outline_rows;    // the contents rows come from the sections outline (data = its index)
    bool show_list;
    // The fetches.
    http_pool *pool;
    http_fetcher *fetch;
    int msg_fd;
    // Suggestions.
    unsigned suggest_seq;
    int suggest_timer;
    int last_scroll;      // the scroll the sections check last saw (-1: look again)
    // The page ui_view_load_html is laying out (18.16.5c): until UI_LOADED the view still holds
    // the old one, so the scroll, the anchor and the contents wait for it.
    struct {
        bool on;
        int tab_id;
        int part;             // -1: a page (article or results); else the section that grew it
        int scroll;           // where to put the view, unless anchor is set
        char anchor[WIKI_TITLE_MAX];
        char what[WIKI_TITLE_MAX];   // for the error line
        char log[WIKI_TITLE_MAX + 160];   // the timing line, without its layout figure ("": none)
        long long t0;
    } load;
    ui_find_req find;
    bool has_find;
    // Pictures (17.15e): a second fetcher, the pictures asked for and not yet answered, and the
    // converted ones kept by URL.
    http_fetcher *imgs;
    int img_fd;
    wiki_imgcache *img_cache;
    struct img_wait {
        int index;            // the view's request id
        int job;              // the fetch (one per URL; its tag)
        int max_w, max_h;
        char url[IMG_URL_MAX];
    } img_wait[IMG_PER_PAGE];
    int img_nwait, img_job;
    // Handed to the view's worker (ui_view_set_image_data) and not yet answered by UI_IMAGE_DONE:
    // the picture's index and URL, to cache the first conversion per URL. Full: not cached.
    struct img_conv {
        int index;
        char url[IMG_URL_MAX];
    } img_conv[IMG_PER_PAGE];
    int img_nconv;
    int img_queued, img_done;   // this article: downloads started, finished
    long long img_t0;
    bool sections_once;   // the next load() goes by sections whatever the option says (18.11.2)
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
    return app.tab->kind != K_ARTICLE || app.tab->other[0] != '\0';
}

static void send_menu(void)
{
    unsigned back = wiki_hist_peek(&app.tab->hist, -1) != NULL ? 0 : WM_MENU_DISABLED;
    unsigned fwd = wiki_hist_peek(&app.tab->hist, 1) != NULL ? 0 : WM_MENU_DISABLED;
    unsigned art = app.tab->kind == K_ARTICLE ? 0 : WM_MENU_DISABLED;
    unsigned many = app.tabs.n > 1 ? 0 : WM_MENU_DISABLED;
    bool en = strcmp(app.tab->lang, "en") == 0;
    bool can_switch = can_switch_language();
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Article" },
        { 1, 0, M_NEWTAB, WM_MOD_CTRL, 't', "New Tab" },
        { 1, 0, M_CLOSETAB, WM_MOD_CTRL, 'w', "Close Tab" },
        { 1, many, M_NEXTTAB, WM_MOD_CTRL, WM_KEY_HID(HID_TAB), "Next Tab" },
        { 1, many, M_PREVTAB, WM_MOD_CTRL | WM_MOD_SHIFT, WM_KEY_HID(HID_TAB), "Previous Tab" },
        { 1, 0, M_SELTAB, 0, 0, "Open Selection in New Tab" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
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
        { 1, app.opts.images ? WM_MENU_CHECKED : 0, M_IMAGES, 0, 0, "Images" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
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
    ui_widget_enable(app.b_back, wiki_hist_peek(&app.tab->hist, -1) != NULL);
    ui_widget_enable(app.b_fwd, wiki_hist_peek(&app.tab->hist, 1) != NULL);
    ui_widget_set_text(app.b_lang, strcmp(app.tab->lang, "pt") == 0 ? "Portuguese" : "English");
    ui_widget_enable(app.b_lang, can_switch_language());
    send_menu();
}

static void set_title(void)
{
    char title[WIKI_TITLE_MAX + 16];
    snprintf(title, sizeof title, "Wikipedia - %s", app.tab->title);
    ui_window_set_title(app.win, app.tab->title[0] != '\0' ? title : "Wikipedia");
}

// ---- The left list: contents or suggestions -----------------------------------------------------

static wiki_sections *tab_secs(wiki_tab *t);

static void fill_contents(void)
{
    app.mode = LIST_CONTENTS;
    ui_list_clear(app.list);
    wiki_sections *ws = tab_secs(app.tab);
    app.outline_rows = ws != NULL;
    if (ws != NULL) {   // the outline, not the headings the view has laid out so far
        for (int i = 0; i < ws->noutline; i++) {
            char row[WIKI_TITLE_MAX];
            int indent = ws->outline[i].level > 2 ? (ws->outline[i].level - 2) * 2 : 0;
            snprintf(row, sizeof row, "%*s%s", indent, "", ws->outline[i].text);
            ui_list_add(app.list, row, i);
        }
        return;
    }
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

// ---- Tabs ---------------------------------------------------------------------------------------

static void layout(int w, int h);

static const char HINT[] = "Type in the search box above to find an article, or choose Article > Random.\n";
static const char LOADING[] = "Loading...\n";

// The tab strip's text: the page's title cut to fit, "New tab" while there is none.
static void tab_label(const wiki_tab *t, char *out, size_t size)
{
    const char *s = t->title[0] != '\0' ? t->title : "New tab";
    size_t i = 0;
    int chars = 0;
    while (s[i] != '\0' && i + 4 < size) {
        if (((unsigned char)s[i] & 0xC0) != 0x80 && chars++ == TAB_LABEL_CHARS)
            break;
        i++;
    }
    bool cut = s[i] != '\0';
    snprintf(out, size, "%.*s%s", (int)i, s, cut ? "..." : "");
}

static void sync_tab_label(const wiki_tab *t)
{
    int i = wiki_tabs_index(&app.tabs, t);
    char label[WIKI_TITLE_MAX];
    tab_label(t, label, sizeof label);
    if (i >= 0)
        ui_tabs_set_text(app.tabbar, i, label);
}

// The strip shows with two tabs or more; the panes below give it its height.
static void show_strip(void)
{
    bool on = app.tabs.n > 1;
    if (ui_widget_show(app.tabbar, on) != 0 || app.win_w == 0)
        return;
    layout(app.win_w, app.win_h);
}

// A new empty tab at index in language lang, with its place in the strip.
static wiki_tab *add_tab(int index, const char *lang)
{
    wiki_tab *t = wiki_tabs_add(&app.tabs, index, lang);
    if (t == NULL)
        return NULL;
    index = wiki_tabs_index(&app.tabs, t);
    if (ui_tabs_insert(app.tabbar, index, "New tab", t->id) < 0) {
        wiki_tabs_close(&app.tabs, index);
        return NULL;
    }
    ui_tabs_set_closable(app.tabbar, index, true);
    show_strip();
    return t;
}

// ---- Articles -----------------------------------------------------------------------------------

// Only the shown tab talks on the status line.
static void tstatus(const wiki_tab *t, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void tstatus(const wiki_tab *t, const char *fmt, ...)
{
    if (t != app.tab)
        return;
    char text[WIKI_TITLE_MAX + 96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

static bool others_loading(const wiki_tab *t)
{
    for (int i = 0; i < app.tabs.n; i++)
        if (app.tabs.t[i] != t && (app.tabs.t[i]->loading || app.tabs.t[i]->sec_busy))
            return true;
    return false;
}

// Forget t's load. Its answer is dropped by its sequence; when no other tab waits, the
// fetcher's queue is cleared too (nothing is downloaded for nobody).
static void stop_loading(wiki_tab *t)
{
    if (!t->loading)
        return;
    t->loading = false;
    t->seq++;
    if (!others_loading(t))
        http_fetch_clear(app.fetch);
}

static const char *other_lang(const char *lang)
{
    return strcmp(lang, "en") == 0 ? "pt" : "en";
}

// Ask the view for t's page, laid out on its worker (a big article takes seconds: the window
// keeps answering); on_loaded finishes what app.load says. When the copy runs out of memory
// the cache gives back its oldest articles (a hidden tab whose article is gone fetches it again
// when shown) and it tries again.
static int set_html(const wiki_tab *t, const char *html, size_t len)
{
    for (;;) {
        if (ui_view_load_html(app.view, html, len, "UTF-8") >= 0) {
            app.load.on = true;
            app.load.tab_id = t->id;
            app.load.part = -1;
            app.load.anchor[0] = '\0';
            app.load.log[0] = '\0';
            app.load.t0 = now_ms();
            return 0;
        }
        if (errno != ENOMEM || !wiki_cache_shrink(&app.cache))
            return -1;
    }
}

// ---- Pictures -----------------------------------------------------------------------------------

// A new page replaces the old one: its pictures are no longer wanted (the downloads stop; the
// cache keeps what arrived). Not for a page rebuilt with more sections, whose requests come again.
static void images_new_page(void)
{
    http_fetch_clear(app.imgs);
    app.img_nwait = 0;
    app.img_nconv = 0;
    app.img_queued = app.img_done = 0;
    app.img_t0 = 0;
}

// The absolute URL of a picture src (https: was made explicit by wiki_clean). false: not one we fetch.
static bool image_url(const char *src, char *url, size_t size)
{
    int n;
    if (strncmp(src, "https://", 8) == 0 || strncmp(src, "http://", 7) == 0)
        n = snprintf(url, size, "%s", src);
    else if (strncmp(src, "//", 2) == 0)
        n = snprintf(url, size, "https:%s", src);
    else if (src[0] == '/')
        n = snprintf(url, size, "https://%s.wikipedia.org%s", app.tab->lang, src);
    else
        return false;
    return n > 0 && (size_t)n < size;
}

static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_view_image_req *r = arg;
    char url[IMG_URL_MAX];
    if (!app.opts.images || !image_url(r->src, url, sizeof url)) {
        ui_view_image_failed(w, r->index);
        return;
    }
    size_t n;
    const void *fvb = wiki_imgcache_get(app.img_cache, url, &n);
    if (fvb != NULL) {
        ui_view_set_image(w, r->index, fvb, n);   // a failure (ENOSPC: over the view's budget) answers too: [alt]
        return;
    }
    int job = -1;   // the same URL already on its way: share its download
    for (int i = 0; i < app.img_nwait; i++)
        if (strcmp(app.img_wait[i].url, url) == 0)
            job = app.img_wait[i].job;
    if (app.img_nwait >= IMG_PER_PAGE || (job < 0 && app.img_queued >= IMG_PER_PAGE)) {
        ui_view_image_failed(w, r->index);
        return;
    }
    if (job < 0) {
        job = ++app.img_job;
        if (http_fetch_add(app.imgs, url, job) != 0) {
            fprintf(stderr, "wiki: image %s: %s\n", url, strerror(errno));
            ui_view_image_failed(w, r->index);
            return;
        }
        if (app.img_queued++ == 0)
            app.img_t0 = now_ms();
    }
    struct img_wait *q = &app.img_wait[app.img_nwait++];
    q->index = r->index;
    q->job = job;
    q->max_w = r->max_w;
    q->max_h = r->max_h;
    snprintf(q->url, sizeof q->url, "%s", url);
}

// A picture arrived: hand it to the view's worker once per box asked for (it converts off the UI
// thread; UI_IMAGE_DONE keeps the first conversion, see on_image_done).
static void got_image(const http_fetch_result *r)
{
    const char *url = NULL;
    for (int i = 0; i < app.img_nwait && url == NULL; i++)
        if (app.img_wait[i].job == r->tag)
            url = app.img_wait[i].url;
    if (url == NULL)
        return;
    const char *why = r->status != 200 ? (r->status == 0 ? r->err : "HTTP error") : r->truncated ? "over 1 MB" : "";
    for (int i = 0; i < app.img_nwait; i++) {
        struct img_wait *q = &app.img_wait[i];
        if (q->job != r->tag)
            continue;
        if (why[0] == '\0' && ui_view_set_image_data(app.view, q->index, r->body, r->len) == 0) {
            if (app.img_nconv < IMG_PER_PAGE) {
                struct img_conv *c = &app.img_conv[app.img_nconv++];
                c->index = q->index;
                snprintf(c->url, sizeof c->url, "%s", url);
            }
        } else {
            if (why[0] == '\0')
                why = strerror(errno);
            ui_view_image_failed(app.view, q->index);
        }
        q->job = 0;   // answered
    }
    if (why[0] != '\0')
        fprintf(stderr, "wiki: image %s: %s\n", url, why);
    int keep = 0;   // drop the answered entries
    for (int i = 0; i < app.img_nwait; i++)
        if (app.img_wait[i].job != 0)
            app.img_wait[keep++] = app.img_wait[i];
    app.img_nwait = keep;
    app.img_done++;
    if (app.img_nwait == 0 && app.img_done > 0)
        fprintf(stderr, "wiki: images %d in %lld ms\n", app.img_done, now_ms() - app.img_t0);
}

// The worker converted a picture: keep the first shown conversion of each URL.
static void on_image_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_view_image_done *d = arg;
    for (int i = 0; i < app.img_nconv; i++) {
        if (app.img_conv[i].index != d->index)
            continue;
        const char *url = app.img_conv[i].url;
        size_t have;
        if (d->fvb != NULL && wiki_imgcache_get(app.img_cache, url, &have) == NULL) {
            void *copy = malloc(d->n);
            if (copy != NULL) {
                memcpy(copy, d->fvb, d->n);
                wiki_imgcache_put(app.img_cache, url, copy, d->n);   // takes copy
            }
        }
        app.img_conv[i] = app.img_conv[--app.img_nconv];
        return;
    }
}

static void on_images(int fd, short revents, void *user)
{
    (void)fd;
    (void)revents;
    (void)user;
    http_fetch_result r;
    while (http_fetch_next(app.imgs, &r)) {
        got_image(&r);
        free(r.body);
    }
}

static void view_message(const char *md)
{
    images_new_page();
    ui_view_set_markdown(app.view, md, strlen(md));   // drops a page being laid out
    app.load.on = false;
    fill_contents();
}

static void sec_request(wiki_tab *t, int part);
static void sec_pump(wiki_tab *t);

// The parts of the article t shows, when it was loaded section by section and the cache still has
// it (NULL: a whole article, a results page, or one the cache let go).
static wiki_sections *tab_secs(wiki_tab *t)
{
    wiki_entry *e = wiki_hist_cur(&t->hist);
    if (e == NULL || e->search)
        return NULL;
    wiki_cached *c = wiki_cache_peek(&app.cache, e->lang, e->title);
    return c != NULL ? c->secs : NULL;
}

// Scroll the view to the heading anchor in t's page. 0: done. 1: its section is not loaded yet:
// the view went to its placeholder, and the scroll is finished when the part arrives. -1: no such
// heading.
static int go_anchor(wiki_tab *t, const char *anchor)
{
    wiki_sections *ws = tab_secs(t);
    int part = ws != NULL ? wiki_sections_part_of(ws, anchor) : -1;
    if (part >= 0 && !wiki_sections_loaded(ws, part)) {
        ui_view_scroll_to_anchor(app.view, anchor);   // the placeholder's heading, when it is a level-2 one
        snprintf(t->sec_anchor, sizeof t->sec_anchor, "%s", anchor);
        ws->part[part].failed = false;
        sec_request(t, part);
        return 1;
    }
    return ui_view_scroll_to_anchor(app.view, anchor) == 0 ? 0 : -1;
}

// A page arrived for t (an article's cleaned HTML, or a results page): it joins t's history the
// way t->nav says, and when t is the shown tab the view shows it. title is what the history
// keeps (the redirect's target for an article).
static void show_page(wiki_tab *t, const char *title, bool search, const char *display, const char *other,
                      const char *html, size_t len)
{
    bool shown = t == app.tab;
    int old_scroll = 0;
    if (shown) {
        old_scroll = ui_view_scroll(app.view);   // where the page being left stays
        images_new_page();
        if (set_html(t, html, len) < 0) {
            status("Can't show %s: %s", title, strerror(errno));
            return;
        }
    }
    wiki_hist *h = &t->hist;
    wiki_entry *old = wiki_hist_cur(h);
    if (old != NULL && shown && t->nav != NAV_SHOW)
        old->scroll = old_scroll;
    switch (t->nav) {
    case NAV_NEW: wiki_hist_push(h, t->want.lang, title, t->want.anchor); break;
    case NAV_BACK: wiki_hist_go(h, -1); break;
    case NAV_FORWARD: wiki_hist_go(h, 1); break;
    case NAV_SHOW: break;
    }
    wiki_entry *cur = wiki_hist_cur(h);
    snprintf(cur->title, sizeof cur->title, "%s", title);
    cur->search = search;
    snprintf(t->lang, sizeof t->lang, "%s", cur->lang);
    snprintf(t->other, sizeof t->other, "%s", other);
    snprintf(t->title, sizeof t->title, "%s", display);
    t->kind = search ? K_SEARCH : K_ARTICLE;
    sync_tab_label(t);
    if (!shown)
        return;
    // An anchor wins when the page is new; coming back, where it was left does (on_loaded).
    if (cur->anchor[0] != '\0' && (t->nav == NAV_NEW || cur->scroll == 0))
        snprintf(app.load.anchor, sizeof app.load.anchor, "%s", cur->anchor);
    app.load.scroll = cur->scroll;
    snprintf(app.load.what, sizeof app.load.what, "%s", title);
    if (!search) {
        if (t->tm.cached)
            snprintf(app.load.log, sizeof app.load.log, "wiki: %s cached (%zu KB)", title, len / 1024);
        else
            snprintf(app.load.log, sizeof app.load.log,
                     "wiki: %s fetch %lld ms (%zu KB) json %lld ms clean %lld ms (%zu KB -> %zu KB)",
                     title, t->tm.fetch, t->tm.raw / 1024, t->tm.json, t->tm.clean, t->tm.raw / 1024,
                     t->tm.cleaned / 1024);
    }
    set_title();
    update_ui();
    status("%s", t->title);
}

// Show the cached article c in t: its HTML, or for a sectioned one the page built from the parts
// loaded so far. c is not used after the call (the cache may give back entries to make room).
static void show_cached(wiki_tab *t, wiki_cached *c)
{
    if (c->secs == NULL) {
        show_page(t, c->title, false, c->display, c->other, c->html, c->len);
        return;
    }
    snprintf(t->sec_lang, sizeof t->sec_lang, "%s", c->lang);
    snprintf(t->sec_title, sizeof t->sec_title, "%s", c->title);
    char title[WIKI_TITLE_MAX], display[WIKI_TITLE_MAX], other[WIKI_TITLE_MAX];
    snprintf(title, sizeof title, "%s", c->title);
    snprintf(display, sizeof display, "%s", c->display);
    snprintf(other, sizeof other, "%s", c->other);
    size_t len;
    char *page = wiki_sections_html(c->secs, &len);
    if (page == NULL) {
        tstatus(t, "Can't show %s: out of memory", title);
        return;
    }
    show_page(t, title, false, display, other, page, len);
    free(page);
    app.last_scroll = -1;
}

// Ask for the page in entry (its scroll and anchor are where to put it when it arrives) for
// tab t: from the cache when it is there, else from the API.
static void load(wiki_tab *t, const wiki_entry *want, wiki_nav nav)
{
    char url[WIKI_URL_MAX];
    int rc = want->search ? wiki_url_search(url, sizeof url, want->lang, want->title)
                          : wiki_url_parse(url, sizeof url, want->lang, want->title);
    if (rc != 0) {
        tstatus(t, "Can't open \"%s\": the title is too long", want->title);
        return;
    }
    if (!others_loading(t))
        http_fetch_clear(app.fetch);   // stale answers never land
    app.suggest_seq++;                 // suggestions are dropped too
    t->loading = false;
    t->sec_busy = t->sec_want = 0;
    t->sec_anchor[0] = '\0';
    t->want = *want;
    t->nav = nav;
    t->seq++;
    if (!want->search) {
        wiki_cached *c = wiki_cache_get(&app.cache, want->lang, want->title);
        if (c != NULL) {
            t->tm.cached = true;
            show_cached(t, c);
            sec_pump(t);
            return;
        }
    }
    bool by_sections = (app.opts.sections || app.sections_once) && !want->search;
    app.sections_once = false;   // forced for this one load only
    if (by_sections && wiki_url_outline(url, sizeof url, want->lang, want->title) != 0) {
        tstatus(t, "Can't open \"%s\": the title is too long", want->title);
        return;
    }
    int tag = MAKE_TAG(want->search ? TAG_SEARCH : by_sections ? TAG_OUTLINE : TAG_ARTICLE, t->id, t->seq);
    int err = http_fetch_add(app.fetch, url, tag);
    if (err != 0 && errno == ENOMEM && wiki_cache_shrink(&app.cache))
        err = http_fetch_add(app.fetch, url, tag);
    if (err != 0) {
        tstatus(t, "Can't start the fetch: %s", strerror(errno));
        return;
    }
    t->loading = true;
    t->t_start = now_ms();
    if (t == app.tab && nav == NAV_SHOW)
        view_message(LOADING);   // the tab was freed: its page comes again
    tstatus(t, "%s %s...", want->search ? "Searching for" : "Loading", want->title);
}

static void open_in(wiki_tab *t, const char *title, const char *anchor)
{
    wiki_entry e;
    memset(&e, 0, sizeof e);
    snprintf(e.lang, sizeof e.lang, "%s", t->lang);
    snprintf(e.title, sizeof e.title, "%s", title);
    snprintf(e.anchor, sizeof e.anchor, "%s", anchor != NULL ? anchor : "");
    load(t, &e, NAV_NEW);
}

static void open_title(const char *title, const char *anchor)
{
    open_in(app.tab, title, anchor);
}

// Open an article in a new tab behind the shown one (it loads in the background).
static void open_in_new_tab(const char *title, const char *anchor)
{
    wiki_tab *t = add_tab(app.tabs.cur + 1, app.tab->lang);
    if (t == NULL) {
        if (errno == ENOSPC)
            status("At most %d tabs: close one first", WIKI_TABS_MAX);
        else
            status("Can't open a tab: %s", strerror(errno));
        return;
    }
    snprintf(t->title, sizeof t->title, "%s", title);   // the strip shows it while it loads
    sync_tab_label(t);
    open_in(t, title, anchor);
    status("Opening %s in a new tab", title);
}

static void go(int delta)
{
    wiki_entry *e = wiki_hist_peek(&app.tab->hist, delta);
    if (e == NULL)
        return;
    wiki_entry want = *e;
    load(app.tab, &want, delta < 0 ? NAV_BACK : NAV_FORWARD);
}

static void random_article(void)
{
    wiki_tab *t = app.tab;
    char url[WIKI_URL_MAX];
    if (wiki_url_random(url, sizeof url, t->lang) != 0)
        return;
    if (!others_loading(t))
        http_fetch_clear(app.fetch);
    app.suggest_seq++;
    t->seq++;
    if (http_fetch_add(app.fetch, url, MAKE_TAG(TAG_RANDOM, t->id, t->seq)) != 0) {
        t->loading = false;
        status("Can't start the fetch: %s", strerror(errno));
        return;
    }
    t->loading = true;
    status("Choosing an article...");
}

// Switch to language lang: an article becomes its translation; with no article open (or a
// results page) only the language of the next search changes.
static void set_language(const char *lang)
{
    if (strcmp(lang, app.tab->lang) == 0)
        return;
    snprintf(app.last_lang, sizeof app.last_lang, "%s", lang);
    if (app.tab->kind == K_ARTICLE) {
        if (app.tab->other[0] == '\0') {
            status("This article has no %s version", strcmp(lang, "pt") == 0 ? "Portuguese" : "English");
            return;
        }
        wiki_entry e;
        memset(&e, 0, sizeof e);
        snprintf(e.lang, sizeof e.lang, "%s", lang);
        snprintf(e.title, sizeof e.title, "%s", app.tab->other);
        load(app.tab, &e, NAV_NEW);
        return;
    }
    snprintf(app.tab->lang, sizeof app.tab->lang, "%s", lang);
    update_ui();
    status("Searches are now in %s", strcmp(lang, "pt") == 0 ? "Portuguese" : "English");
}

// ---- Switching and closing tabs -----------------------------------------------------------------

// The view and the panes show the shown tab (just switched to): its page from the cache, from
// the network when the cache let it go, or the hint for an empty tab.
static void show_tab(void)
{
    wiki_tab *t = app.tab;
    wiki_entry *e = wiki_hist_cur(&t->hist);
    if (t->loading) {
        view_message(LOADING);
        status("Loading %s...", t->want.title);
    } else if (e == NULL) {
        view_message(HINT);
        status("%s", t->title);
    } else {
        wiki_entry want = *e;
        load(t, &want, NAV_SHOW);
        if (!t->loading)
            status("%s", t->title);
    }
    set_title();
    update_ui();
}

static void switch_to(int index)
{
    if (index < 0 || index >= app.tabs.n || index == app.tabs.cur)
        return;
    wiki_entry *e = wiki_hist_cur(&app.tab->hist);
    if (e != NULL && app.tab->kind != K_NONE)
        e->scroll = ui_view_scroll(app.view);
    if (app.suggest_timer >= 0) {
        ui_timer_cancel(app.suggest_timer);
        app.suggest_timer = -1;
    }
    app.suggest_seq++;
    wiki_tabs_select(&app.tabs, index);
    app.tab = wiki_tabs_shown(&app.tabs);
    ui_tabs_select(app.tabbar, index);
    show_tab();
}

static void close_tab(int index)
{
    if (index < 0 || index >= app.tabs.n)
        return;
    if (app.tabs.n == 1) {
        ui_quit();   // the last tab closes the window
        return;
    }
    bool was_shown = index == app.tabs.cur;
    if (was_shown)
        app.suggest_seq++;
    int now = wiki_tabs_close(&app.tabs, index);
    ui_tabs_remove(app.tabbar, index);
    ui_tabs_select(app.tabbar, now);
    app.tab = wiki_tabs_shown(&app.tabs);
    if (was_shown)
        show_tab();
    else
        update_ui();
    show_strip();
    if (!others_loading(NULL))
        http_fetch_clear(app.fetch);   // nothing is downloaded for a closed tab
}

static void new_tab(void)
{
    wiki_tab *t = add_tab(app.tabs.cur + 1, app.last_lang);
    if (t == NULL) {
        if (errno == ENOSPC)
            status("At most %d tabs: close one first", WIKI_TABS_MAX);
        else
            status("Can't open a tab: %s", strerror(errno));
        return;
    }
    switch_to(wiki_tabs_index(&app.tabs, t));
    ui_widget_set_text(app.search, "");
    ui_widget_focus(app.search);
}

// ---- Fetch results ------------------------------------------------------------------------------

static bool fetch_failed(wiki_tab *t, const http_fetch_result *r, const char *what)
{
    if (r->status == 0) {
        tstatus(t, "Can't load %s: %s", what, r->err);
        return true;
    }
    if (r->status != 200) {
        tstatus(t, "Can't load %s: HTTP %d", what, r->status);
        return true;
    }
    return false;
}

// A whole article that is too big (cut at FETCH_MAX) or that did not fit in memory is loaded
// again by sections, once. The failed body is freed first so the retry has its memory.
static void retry_by_sections(wiki_tab *t, http_fetch_result *r, const char *why)
{
    fprintf(stderr, "wiki: \"%s\" (%zu bytes): %s; loading by sections\n", t->want.title, r->len, why);
    free(r->body);
    r->body = NULL;
    wiki_entry e = t->want;
    app.sections_once = true;
    load(t, &e, t->nav);
    app.sections_once = false;
    if (t->loading)
        tstatus(t, "\"%s\" is too big to open whole: loading it section by section", e.title);
}

static void got_article(wiki_tab *t, http_fetch_result *r)
{
    t->loading = false;
    t->tm.cached = false;
    t->tm.fetch = now_ms() - t->t_start;
    if (fetch_failed(t, r, t->want.title))
        return;
    if (r->truncated) {
        retry_by_sections(t, r, "over 4 MB");
        return;
    }
    long long t0 = now_ms();
    wiki_article art;
    char err[WIKI_ERR_MAX];
    int rc = wiki_read_parse(r->body != NULL ? r->body : "", r->len, &art, err, sizeof err);
    if (rc == -3) {
        retry_by_sections(t, r, err);
        return;
    }
    if (rc == -2 && strcmp(err, "missingtitle") == 0) {
        wiki_entry e = t->want;   // no such article: the results page for the same text
        e.search = true;
        e.anchor[0] = '\0';
        load(t, &e, t->nav);
        return;
    }
    if (rc != 0) {
        tstatus(t, "Can't read %s: %s", t->want.title, err);
        return;
    }
    t->tm.json = now_ms() - t0;
    t0 = now_ms();
    size_t clen = 0;
    char *clean = wiki_clean(art.html, art.html_len, t->want.lang, &clen);
    if (clean == NULL) {   // out of memory: the raw HTML is better than nothing
        clean = art.html;
        clen = art.html_len;
        art.html = NULL;
    }
    t->tm.clean = now_ms() - t0;
    t->tm.raw = art.html_len;
    t->tm.cleaned = clen;
    const wiki_langlink *ol = wiki_article_lang(&art, other_lang(t->want.lang));
    wiki_cached *c = wiki_cache_put(&app.cache, t->want.lang, art.title, art.display[0] != '\0' ? art.display : art.title,
                                    ol != NULL ? ol->title : "", clean, clen);
    if (c == NULL)
        tstatus(t, "Can't keep %s: out of memory", art.title);
    else
        show_page(t, c->title, false, c->display, c->other, c->html, c->len);
    wiki_article_free(&art);
}

// ---- Section by section (17.15f) ----------------------------------------------------------------

// Fetch part i of the article t is bound to (sec_lang, sec_title). False when it cannot start.
static bool sec_fetch(wiki_tab *t, const wiki_sections *ws, int i)
{
    char url[WIKI_URL_MAX];
    if (wiki_url_section(url, sizeof url, t->sec_lang, t->sec_title, ws->part[i].index) != 0
        || http_fetch_add(app.fetch, url, MAKE_TAG(TAG_SECTION, t->id, t->seq)) != 0) {
        tstatus(t, "Can't start the fetch: %s", strerror(errno));
        return false;
    }
    t->sec_busy = i + 1;
    t->t_start = now_ms();
    if (i > 0)
        tstatus(t, "Loading section %s...", ws->part[i].heading);
    return true;
}

// The first part that is not loaded and whose heading is at or below the top of the view and
// within one view height under its bottom: -1 when none. A part above the reader's position is
// left alone (it would push the page down); it has its link. The place of a heading is found by
// scrolling to it and back: the view has no call for it, and nothing is painted in between.
static int sec_near(wiki_tab *t, const wiki_sections *ws)
{
    int saved = ui_view_scroll(app.view), vh;
    ui_widget_rect(app.view, NULL, NULL, NULL, &vh);
    int found = -1;
    for (int i = 1; i < ws->nparts && found < 0; i++) {
        if (ws->part[i].html != NULL || ws->part[i].failed)
            continue;
        ui_view_scroll_to_anchor(app.view, ws->part[i].anchor);
        int y = ui_view_scroll(app.view);
        if (y >= saved && y < saved + 2 * vh)
            found = i;
    }
    ui_view_set_scroll(app.view, saved);
    (void)t;
    return found;
}

// Start the next part to load for t, one at a time: the one asked for, else (for the shown tab)
// one near the reader.
static void sec_pump(wiki_tab *t)
{
    if (t->sec_busy || t->loading)
        return;
    wiki_sections *ws = tab_secs(t);
    if (ws == NULL)
        return;
    int part = -1;
    if (t->sec_want > 0) {
        part = t->sec_want - 1;
        t->sec_want = 0;
        if (part >= ws->nparts || wiki_sections_loaded(ws, part))
            part = -1;
    }
    if (part < 0 && t == app.tab && !app.load.on)   // the view holds the old page until UI_LOADED
        part = sec_near(t, ws);
    if (part >= 0)
        sec_fetch(t, ws, part);
}

static void sec_request(wiki_tab *t, int part)
{
    t->sec_want = part + 1;
    sec_pump(t);
}

// Every SECTION_MS: the shown article may need a part the reader is coming to.
static void sec_tick(int id, void *user)
{
    (void)id;
    (void)user;
    wiki_tab *t = app.tab;
    if (t == NULL || t->sec_busy || t->loading || app.load.on)
        return;
    int y = ui_view_scroll(app.view);
    if (y == app.last_scroll)
        return;   // nothing moved since the last look
    app.last_scroll = y;
    sec_pump(t);
}

static void got_outline(wiki_tab *t, http_fetch_result *r)
{
    t->tm.cached = false;
    if (fetch_failed(t, r, t->want.title)) {
        t->loading = false;
        return;
    }
    long long t0 = now_ms();
    wiki_article art;
    char err[WIKI_ERR_MAX];
    int rc = wiki_read_outline(r->body != NULL ? r->body : "", r->len, &art, err, sizeof err);
    if (rc == -2 && strcmp(err, "missingtitle") == 0) {
        wiki_entry e = t->want;   // no such article: the results page for the same text
        e.search = true;
        e.anchor[0] = '\0';
        load(t, &e, t->nav);
        return;
    }
    if (rc != 0) {
        t->loading = false;
        tstatus(t, "Can't read %s: %s", t->want.title, err);
        return;
    }
    t->tm.json = now_ms() - t0;
    t->tm.clean = 0;
    wiki_sections *ws = wiki_sections_new(art.sections, art.nsections, t->want.lang);
    const wiki_langlink *ol = wiki_article_lang(&art, other_lang(t->want.lang));
    wiki_cached *c = wiki_cache_put_sections(&app.cache, t->want.lang, art.title,
                                             art.display[0] != '\0' ? art.display : art.title,
                                             ol != NULL ? ol->title : "", ws);
    if (c == NULL) {
        t->loading = false;
        tstatus(t, "Can't keep %s: out of memory", art.title);
        wiki_article_free(&art);
        return;
    }
    snprintf(t->sec_lang, sizeof t->sec_lang, "%s", t->want.lang);
    snprintf(t->sec_title, sizeof t->sec_title, "%s", art.title);
    wiki_article_free(&art);
    if (!sec_fetch(t, ws, 0)) {   // the lead
        t->loading = false;
        wiki_cache_remove(&app.cache, t->sec_lang, t->sec_title);
    }
}

// A part arrived. The first one (t is still loading) is the lead: the article opens with it.
// Later ones grow the page in place: the view's scroll stays where it was.
static void got_section(wiki_tab *t, http_fetch_result *r)
{
    int part = t->sec_busy - 1;
    bool lead = t->loading;
    t->sec_busy = 0;
    wiki_cached *c = wiki_cache_get(&app.cache, t->sec_lang, t->sec_title);
    wiki_sections *ws = c != NULL ? c->secs : NULL;
    if (ws == NULL || part < 0 || part >= ws->nparts) {   // the cache gave the article back
        t->loading = false;
        tstatus(t, "Can't keep %s: out of memory", t->sec_title);
        return;
    }
    char what[WIKI_TITLE_MAX];
    snprintf(what, sizeof what, "%s", part > 0 ? ws->part[part].heading : t->sec_title);
    wiki_article art;
    char err[WIKI_ERR_MAX];
    long long t0 = now_ms();
    bool ok = !fetch_failed(t, r, what);   // says why on the status line
    if (ok && wiki_read_parse(r->body != NULL ? r->body : "", r->len, &art, err, sizeof err) != 0) {
        tstatus(t, "Can't read %s: %s", what, err);
        ok = false;
    }
    if (!ok) {
        if (lead) {   // an article with no lead is no article
            t->loading = false;
            wiki_cache_remove(&app.cache, t->sec_lang, t->sec_title);
        } else {
            ws->part[part].failed = true;   // scrolling does not retry; its link does
        }
        return;
    }
    t->tm.json += now_ms() - t0;
    t0 = now_ms();
    size_t clen = 0;
    char *clean = wiki_clean(art.html, art.html_len, t->sec_lang, &clen);
    if (clean == NULL) {   // out of memory: the raw HTML is better than nothing
        clean = art.html;
        clen = art.html_len;
        art.html = NULL;
    }
    t->tm.clean += now_ms() - t0;
    t->tm.raw = art.html_len;
    t->tm.cleaned = clen;
    size_t raw = art.html_len;
    wiki_article_free(&art);
    if (part > 0)
        fprintf(stderr, "wiki: %s section %d \"%s\" fetch %lld ms (%zu KB -> %zu KB)\n", t->sec_title, part, what,
                now_ms() - t->t_start, raw / 1024, clen / 1024);
    wiki_sections_set(ws, part, clean, clen);
    wiki_cache_grown(c);
    app.last_scroll = -1;
    if (lead) {
        t->loading = false;
        t->tm.fetch = now_ms() - t->t_start;
        show_cached(t, c);
    } else if (t == app.tab) {
        size_t len;
        char *page = wiki_sections_html(ws, &len);
        if (page != NULL) {
            int old = ui_view_scroll(app.view);
            if (set_html(t, page, len) == 0) {   // on_loaded keeps the scroll, or goes to sec_anchor
                app.load.part = part;
                app.load.scroll = old;
                snprintf(app.load.what, sizeof app.load.what, "%s", what);
            } else {
                tstatus(t, "Can't show %s: %s", what, strerror(errno));
            }
            free(page);
        }
        int first;
        int missing = wiki_sections_missing(ws, &first);
        tstatus(t, "%s: %s loaded%s", t->title, what, missing > 0 ? "" : " (all sections)");
    }
    sec_pump(t);
}

static void got_search(wiki_tab *t, http_fetch_result *r)
{
    t->loading = false;
    if (fetch_failed(t, r, t->want.title))
        return;
    char err[WIKI_ERR_MAX], *html;
    size_t len;
    int hits;
    if (wiki_read_search(r->body != NULL ? r->body : "", r->len, t->want.title, &html, &len, &hits, err,
                         sizeof err) != 0) {
        tstatus(t, "Can't search for %s: %s", t->want.title, err);
        return;
    }
    char display[WIKI_TITLE_MAX + 16];
    snprintf(display, sizeof display, "Search: %s", t->want.title);
    show_page(t, t->want.title, true, display, "", html, len);
    free(html);
    if (hits == 0)
        tstatus(t, "No results for %s", t->want.title);
    else
        tstatus(t, "%d result%s for %s", hits, hits == 1 ? "" : "s", t->want.title);
}

static void got_random(wiki_tab *t, http_fetch_result *r)
{
    t->loading = false;
    if (fetch_failed(t, r, "a random article"))
        return;
    char title[WIKI_TITLE_MAX], err[WIKI_ERR_MAX];
    if (wiki_read_random(r->body != NULL ? r->body : "", r->len, title, sizeof title, err, sizeof err) != 0) {
        tstatus(t, "Can't choose an article: %s", err);
        return;
    }
    open_in(t, title, NULL);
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
        unsigned kind = (unsigned)r.tag & 15, id = ((unsigned)r.tag >> 4) & 255, seq = (unsigned)r.tag >> 12;
        if (kind == TAG_SUGGEST) {
            if (seq == (app.suggest_seq & SEQ_MASK))
                got_suggest(&r);
        } else {
            wiki_tab *t = wiki_tabs_find(&app.tabs, (int)id);   // NULL: the tab was closed
            if (t != NULL && kind == TAG_SECTION) {   // the lead comes while the tab is still loading
                if (t->sec_busy && seq == (t->seq & SEQ_MASK))
                    got_section(t, &r);
            } else if (t != NULL && t->loading && seq == (t->seq & SEQ_MASK)) {
                if (kind == TAG_ARTICLE)
                    got_article(t, &r);
                else if (kind == TAG_SEARCH)
                    got_search(t, &r);
                else if (kind == TAG_RANDOM)
                    got_random(t, &r);
                else if (kind == TAG_OUTLINE)
                    got_outline(t, &r);
            }
        }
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
    if (wiki_url_suggest(url, sizeof url, app.tab->lang, text) != 0)
        return;
    app.suggest_seq++;
    http_fetch_add(app.fetch, url, MAKE_TAG(TAG_SUGGEST, 0, app.suggest_seq));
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
    if (row < 0)
        return;
    if (app.outline_rows) {
        wiki_sections *ws = tab_secs(app.tab);
        int i = (int)ui_list_data(app.list, row);
        if (ws != NULL && i < ws->noutline)
            go_anchor(app.tab, ws->outline[i].anchor);
    } else if (ui_view_heading(app.view, (int)ui_list_data(app.list, row), NULL, NULL, &anchor) == 0) {
        ui_view_scroll_to_anchor(app.view, anchor);
    }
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

// The page set_html asked for is in the view (or could not be laid out): finish what show_page
// or a section's arrival left in app.load.
static void on_loaded(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    int err = *(int *)arg;
    if (!app.load.on)
        return;
    app.load.on = false;
    wiki_tab *t = wiki_tabs_find(&app.tabs, app.load.tab_id);
    if (t == NULL || t != app.tab)
        return;   // not expected: showing another tab asks the view for another page
    if (err != 0) {
        // Out of memory while laying out: the cache gives back its oldest articles and the tab
        // is shown again (from what is left of the cache, or the network).
        if (err == ENOMEM && wiki_cache_shrink(&app.cache)) {
            show_tab();
            return;
        }
        status("Can't show %s: %s", app.load.what, strerror(err));
        return;
    }
    long long layout_ms = now_ms() - app.load.t0;
    if (app.load.part < 0) {
        if (app.load.anchor[0] != '\0') {
            if (go_anchor(t, app.load.anchor) < 0)
                status("No section \"%s\" in %s", app.load.anchor, app.load.what);
        } else {
            ui_view_set_scroll(app.view, app.load.scroll);
        }
        fill_contents();
    } else {
        ui_view_set_scroll(app.view, app.load.scroll);
        wiki_sections *ws = tab_secs(t);
        if (ws != NULL && t->sec_anchor[0] != '\0' && wiki_sections_part_of(ws, t->sec_anchor) == app.load.part) {
            ui_view_scroll_to_anchor(app.view, t->sec_anchor);
            t->sec_anchor[0] = '\0';
        }
    }
    if (app.load.log[0] != '\0')
        fprintf(stderr, "%s layout %lld ms\n", app.load.log, layout_ms);
    app.last_scroll = -1;
    sec_pump(t);   // a part near the reader can be chosen now that the page is laid out
}

// ---- Links --------------------------------------------------------------------------------------

// The view's link check (18.11.3b): the links on_link says "Not followed" for are inactive.
static bool link_active(const char *target, void *user)
{
    (void)user;
    if (wiki_sections_link(target) >= 0)   // a "Load section" placeholder
        return true;
    char title[WIKI_TITLE_MAX], anchor[WIKI_TITLE_MAX];
    return wiki_classify_link(target, title, sizeof title, anchor, sizeof anchor) != WIKI_LINK_SKIP;
}

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_view_link *link = arg;
    const char *href = link->target;
    bool new_tab = (link->mods & UI_MOD_CTRL) != 0 || link->button == UI_BUTTON_MIDDLE;
    char title[WIKI_TITLE_MAX], anchor[WIKI_TITLE_MAX];
    int part = wiki_sections_link(href);
    if (part >= 0) {   // a "Load section" placeholder
        wiki_sections *ws = tab_secs(app.tab);
        if (ws == NULL || part >= ws->nparts) {
            status("This article's sections are gone from memory: open it again");
            return;
        }
        ws->part[part].failed = false;
        sec_request(app.tab, part);
        if (app.tab->sec_busy == part + 1 && part > 0)
            status("Loading section %s...", ws->part[part].heading);
        return;
    }
    switch (wiki_classify_link(href, title, sizeof title, anchor, sizeof anchor)) {
    case WIKI_LINK_ANCHOR:
        if (go_anchor(app.tab, anchor) < 0)
            status("No section \"%s\"", anchor);
        break;
    case WIKI_LINK_ARTICLE:
        if (new_tab)
            open_in_new_tab(title, anchor);
        else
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
            snprintf(url, sizeof url, "https://%s.wikipedia.org%s", app.tab->lang, href);
        else if (href[0] == '.' && href[1] == '/')   // a file page, relative to /wiki/
            snprintf(url, sizeof url, "https://%s.wikipedia.org/wiki/%s", app.tab->lang, href + 2);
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
    if (ui_view_find(app.view, r->what, r->flags) == 1)
        return;
    wiki_sections *ws = tab_secs(app.tab);
    int missing = ws != NULL ? wiki_sections_missing(ws, NULL) : 0;
    if (missing > 0)
        status("Not found: %s (find: %d section%s not loaded)", r->what, missing, missing == 1 ? "" : "s");
    else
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
    return app.tab->title[0] != '\0' && wiki_hist_cur(&app.tab->hist) != NULL
           && wiki_url_page(url, size, app.tab->lang, wiki_hist_cur(&app.tab->hist)->title) == 0;
}

static void show_contents_pane(bool on)
{
    app.show_list = on;
    ui_split_show(app.split, 0, on);
    send_menu();
}

// The list's selected row in a new tab: a suggestion opens its article, a contents entry the
// same article at that section.
static void open_selection_in_new_tab(void)
{
    int row = ui_list_selected(app.list);
    if (row < 0) {
        status("Select a suggestion or a contents entry first");
        return;
    }
    if (app.mode == LIST_SUGGEST) {
        open_in_new_tab(ui_list_text(app.list, row), NULL);
        return;
    }
    const char *anchor;
    wiki_entry *e = wiki_hist_cur(&app.tab->hist);
    wiki_sections *ws = app.outline_rows ? tab_secs(app.tab) : NULL;
    int i = (int)ui_list_data(app.list, row);
    if (e != NULL && !e->search && ws != NULL && i < ws->noutline)
        open_in_new_tab(e->title, ws->outline[i].anchor);
    else if (e != NULL && !e->search && !app.outline_rows
             && ui_view_heading(app.view, i, NULL, NULL, &anchor) == 0)
        open_in_new_tab(e->title, anchor);
    else
        status("Nothing to open from this list");
}

// View > Images: for this session (Options saves it). Turning it on shows the page again so its
// pictures are asked for.
static void toggle_images(void)
{
    app.opts.images = !app.opts.images;
    send_menu();
    if (!app.opts.images || app.tab->kind == K_NONE || app.tab->loading)
        return;
    wiki_entry *e = wiki_hist_cur(&app.tab->hist);
    if (e != NULL)
        e->scroll = ui_view_scroll(app.view);
    show_tab();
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
    case M_IMAGES: toggle_images(); break;
    case M_RANDOM: random_article(); break;
    case M_NEWTAB: new_tab(); break;
    case M_CLOSETAB: close_tab(app.tabs.cur); break;
    case M_NEXTTAB: switch_to(wiki_tabs_step(&app.tabs, 1)); break;
    case M_PREVTAB: switch_to(wiki_tabs_step(&app.tabs, -1)); break;
    case M_SELTAB: open_selection_in_new_tab(); break;
    case M_LANG_EN: set_language("en"); break;
    case M_LANG_PT: set_language("pt"); break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "wiki", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.view, &t);
        break;
    }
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
        set_language(other_lang(app.tab->lang));
    else
        go(w == app.b_back ? -1 : 1);
}

static void on_tabs(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    if (event == UI_TAB_CLOSE)
        close_tab(*(int *)arg);
    else
        switch_to(ui_tabs_selected(app.tabbar));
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
            if (app.tab->loading) {
                stop_loading(app.tab);
                status("Stopped");
            } else if (app.tab->sec_busy) {   // a part on its way: not asked for again by scrolling
                wiki_sections *ws = tab_secs(app.tab);
                if (ws != NULL && app.tab->sec_busy <= ws->nparts)
                    ws->part[app.tab->sec_busy - 1].failed = true;
                app.tab->sec_busy = app.tab->sec_want = 0;
                app.tab->seq++;
                if (!others_loading(app.tab))
                    http_fetch_clear(app.fetch);
                status("Stopped");
            } else if (app.mode == LIST_SUGGEST) {
                fill_contents();
                status("%s", app.tab->title);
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
    app.win_w = w;
    app.win_h = h;
    ui_widget_move(app.root, 0, 0, w, h);
    ui_widget_move(app.b_back, 4, 3, 56, 24);
    ui_widget_move(app.b_fwd, 64, 3, 72, 24);
    int right = w - 4 - 84;
    ui_widget_move(app.b_lang, right, 3, 84, 24);
    right -= 64;
    ui_widget_move(app.b_random, right, 3, 60, 24);
    ui_widget_move(app.search, 140, 4, right - 144 > 40 ? right - 144 : 40, 22);
    int strip = app.tabs.n > 1 ? ui_tabs_height(0) : 0;
    ui_widget_move(app.tabbar, 0, TB_H, w, strip > 0 ? strip : 1);
    int sh = h - TB_H - strip - app.status_h;
    ui_widget_move(app.split, 0, TB_H + strip, w, sh > 40 ? sh : 40);   // UI_SPLIT_LAYOUT follows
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
    app.tabbar = ui_tabs_new(app.root, 0, TB_H, w);
    app.split = ui_split_new(app.root, 0, TB_H, w, 100, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.root, 0, 0, 1, 1, "");
    if (app.b_back == NULL || app.b_fwd == NULL || app.b_random == NULL || app.b_lang == NULL || app.search == NULL || app.tabbar == NULL || app.split == NULL || app.status == NULL)
        return false;
    app.list = ui_list_new(ui_split_pane(app.split, 0), 0, 0, LIST_W, 100, 0);
    app.view = ui_view_new(ui_split_pane(app.split, 1), 0, 0, 100, 100, 0);
    if (app.list == NULL || app.view == NULL)
        return false;
    ui_text_theme theme;
    ui_theme_for("wiki", "light", &theme);
    ui_view_set_theme(app.view, &theme);
    ui_view_set_link_check(app.view, link_active, NULL);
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
    ui_on(app.view, UI_LOADED, on_loaded, NULL);
    ui_on(app.view, UI_IMAGE, on_image, NULL);
    ui_on(app.view, UI_IMAGE_DONE, on_image_done, NULL);
    ui_on(app.tabbar, UI_CHANGED, on_tabs, NULL);
    ui_on(app.tabbar, UI_TAB_CLOSE, on_tabs, NULL);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_timer(1000, true, reap, NULL);
    ui_timer(SECTION_MS, true, sec_tick, NULL);
    ui_widget_show(app.tabbar, false);
    layout(w, h);
    layout_panes();
    return true;
}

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
    app.last_scroll = -1;
    wiki_options_load(&app.opts);
    snprintf(app.last_lang, sizeof app.last_lang, "%s", app.opts.lang);
    wiki_tabs_init(&app.tabs);
    wiki_cache_init(&app.cache);
    app.img_cache = wiki_imgcache_new(WIKI_IMGCACHE_BYTES);
    app.pool = http_pool_new(4, 60);
    app.fetch = http_fetcher_new(app.pool, 2, FETCH_MAX, WIKI_USER_AGENT, &app.msg_fd);
    app.imgs = app.pool != NULL ? http_fetcher_new(app.pool, 2, IMG_FETCH_MAX, WIKI_USER_AGENT, &app.img_fd) : NULL;
    if (app.fetch == NULL || app.imgs == NULL || app.img_cache == NULL) {
        fprintf(stderr, "wiki: can't start the fetcher: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "wiki: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    app.tab = add_tab(0, app.last_lang);
    if (app.tab == NULL) {
        fprintf(stderr, "wiki: can't make a tab: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_watch_fd(app.msg_fd, POLLIN, on_fetch, NULL);
    ui_watch_fd(app.img_fd, POLLIN, on_images, NULL);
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
    http_fetcher_free(app.imgs);
    wiki_imgcache_free(app.img_cache);
    http_pool_free(app.pool);
    wiki_cache_free(&app.cache);
    wiki_tabs_free(&app.tabs);
    ui_exit();
    return 0;
}
