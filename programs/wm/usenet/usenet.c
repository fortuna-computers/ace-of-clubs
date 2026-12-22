// usenet: the Usenet newsreader (task 17.20c): window, Options and Subscribe dialogs, the
// groups with unread counts, the thread tree of a group and the article in a ui_view.
// Posting (New post, Follow-up) is usenet_compose.c.
//
//   usenet
//
// Settings: the [usenet] keys, ~/.usenet-password and ~/.usenet-signature (usenet_conf.h); what is
// read, in ~/.newsrc (newsrc.h). The network runs on one thread (usenet_net.c) that answers
// through a pipe. Plan and decisions: .claude/modules/apps/usenet.md.
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "article.h"
#include "mail_conf.h"
#include "mime.h"
#include "newsrc.h"
#include "post.h"
#include "threads.h"
#include "ui_view.h"
#include "usenet_compose.h"
#include "usenet_conf.h"
#include "usenet_net.h"
#include "usenet_options.h"
#include "usenet_sub.h"

#define WIN_W 640
#define WIN_H 420
#define GROUPS_W 170
#define TREE_H 160
#define MAX_DEPTH 16
#define HID_F5 0x3E
#define MORE_NODE 0                     // the tree data of the "Load older" row; articles are index + 1

enum { M_OPTIONS = 1, M_SUBSCRIBE, M_QUIT, M_GROUP_READ, M_REFRESH, M_UNREAD, M_NEW, M_FOLLOWUP, M_THEME };

typedef struct {
    char name[160];
    long low, high;
    bool known;                         // a GROUP answered: low and high are the server's
} gstat_t;

static struct {
    ui_window *win;
    ui_widget *split, *rsplit, *groups, *tree, *view, *status;
    int status_h;
    usenet_conf_t conf;
    char pass[USENET_PASS_MAX];
    char newsrc_path[200];
    char groups_path[200];              // the saved group list (grouplist.h)
    newsrc_t nr;
    bool dirty;                         // the read marks changed since the last save
    gstat_t stat[NET_GROUP_MAX];
    size_t nstat;
    char cur[160];                      // the open group, "" none
    long cur_low, cur_high;             // its range on the server
    net_over_t **ov;                    // its articles loaded so far
    size_t nov;
    ui_tree_node **nodes;               // the tree node of each article
    bool more_left;                     // older articles may exist
    bool loading;                       // a GROUP job is out
    bool older;                         // ... and it is for "Load older"
    unsigned ggen, agen;                // counts the groups opened and the articles asked for
    long shown;                         // the article in the view (0: none)
    char *raw;                          // its text as the server sent it (a follow-up quotes it) ...
    size_t raw_len;                     // ... and its length
    bool can_post;                      // the connection's last word: posting is allowed
    int busy;                           // jobs out
} app;

// The status line; every line is also logged on stderr, where a test or a user without the
// screen can read it.
static void say(const char *text)
{
    ui_widget_set_text(app.status, text);
    if (text[0] != '\0')
        fprintf(stderr, "usenet: %s\n", text);
}

static bool have_server(void)
{
    return app.conf.server[0] != '\0';
}

// ---- Small helpers ---------------------------------------------------------------------------

static gstat_t *stat_of(const char *name, bool create)
{
    for (size_t i = 0; i < app.nstat; i++)
        if (strcmp(app.stat[i].name, name) == 0)
            return &app.stat[i];
    if (!create || app.nstat == NET_GROUP_MAX)
        return NULL;
    gstat_t *s = &app.stat[app.nstat++];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name);
    return s;
}

static long unread_of(const char *name)
{
    const gstat_t *s = stat_of(name, false);
    if (s == NULL || !s->known)
        return -1;
    return newsrc_unread(newsrc_find(&app.nr, name), s->low, s->high);
}

static void save_newsrc(void)
{
    if (!app.dirty)
        return;
    if (newsrc_save(&app.nr, app.newsrc_path) < 0) {
        char t[260];
        snprintf(t, sizeof t, "Can't save %s: %s.", app.newsrc_path, strerror(errno));
        say(t);
        return;
    }
    app.dirty = false;
}

