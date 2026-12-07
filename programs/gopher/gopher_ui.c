// gopher: the browse loop: fetching, history, saving, telnet items, keys.
#include "gopher_ui.h"

#include <errno.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "gopher_hist.h"
#include "gopher_net.h"
#include "gopher_term.h"
#include "gopher_view.h"

extern char **environ;

#define HELP "Up/Down move  Enter open  Bksp back  g go  / find  q quit"

static gopher_view_t cur;
static gopher_hist_t hist;
static char status[300];       // shown once, in place of the help
static char needle[100];

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(status, sizeof status, fmt, ap);
    va_end(ap);
}

static void draw(void)
{
    char title[GOPHER_URL_MAX];
    gopher_url_format(&cur.url, title, sizeof title);
    term_title(title);
    view_draw(&cur);
    term_status(status[0] ? status : HELP);
}

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// --- fetching

typedef struct {
    const char *verb;
    const char *host;
    long long last_ms;
} progress_t;

static void show_progress(void *ctx, size_t total)
{
    progress_t *p = ctx;
    long long now = now_ms();
    if (now - p->last_ms < 200)
        return;
    p->last_ms = now;
    char line[300];
    snprintf(line, sizeof line, "%s %s: %zu bytes (any key cancels)", p->verb, p->host, total);
    term_status(line);
}

static void start_progress(progress_t *p, const char *verb, const char *host)
{
    *p = (progress_t){ verb, host, 0 };
    char line[300];
    snprintf(line, sizeof line, "%s %s... (any key cancels)", verb, host);
    term_status(line);
}

static gopher_parse_t kind_of(char type)
{
    gopher_action_t a = gopher_type_action(type);
    return a == GOPHER_ACT_MENU || a == GOPHER_ACT_SEARCH ? GOPHER_PARSE_MENU : GOPHER_PARSE_TEXT;
}

// Fetch u and parse it. 0 and *out, or 1 (cancelled) or -1 (failed): status says.
static int load(const gopher_url_t *u, gopher_page_t **out)
{
    progress_t prog;
    start_progress(&prog, "Fetching", u->host);
    gopher_mem_t mem = { .progress = show_progress, .progress_ctx = &prog };
    char err[200];
    int r = gopher_fetch(u, 0, gopher_mem_sink, &mem, err, sizeof err);
    if (r == 0) {
        *out = gopher_page_parse(kind_of(u->type), mem.p, mem.len, mem.truncated);
        if (*out == NULL)
            r = -1, snprintf(err, sizeof err, "out of memory");
        else if (mem.truncated)
            say("truncated at 1 MB");
    }
    free(mem.p);
    if (r == 1)
        say("Cancelled");
    else if (r < 0)
        say("%s", err);
    return r;
}

static void set_view(const gopher_url_t *u, gopher_page_t *page)
{
    gopher_page_free(cur.page);
    cur.url = *u;
    cur.page = page;
    cur.kind = kind_of(u->type);
    cur.valid = 1;
    view_home(&cur);
}

// --- saving a binary

typedef struct {
    FILE *f;
    size_t total;
    progress_t prog;
} save_t;

static int save_sink(void *ctx, const char *data, size_t n)
{
    save_t *s = ctx;
    if (fwrite(data, 1, n, s->f) != n)
        return -1;
    s->total += n;
    show_progress(&s->prog, s->total);
    return 0;
}