// ---- Menus -----------------------------------------------------------------------------------

static void send_menu(void)
{
    bool art = app.shown != 0;
    bool grp = app.cur[0] != '\0';
    wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Usenet" },
        { 1, 0, M_OPTIONS, 0, 0, "Options..." },
        { 1, 0, M_SUBSCRIBE, 0, 0, "Subscribe..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Group" },
        { 1, grp ? 0 : WM_MENU_DISABLED, M_GROUP_READ, 0, 0, "Mark group read" },
        { 1, grp ? 0 : WM_MENU_DISABLED, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 0, 0, 0, 0, 0, "Article" },
        { 1, art ? 0 : WM_MENU_DISABLED, M_UNREAD, WM_MOD_CTRL, 'u', "Mark unread" },
        { 1, grp ? 0 : WM_MENU_DISABLED, M_NEW, WM_MOD_CTRL, 'n', "New post" },
        { 1, app.raw != NULL ? 0 : WM_MENU_DISABLED, M_FOLLOWUP, WM_MOD_CTRL, 'r', "Follow-up" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// ---- The group list --------------------------------------------------------------------------

// The row's data is the group's index among the newsrc's group lines, plus one.
static void fill_groups(void)
{
    char keep[160];
    snprintf(keep, sizeof keep, "%s", app.cur);
    ui_list_clear(app.groups);
    int select = -1;
    for (size_t i = 0;; i++) {
        const nr_group_t *g = newsrc_group_at(&app.nr, i);
        if (g == NULL)
            break;
        if (!g->subscribed)
            continue;
        long u = unread_of(g->name);
        char row[200];
        if (u > 0)
            snprintf(row, sizeof row, "%s (%ld)", g->name, u);
        else
            snprintf(row, sizeof row, "%s", g->name);
        int at = ui_list_add(app.groups, row, (intptr_t)(i + 1));
        if (strcmp(g->name, keep) == 0)
            select = at;
    }
    if (select >= 0)
        ui_list_select(app.groups, select, true);
}

static const char *selected_group(void)
{
    int sel = ui_list_selected(app.groups);
    if (sel < 0)
        return NULL;
    const nr_group_t *g = newsrc_group_at(&app.nr, (size_t)ui_list_data(app.groups, sel) - 1);
    return g != NULL ? g->name : NULL;
}

// Asks the server for the range of every subscribed group, to show the unread counts.
static void request_counts(void)
{
    if (!have_server())
        return;
    size_t cap = 1, len = 0;
    for (size_t i = 0;; i++) {
        const nr_group_t *g = newsrc_group_at(&app.nr, i);
        if (g == NULL)
            break;
        if (g->subscribed)
            cap += strlen(g->name) + 1;
    }
    char *names = malloc(cap);
    if (names == NULL)
        return;
    size_t n = 0;
    for (size_t i = 0; n < NET_GROUP_MAX; i++) {
        const nr_group_t *g = newsrc_group_at(&app.nr, i);
        if (g == NULL)
            break;
        if (g->subscribed) {
            len += (size_t)snprintf(names + len, cap - len, "%s\n", g->name);
            n++;
        }
    }
    names[len] = '\0';
    if (n == 0) {
        free(names);
        say("No groups: Usenet > Subscribe...");
        return;
    }
    net_job_t j = { .kind = NJ_COUNTS, .names = names };
    if (net_submit(&j) < 0) {
        free(names);
        return;
    }
    app.busy++;
    say("Connecting...");
}

// ---- The thread tree -------------------------------------------------------------------------

static void node_text(char *out, size_t n, size_t i)
{
    const net_over_t *o = app.ov[i];
    char subject[300], from[200], date[24] = "";
    mime_decode_words(o->subject, subject, sizeof subject);
    mime_decode_words(o->from, from, sizeof from);
    int64_t t = threads_parse_date(o->date);
    if (t > 0) {
        time_t tt = (time_t)t;
        struct tm tm;
        if (localtime_r(&tt, &tm) != NULL)
            strftime(date, sizeof date, "%y-%m-%d %H:%M", &tm);
    }
    bool read = newsrc_is_read(newsrc_find(&app.nr, app.cur), o->num);
    snprintf(out, n, "%s%s  -  %s  %s", read ? "" : "* ", subject[0] != '\0' ? subject : "(no subject)", from, date);
}

static void update_node(size_t i)
{
    if (i < app.nov && app.nodes[i] != NULL) {
        char text[700];
        node_text(text, sizeof text, i);
        ui_tree_set_text(app.tree, app.nodes[i], text);
    }
}

static void clear_group(void)
{
    ui_tree_remove_children(app.tree, NULL);
    for (size_t i = 0; i < app.nov; i++)
        free(app.ov[i]);
    free(app.ov);
    free(app.nodes);
    app.ov = NULL;
    app.nodes = NULL;
    app.nov = 0;
    app.more_left = false;
}

static void rebuild_tree(void)
{
    ui_tree_remove_children(app.tree, NULL);
    free(app.nodes);
    app.nodes = NULL;
    if (app.nov == 0)
        return;
    thr_in_t *in = malloc(app.nov * sizeof *in);
    int *parent = malloc(app.nov * sizeof *parent);
    thr_row_t *rows = malloc(app.nov * sizeof *rows);
    app.nodes = calloc(app.nov, sizeof *app.nodes);
    if (in == NULL || parent == NULL || rows == NULL || app.nodes == NULL) {
        say("Out of memory.");
        goto done;
    }
    for (size_t i = 0; i < app.nov; i++) {
        in[i].msgid = app.ov[i]->msgid;
        in[i].refs = app.ov[i]->refs;
        in[i].date = (time_t)threads_parse_date(app.ov[i]->date);
    }
    if (threads_build(in, app.nov, parent, rows) < 0) {
        say("Out of memory.");
        goto done;
    }
    ui_tree_node *stack[MAX_DEPTH] = { NULL };
    for (size_t k = 0; k < app.nov; k++) {
        int depth = rows[k].depth < MAX_DEPTH ? rows[k].depth : MAX_DEPTH - 1;
        ui_tree_node *up = depth > 0 ? stack[depth - 1] : NULL;
        char text[700];
        node_text(text, sizeof text, (size_t)rows[k].idx);
        ui_tree_node *node = ui_tree_add(app.tree, up, text, (intptr_t)rows[k].idx + 1);
        app.nodes[rows[k].idx] = node;
        stack[depth] = node;
        if (up != NULL)
            ui_tree_expand(app.tree, up, true);
    }
    if (app.more_left)
        ui_tree_add(app.tree, NULL, "- Load older articles -", MORE_NODE);
done:
    free(in);
    free(parent);
    free(rows);
}

// ---- The reading pane ------------------------------------------------------------------------

static void view_text(const char *md)
{
    ui_view_set_markdown(app.view, md, strlen(md));
}

static void clear_article(void)
{
    free(app.raw);
    app.raw = NULL;
    app.raw_len = 0;
    app.shown = 0;
    app.agen++;
    view_text("");
}

static void open_group(const char *name)
{
    save_newsrc();
    clear_group();
    clear_article();
    snprintf(app.cur, sizeof app.cur, "%s", name);
    app.ggen++;
    net_job_t j = { .kind = NJ_GROUP, .gen = app.ggen, .page = app.conf.page };
    snprintf(j.group, sizeof j.group, "%s", name);
    if (net_submit(&j) < 0) {
        say("Busy: try again in a moment.");
        app.cur[0] = '\0';
        return;
    }
    app.busy++;
    app.loading = true;
    app.older = false;
    say("Loading the group...");
    send_menu();
}

static void load_older(void)
{
    if (app.loading || !app.more_left || app.nov == 0)
        return;
    long lowest = app.ov[0]->num;
    for (size_t i = 1; i < app.nov; i++)
        if (app.ov[i]->num < lowest)
            lowest = app.ov[i]->num;
    net_job_t j = { .kind = NJ_GROUP, .gen = app.ggen, .page = app.conf.page, .before = lowest };
    snprintf(j.group, sizeof j.group, "%s", app.cur);
    if (net_submit(&j) < 0) {
        say("Busy: try again in a moment.");
        return;
    }
    app.busy++;
    app.loading = true;
    app.older = true;
    say("Loading older articles...");
}

static void show_article(size_t i)
{
    long num = app.ov[i]->num;
    if (num == app.shown)
        return;
    app.shown = num;
    app.agen++;
    net_job_t j = { .kind = NJ_ARTICLE, .gen = app.agen, .num = num };
    snprintf(j.group, sizeof j.group, "%s", app.cur);
    view_text("Loading...");
    if (net_submit(&j) < 0) {
        say("Busy: try again in a moment.");
        app.shown = 0;
        return;
    }
    free(app.raw);
    app.raw = NULL;
    app.busy++;
    send_menu();
}

static long selected_num(size_t *idx)
{
    ui_tree_node *n = ui_tree_selected(app.tree);
    intptr_t d = n != NULL ? ui_tree_data(app.tree, n) : 0;
    if (d <= 0 || (size_t)d > app.nov)
        return 0;
    *idx = (size_t)d - 1;
    return app.ov[*idx]->num;
}

// ---- Results ---------------------------------------------------------------------------------

static void on_group_result(net_result_t *r)
{
    if (r->gen != app.ggen)
        return;                                 // the user left that group
    app.loading = false;
    if (r->err != 0) {
        char t[300];
        snprintf(t, sizeof t, "%.100s: %.150s", r->group, r->msg);
        say(t);
        return;
    }
    gstat_t *s = stat_of(app.cur, true);
    if (s != NULL) {
        s->low = r->glow;
        s->high = r->ghigh;
        s->known = true;
    }
    app.cur_low = r->glow;
    app.cur_high = r->ghigh;
    nr_group_t *g = newsrc_find(&app.nr, app.cur);
    if (g != NULL && r->glow > 1 && !app.older) {
        newsrc_mark_upto(g, r->glow - 1);       // what the server dropped stays read: a short .newsrc
        app.dirty = true;
    }
    net_over_t **grown = realloc(app.ov, (app.nov + r->nov) * sizeof *grown);
    if (grown == NULL && r->nov > 0) {
        say("Out of memory.");
        return;
    }
    if (r->nov > 0) {
        app.ov = grown;
        memcpy(app.ov + app.nov, r->ov, r->nov * sizeof *r->ov);
        app.nov += r->nov;
        r->nov = 0;                             // the items are the window's now
    }
    app.more_left = r->lo > r->glow;
    rebuild_tree();
    fill_groups();
    char t[200];
    if (app.nov == 0)
        snprintf(t, sizeof t, "%s: no articles.", app.cur);
    else
        snprintf(t, sizeof t, "%s: %zu article%s loaded.", app.cur, app.nov, app.nov == 1 ? "" : "s");
    say(t);
    send_menu();
}

static void on_article_result(net_result_t *r)
{
    if (r->gen != app.agen || r->num != app.shown)
        return;
    if (r->err != 0) {
        char t[300];
        snprintf(t, sizeof t, "Article %ld: %s", r->num, r->msg);
        say(t);
        clear_article();
        send_menu();
        return;
    }
    free(app.raw);
    app.raw = malloc(r->raw_len + 1);
    if (app.raw != NULL) {
        memcpy(app.raw, r->raw, r->raw_len);
        app.raw[r->raw_len] = '\0';
        app.raw_len = r->raw_len;
    }
    char *md = article_render(r->raw, r->raw_len);
    if (md == NULL) {
        say("Out of memory.");
        return;
    }
    view_text(md);
    free(md);
    say("");
    nr_group_t *g = newsrc_find(&app.nr, r->group);
    if (g != NULL && newsrc_mark(g, r->num, true) == 0) {
        app.dirty = true;
        for (size_t i = 0; i < app.nov; i++)
            if (app.ov[i]->num == r->num)
                update_node(i);
        fill_groups();
    }
    send_menu();
}

static void on_counts_result(net_result_t *r)
{
    if (r->err != 0 && r->ncounts == 0) {
        char t[300];
        snprintf(t, sizeof t, "%s", r->msg);
        say(t);
        return;
    }
    for (size_t i = 0; i < r->ncounts; i++) {
        gstat_t *s = stat_of(r->counts[i].name, true);
        if (s != NULL && r->counts[i].ok) {
            s->low = r->counts[i].low;
            s->high = r->counts[i].high;
            s->known = true;
        }
    }
    fill_groups();
    say(r->err != 0 ? r->msg : "");
}

static void on_result(int fd, short revents, void *user)
{
    (void)fd; (void)revents; (void)user;
    net_result_t *r;
    while ((r = net_take()) != NULL) {
        if (app.busy > 0)
            app.busy--;
        if (r->err == 0 && r->kind != NJ_TEST)
            app.can_post = r->can_post;
        switch (r->kind) {
        case NJ_GROUP: on_group_result(r); break;
        case NJ_ARTICLE: on_article_result(r); break;
        case NJ_COUNTS: on_counts_result(r); break;
        case NJ_LIST: usenet_sub_list_done(r); break;
        case NJ_POST: ucompose_post_done(r); break;
        case NJ_TEST: usenet_options_test_done(r); break;
        }
        net_result_free(r);
    }
}

// ---- Actions ---------------------------------------------------------------------------------

static void set_server(void)
{
    char host[128];
    int port;
    if (mail_hostport(app.conf.server, USENET_DEFAULT_PORT, host, sizeof host, &port) < 0) {
        say("The server in the options is not a host name or host:port.");
        return;
    }
    net_set_account(host, port, app.conf.user, app.pass);
}

static void do_options(bool first_run)
{
    usenet_conf_t old = app.conf;
    char oldpass[USENET_PASS_MAX];
    snprintf(oldpass, sizeof oldpass, "%s", app.pass);
    if (!usenet_options_run(app.win, &app.conf, app.pass, sizeof app.pass, first_run)) {
        memset(oldpass, 0, sizeof oldpass);
        return;
    }
    bool moved = strcmp(old.server, app.conf.server) != 0 || strcmp(old.user, app.conf.user) != 0
                 || strcmp(oldpass, app.pass) != 0;
    memset(oldpass, 0, sizeof oldpass);
    set_server();
    if (moved) {
        save_newsrc();
        clear_group();
        clear_article();
        app.cur[0] = '\0';
        app.nstat = 0;
        fill_groups();
        request_counts();
    } else if (old.page != app.conf.page && app.cur[0] != '\0') {
        char name[160];
        snprintf(name, sizeof name, "%s", app.cur);
        open_group(name);
    }
    send_menu();
}

static void do_subscribe(void)
{
    if (!have_server()) {
        say("No server: Usenet > Options...");
        return;
    }
    char host[128], server[160];
    int port;
    if (mail_hostport(app.conf.server, USENET_DEFAULT_PORT, host, sizeof host, &port) < 0) {
        say("The server in the options is not a host name or host:port.");
        return;
    }
    snprintf(server, sizeof server, "%s:%d", host, port);
    if (usenet_sub_run(app.win, &app.nr, server, app.groups_path, app.conf.major)) {
        app.dirty = true;
        save_newsrc();
        fill_groups();
        request_counts();
    }
}

static void do_group_read(void)
{
    nr_group_t *g = newsrc_find(&app.nr, app.cur);
    if (g == NULL || app.cur[0] == '\0')
        return;
    if (newsrc_mark_upto(g, app.cur_high) < 0) {
        say("Out of memory.");
        return;
    }
    app.dirty = true;
    for (size_t i = 0; i < app.nov; i++)
        update_node(i);
    fill_groups();
    say("Group marked read.");
}

static void do_unread(void)
{
    size_t i;
    if (selected_num(&i) == 0)
        return;
    nr_group_t *g = newsrc_find(&app.nr, app.cur);
    if (g != NULL && newsrc_mark(g, app.ov[i]->num, false) == 0) {
        app.dirty = true;
        update_node(i);
        fill_groups();
    }
}

static void do_refresh(void)
{
    if (app.cur[0] != '\0') {
        char name[160];
        snprintf(name, sizeof name, "%s", app.cur);
        open_group(name);
    }
}

static void compose_busy(void)
{
    app.busy++;
}

// The text of the user's signature file ("" when there is none).
static void load_signature(char *sig, size_t n)
{
    if (usenet_signature_load(sig, n) < 0) {
        sig[0] = '\0';
        fprintf(stderr, "usenet: can't read the signature file: %s\n", strerror(errno));
    }
}

// What an article needs before it can be written: an e-mail address (the From) and a server that
// allows posting. false: the status line says what is missing.
static bool can_write(void)
{
    if (app.conf.email[0] == '\0') {
        say("No e-mail address for the From: Usenet > Options...");
        return false;
    }
    if (!app.can_post) {
        say("This server does not allow posting.");
        return false;
    }
    return true;
}

static void do_new_post(void)
{
    if (app.cur[0] == '\0' || !can_write())
        return;
    char sig[USENET_SIG_MAX];
    load_signature(sig, sizeof sig);
    char *body = post_new_text(sig);
    if (body == NULL) {
        say("Out of memory.");
        return;
    }
    ucompose_start_t s = { .groups = app.cur, .body = body };
    ucompose_open(&app.conf, &s);
    free(body);
}

static void do_followup(void)
{
    if (app.raw == NULL || !can_write())
        return;
    size_t hlen;
    article_split(app.raw, app.raw_len, &hlen);
    followup_t f;
    char why[200] = "";
    if (post_followup(app.raw, hlen, &f, why, sizeof why) < 0) {
        say(why);
        return;
    }
    char *text = article_text(app.raw, app.raw_len, NULL);
    char sig[USENET_SIG_MAX];
    load_signature(sig, sizeof sig);
    char *quote = text != NULL ? post_quote_text(sig, app.raw, hlen, text) : NULL;
    if (quote == NULL) {
        free(text);
        say("Out of memory.");
        return;
    }
    ucompose_start_t s = { .groups = f.groups, .groups_locked = true, .subject = f.subject, .body = quote,
                           .references = f.references };
    ucompose_open(&app.conf, &s);
    free(text);
    free(quote);
}

static void do_quit(void)
{
    if (!ucompose_confirm_quit())
        return;
    save_newsrc();
    ui_quit();
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_quit();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_OPTIONS: do_options(false); break;
    case M_SUBSCRIBE: do_subscribe(); break;
    case M_QUIT: do_quit(); break;
    case M_GROUP_READ: do_group_read(); break;
    case M_REFRESH: do_refresh(); break;
    case M_UNREAD: do_unread(); break;
    case M_NEW: do_new_post(); break;
    case M_FOLLOWUP: do_followup(); break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "usenet", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.view, &t);
        break;
    }
    default: break;
    }
}

static void on_groups(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    const char *name = selected_group();
    if (name != NULL && strcmp(name, app.cur) != 0) {
        char copy[160];
        snprintf(copy, sizeof copy, "%s", name);
        open_group(copy);
    }
}

static void on_tree(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_tree_node *n = ui_tree_selected(app.tree);
    intptr_t d = n != NULL ? ui_tree_data(app.tree, n) : 0;
    if (n == NULL)
        return;
    if (d == MORE_NODE) {
        load_older();
    } else if ((size_t)d <= app.nov) {
        show_article((size_t)d - 1);
    }
    send_menu();
}

// ---- Layout ----------------------------------------------------------------------------------

static void layout_panes(void)
{
    static bool busy;   // moving rsplit makes it report its own layout
    if (busy)
        return;
    busy = true;
    int w, h;
    ui_widget_rect(ui_split_pane(app.split, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.groups, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.split, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.rsplit, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.rsplit, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.tree, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.rsplit, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.view, 0, 0, w, h);
    busy = false;
}

static void layout(int w, int h)
{
    int sh = h - app.status_h;
    ui_widget_move(app.split, 0, 0, w, sh > 32 ? sh : 32);   // UI_SPLIT_LAYOUT follows
    ui_widget_move(app.status, 4, h - app.status_h + 2, w > 8 ? w - 8 : 1, app.status_h - 3);
}

static void on_split(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    layout_panes();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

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
    app.win = ui_window_new("Usenet", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.status_h = ui_font_height(app.win) + 6;
    app.split = ui_split_new(app.win, 0, 0, w, h - app.status_h, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.win, 4, h - app.status_h + 2, w - 8, app.status_h - 3, "");
    if (app.split == NULL || app.status == NULL)
        return false;
    app.groups = ui_list_new(ui_split_pane(app.split, 0), 0, 0, GROUPS_W, 100, 0);
    app.rsplit = ui_split_new(ui_split_pane(app.split, 1), 0, 0, w - GROUPS_W, h - app.status_h, UI_SPLIT_TOP_BOTTOM);
    if (app.groups == NULL || app.rsplit == NULL)
        return false;
    app.tree = ui_tree_new(ui_split_pane(app.rsplit, 0), 0, 0, 100, 100);
    app.view = ui_view_new(ui_split_pane(app.rsplit, 1), 0, 0, 100, 100, 0);
    if (app.tree == NULL || app.view == NULL)
        return false;
    ui_text_theme theme;
    ui_theme_for("usenet", "light", &theme);
    ui_view_set_theme(app.view, &theme);
    ui_split_set_fixed(app.split, 0);
    ui_split_set_min(app.split, 80, 200);
    ui_split_set_size(app.split, GROUPS_W);
    ui_split_set_fixed(app.rsplit, 0);
    ui_split_set_min(app.rsplit, 48, 48);
    ui_split_set_size(app.rsplit, TREE_H);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.rsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.groups, UI_CHANGED, on_groups, NULL);
    ui_on(app.tree, UI_CHANGED, on_tree, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    layout(w, h);
    layout_panes();
    return true;
}

int main(void)
{
    if (ui_init() != 0) {
        fprintf(stderr, "usenet: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "usenet: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    int fd = net_start();
    if (fd < 0) {
        fprintf(stderr, "usenet: can't start the network thread: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_watch_fd(fd, POLLIN, on_result, NULL);
    bool first_run = usenet_conf_is_new();
    usenet_conf_load(&app.conf);
    if (usenet_password_load(app.pass, sizeof app.pass) < 0)
        fprintf(stderr, "usenet: can't read the password file: %s\n", strerror(errno));
    const char *home = getenv("HOME");
    snprintf(app.newsrc_path, sizeof app.newsrc_path, "%s/.newsrc", home != NULL && home[0] != '\0' ? home : "/sd");
    snprintf(app.groups_path, sizeof app.groups_path, "%s/.newsgroups",
             home != NULL && home[0] != '\0' ? home : "/sd");
    if (newsrc_load(&app.nr, app.newsrc_path) < 0)
        fprintf(stderr, "usenet: can't read %s: %s\n", app.newsrc_path, strerror(errno));
    ucompose_init(&(ucompose_hooks_t){ .say = say, .job_submitted = compose_busy });
    app.can_post = true;                // until a server says otherwise
    send_menu();
    fill_groups();
    if (first_run) {
        say("No server set up: Usenet > Options...");
        do_options(true);
        if (!usenet_conf_is_new() && app.busy == 0)
            request_counts();
    } else {
        set_server();
        request_counts();
    }
    ui_widget_focus(app.groups);
    ui_run();
    net_stop();
    clear_group();
    free(app.raw);
    newsrc_free(&app.nr);
    memset(app.pass, 0, sizeof app.pass);
    ui_exit();
    return 0;
}