static void download(const gopher_url_t *u)
{
    const char *slash = strrchr(u->selector, '/');
    const char *base = slash ? slash + 1 : u->selector;
    char name[256];
    snprintf(name, sizeof name, "%.255s", base[0] ? base : "gopher.out");
    if (!term_prompt("Save as: ", name, sizeof name) || name[0] == '\0') {
        say("Cancelled");
        return;
    }
    FILE *probe = fopen(name, "rb");
    if (probe != NULL) {
        fclose(probe);
        char ask[300];
        snprintf(ask, sizeof ask, "Overwrite %s?", name);
        if (!term_confirm(ask)) {
            say("Cancelled");
            return;
        }
    }
    save_t s = { .f = fopen(name, "wb") };
    if (s.f == NULL) {
        say("%s: %s", name, strerror(errno));
        return;
    }
    start_progress(&s.prog, "Downloading", u->host);
    char err[200];
    int r = gopher_fetch(u, 0, save_sink, &s, err, sizeof err);
    if (fclose(s.f) != 0 && r == 0) {
        r = -1;
        snprintf(err, sizeof err, "%.100s: %s", name, strerror(errno));
    }
    if (r == 0) {
        say("Saved %s (%zu bytes)", name, s.total);
    } else {
        remove(name);
        say("%s", r == 1 ? "Cancelled" : err);
    }
}

// --- going to pages

// Open u. With keep_history the page left is pushed (a new page); without, the
// view is replaced (a reload).
static void open_url(const gopher_url_t *target, int keep_history)
{
    gopher_url_t u = *target;
    switch (gopher_type_action(u.type)) {
    case GOPHER_ACT_BINARY:
        download(&u);
        return;
    case GOPHER_ACT_SEARCH:
        if (!u.has_query) {
            if (!term_prompt("Search: ", u.query, sizeof u.query)) {
                say("Cancelled");
                return;
            }
            u.has_query = 1;
        }
        break;
    case GOPHER_ACT_MENU:
    case GOPHER_ACT_TEXT:
    case GOPHER_ACT_NONE:
        break;
    default:
        say("Cannot open items of type '%c' here", u.type);
        return;
    }
    gopher_page_t *page;
    if (load(&u, &page) != 0)
        return;
    if (kind_of(u.type) == GOPHER_PARSE_MENU && page->n > 0 && page->lines[0].type == '3') {
        int any = 0;
        for (int i = 0; i < page->n; i++)
            any |= gopher_selectable(page, i);
        if (!any) {   // the server's way of saying no
            say("%s", gopher_text(page, 0));
            gopher_page_free(page);
            return;
        }
    }
    if (keep_history && cur.valid) {
        gopher_hist_push(&hist, &cur.url, cur.sel, cur.pos, cur.page);
        cur.page = NULL;
    }
    int sel = cur.sel;
    gopher_pos_t pos = cur.pos;
    set_view(&u, page);
    if (!keep_history) {   // a reload keeps the place
        cur.sel = cur.kind == GOPHER_PARSE_MENU && sel < page->n ? sel : cur.sel;
        cur.pos = pos;
    }
}

static void go_back(void)
{
    gopher_entry_t e;
    if (gopher_hist_pop(&hist, &e) != 0) {
        say("No page to go back to");
        return;
    }
    if (e.page == NULL && load(&e.url, &e.page) != 0) {
        gopher_hist_push(&hist, &e.url, e.sel, e.pos, NULL);
        return;
    }
    set_view(&e.url, e.page);
    cur.sel = e.sel;
    cur.pos = e.pos;
}

static void run_telnet(const gopher_url_t *u, const char *login)
{
    char ask[300];
    if (login[0] != '\0')
        snprintf(ask, sizeof ask, "Telnet to %.100s:%d (login: %.60s)?", u->host, u->port, login);
    else
        snprintf(ask, sizeof ask, "Telnet to %.100s:%d?", u->host, u->port);
    if (!term_confirm(ask))
        return;
    char port[8];
    snprintf(port, sizeof port, "%d", u->port);
    char *argv[] = { "telnet", (char *)u->host, port, NULL };
    term_close();
    pid_t pid;
    int err = posix_spawnp(&pid, "telnet", NULL, NULL, argv, environ);
    int wstatus;
    if (err == 0)
        waitpid(pid, &wstatus, 0);
    term_open();
    if (err != 0)
        say("telnet: %s", strerror(err));
}

static void open_selected(void)
{
    if (cur.kind != GOPHER_PARSE_MENU || cur.sel < 0)
        return;
    gopher_url_t u;
    gopher_line_url(cur.page, cur.sel, &u);
    switch (gopher_type_action(u.type)) {
    case GOPHER_ACT_WWW:
        say("%s", strncmp(u.selector, "URL:", 4) == 0 ? u.selector + 4 : u.selector);
        break;
    case GOPHER_ACT_TELNET:
        run_telnet(&u, u.selector);
        break;
    case GOPHER_ACT_CSO:
        say("CSO phone book servers are not supported");
        break;
    default:
        open_url(&u, 1);
    }
}

static void do_find(int again)
{
    if (!again || needle[0] == '\0') {
        char text[sizeof needle] = "";
        if (!term_prompt("Find: ", text, sizeof text) || text[0] == '\0')
            return;
        snprintf(needle, sizeof needle, "%s", text);
    }
    if (!view_find(&cur, needle))
        say("Not found: %s", needle);
}

static void go_to_url(void)
{
    char text[GOPHER_URL_MAX] = "gopher://";
    if (!term_prompt("URL: ", text, sizeof text))
        return;
    gopher_url_t u;
    const char *err;
    if (gopher_url_parse(text, &u, &err) != 0)
        say("URL: %s", err);
    else
        open_url(&u, 1);
}

int gopher_browse(const gopher_url_t *start)
{
    if (term_open() != 0) {
        fprintf(stderr, "gopher: not a terminal (use -p to print one item)\n");
        return 1;
    }
    gopher_hist_init(&hist, GOPHER_HIST_MEM);
    cur.url = *start;
    cur.kind = kind_of(start->type);
    cur.page = gopher_page_parse(GOPHER_PARSE_MENU, "", 0, 0);
    if (cur.page == NULL) {
        term_close();
        fprintf(stderr, "gopher: out of memory\n");
        return 1;
    }
    view_home(&cur);
    draw();
    open_url(start, 1);

    // No SIGWINCH: the size is looked at whenever a second goes by.
    int rows, cols, last_rows, last_cols;
    term_size(&last_rows, &last_cols);
    int dirty = 1;
    for (;;) {
        if (dirty)
            draw();
        dirty = 1;
        int k = term_key(1000);
        term_size(&rows, &cols);
        if (k == KEY_TIMEOUT) {
            dirty = rows != last_rows || cols != last_cols;
            if (dirty)
                last_rows = rows, last_cols = cols, fputs("\033[2J", stdout);
            continue;
        }
        status[0] = '\0';
        switch (k) {
        case KEY_UP: case 'k': view_move(&cur, -1); break;
        case KEY_DOWN: case 'j': view_move(&cur, 1); break;
        case KEY_PGUP: case 'b': view_page(&cur, -1); break;
        case KEY_PGDN: case ' ': view_page(&cur, 1); break;
        case KEY_HOME: case '<': view_edge(&cur, 0); break;
        case KEY_END: case '>': view_edge(&cur, 1); break;
        case KEY_ENTER: case KEY_RIGHT: case 'l': open_selected(); break;
        case KEY_BACKSPACE: case KEY_LEFT: case 'h': go_back(); break;
        case 'g': go_to_url(); break;
        case 'r': open_url(&cur.url, 0); break;
        case 'i':
            if (cur.kind == GOPHER_PARSE_MENU && cur.sel >= 0) {
                gopher_url_t u;
                char text[GOPHER_URL_MAX];
                gopher_line_url(cur.page, cur.sel, &u);
                gopher_url_format(&u, text, sizeof text);
                say("%s", text);
            }
            break;
        case '/': do_find(0); break;
        case 'n': do_find(1); break;
        case 'q': case KEY_CTRL_C: case KEY_CTRL_D: case KEY_EOF:
            term_close();
            return 0;
        }
    }
}
