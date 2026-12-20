// mail: the e-mail client (task 17.4c1): window, Options dialog, folders, message list.
// Reading, actions and composing come in 17.4c2-c5.
//
//   mail
//
// Settings: the [mail] keys, ~/.mail-password and ~/.mail-signature (mail_conf.h). The
// network runs on one thread (mail_net.c) that answers through a pipe; the header cache
// (cache.c) is shown at once while a sync runs.
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "cache.h"
#include "mail_conf.h"
#include "mail_folders.h"
#include "mail_net.h"
#include "mail_options.h"
#include "ui.h"
#include "ui_view.h"

#define WIN_W 620
#define WIN_H 400
#define TREE_W 150
#define LIST_H 150
#define HID_F5 0x3E
#define CACHE_ROOT "/sd/var/mail"
#define MAX_DEPTH 16

enum { M_REFRESH = 1, M_OPTIONS, M_QUIT, M_MORE, M_HTML };

static struct {
    ui_window *win;
    ui_widget *split, *rsplit, *tree, *list, *view, *status;
    int status_h;
    mail_conf_t conf;
    char pass[MAIL_PASS_MAX];
    imap_folder_t *folders;         // the server's list, as LIST gave it
    size_t nfolders;
    int cur;                        // index in folders of the open one, -1: none
    cache_t cache;
    char cache_file[320];
    uint32_t shown;                 // UID of the message in the reading pane (0: none)
    int busy;                       // jobs submitted and not yet answered
    int timer;                      // the periodic check, 0: none
    bool more_left;                 // older messages may exist (until a MORE says no)
} app;

// The status line; every line is also logged on stderr, where a test or a user without the
// screen can read it.
static void say(const char *text)
{
    ui_widget_set_text(app.status, text);
    if (text[0] != '\0')
        fprintf(stderr, "mail: %s\n", text);
}

static bool have_account(void)
{
    return app.conf.user[0] != '\0' && app.pass[0] != '\0';
}

// ---- Menus ---------------------------------------------------------------------------------

static void send_menu(void)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Mail" },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, 0, M_OPTIONS, 0, 0, "Options..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Message" },
        { 1, app.more_left && app.cache.n > 0 ? 0 : WM_MENU_DISABLED, M_MORE, 0, 0, "Load older messages" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, app.conf.html ? WM_MENU_CHECKED : 0, M_HTML, 0, 0, "Prefer HTML" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// ---- The message list ----------------------------------------------------------------------

static uint32_t selected_uid(void)
{
    int sel = ui_list_selected(app.list);
    return sel >= 0 ? (uint32_t)ui_list_data(app.list, sel) : 0;
}

static int row_of(uint32_t uid)
{
    for (int i = 0; i < ui_list_count(app.list); i++)
        if ((uint32_t)ui_list_data(app.list, i) == uid)
            return i;
    return -1;
}

static void fill_list(void)
{
    ui_list_clear(app.list);
    for (size_t i = app.cache.n; i-- > 0;) {      // newest first
        const cache_msg_t *m = &app.cache.msg[i];
        char date[24] = "";
        if (m->date > 0) {
            time_t t = (time_t)m->date;
            struct tm tm;
            if (localtime_r(&t, &tm) != NULL)
                strftime(date, sizeof date, "%y-%m-%d %H:%M", &tm);
        }
        char row[CACHE_FROM_MAX + CACHE_SUBJECT_MAX + 48];
        snprintf(row, sizeof row, "%s%s\t%s\t%s\t%s", (m->flags & IMAP_F_SEEN) ? "" : "*",
                 (m->flags & IMAP_F_FLAGGED) ? "!" : "", m->from, m->subject, date);
        ui_list_add(app.list, row, (intptr_t)m->uid);
    }
    if (app.more_left && app.cache.n > 0)
        ui_list_add(app.list, "\t\t- Load older messages -\t", 0);
}

static void refill_keep_selection(void)
{
    uint32_t keep = selected_uid();
    fill_list();
    int row = keep != 0 ? row_of(keep) : -1;
    if (row >= 0)
        ui_list_select(app.list, row, true);
    send_menu();
}

static void save_cache(void)
{
    if (app.cache_file[0] != '\0' && cache_save(app.cache_file, &app.cache) < 0)
        fprintf(stderr, "mail: can't save %s: %s\n", app.cache_file, strerror(errno));
}

// The reading pane shows the header summary of the message: its text comes in 17.4c2.
static void show_summary(uint32_t uid)
{
    const cache_msg_t *m = NULL;
    for (size_t i = 0; i < app.cache.n; i++)
        if (app.cache.msg[i].uid == uid)
            m = &app.cache.msg[i];
    if (m == NULL) {
        ui_view_set_markdown(app.view, "", 0);
        return;
    }
    // Backslash-escape what Markdown would take for markup.
    char subject[CACHE_SUBJECT_MAX * 2], from[CACHE_FROM_MAX * 2], md[1024];
    const char *src[2] = { m->subject, m->from };
    char *dst[2] = { subject, from };
    for (int k = 0; k < 2; k++) {
        size_t o = 0;
        for (const char *p = src[k]; *p != '\0' && o + 2 < (k == 0 ? sizeof subject : sizeof from); p++) {
            if (strchr("\\`*_{}[]<>()#+-.!|~", *p) != NULL)
                dst[k][o++] = '\\';
            dst[k][o++] = *p;
        }
        dst[k][o] = '\0';
    }
    int n = snprintf(md, sizeof md, "## %s\n\nFrom: %s\n\n*The message text is shown here once reading is added.*\n",
                     subject, from);
    ui_view_set_markdown(app.view, md, (size_t)n);
}

// ---- Jobs ----------------------------------------------------------------------------------

static void submit(const net_job_t *j, const char *status)
{
    if (net_submit(j) < 0) {
        say("Busy: try again in a moment.");
        return;
    }
    app.busy++;
    say(status);
}

static void sync_folder(void)
{
    if (app.cur < 0)
        return;
    net_job_t j = { .kind = NJ_SYNC, .first_n = (unsigned)app.conf.page, .uidvalidity = app.cache.uidvalidity,
                    .top_uid = cache_top_uid(&app.cache),
                    .low_uid = app.cache.n > 0 ? app.cache.msg[0].uid : 0 };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    char text[300];
    snprintf(text, sizeof text, "Syncing %s...", app.folders[app.cur].name);
    submit(&j, text);
}

static void do_more(void)
{
    if (app.cur < 0 || app.cache.n == 0)
        return;
    if (!app.more_left) {
        say("No older messages.");
        return;
    }
    net_job_t j = { .kind = NJ_MORE, .low_uid = app.cache.msg[0].uid, .first_n = (unsigned)app.conf.page };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    submit(&j, "Loading older messages...");
}

static void open_folder(int idx)
{
    if (idx < 0 || (size_t)idx >= app.nfolders || (app.folders[idx].attrs & IMAP_L_NOSELECT))
        return;
    app.cur = idx;
    app.shown = 0;
    cache_free(&app.cache);
    if (cache_path(app.cache_file, sizeof app.cache_file, CACHE_ROOT, app.conf.user, app.folders[idx].raw) == 0)
        cache_load(app.cache_file, &app.cache);
    else
        app.cache_file[0] = '\0';
    app.more_left = app.cache.n > 0 && app.cache.msg[0].uid > 1;
    fill_list();
    show_summary(0);
    send_menu();
    sync_folder();
}

// ---- Folder tree ---------------------------------------------------------------------------

static void fill_tree(void)
{
    ui_tree_remove_children(app.tree, NULL);
    fnode_t *rows = NULL;
    size_t n = 0;
    if (folders_tree(app.folders, app.nfolders, &rows, &n) < 0) {
        say("Out of memory: can't show the folders.");
        return;
    }
    ui_tree_node *stack[MAX_DEPTH] = { NULL };
    ui_tree_node *inbox = NULL, *first = NULL;
    for (size_t i = 0; i < n; i++) {
        int depth = rows[i].depth < MAX_DEPTH ? rows[i].depth : MAX_DEPTH - 1;
        ui_tree_node *parent = depth > 0 ? stack[depth - 1] : NULL;
        bool listed = rows[i].folder >= 0 && !(app.folders[rows[i].folder].attrs & IMAP_L_NOSELECT);
        ui_tree_node *node = ui_tree_add(app.tree, parent, rows[i].name, listed ? (intptr_t)rows[i].folder + 1 : 0);
        stack[depth] = node;
        if (node == NULL)
            continue;
        if (parent != NULL)
            ui_tree_expand(app.tree, parent, true);
        if (listed && first == NULL)
            first = node;
        if (listed && strcasecmp(app.folders[rows[i].folder].name, "INBOX") == 0)
            inbox = node;
    }
    free(rows);
    ui_tree_node *pick = inbox != NULL ? inbox : first;
    if (pick != NULL) {
        ui_tree_select(app.tree, pick);
        open_folder((int)ui_tree_data(app.tree, pick) - 1);
    }
}

// ---- Results -------------------------------------------------------------------------------

static void error_status(const net_result_t *r)
{
    char text[320];
    if (r->err == EACCES)
        snprintf(text, sizeof text, "%s Check the address and the App Password (Mail > Options...).", r->msg);
    else
        snprintf(text, sizeof text, "%s", r->msg);
    say(text);
}

static void apply_sync(const net_result_t *r)
{
    cache_t *c = &app.cache;
    if (r->reset || c->uidvalidity != r->uidvalidity) {
        if (r->reset || c->n > 0)
            cache_reset(c, r->uidvalidity);
        c->uidvalidity = r->uidvalidity;
    }
    cache_merge_headers(c, r->msgs, r->nmsgs);
    for (size_t i = 0; i < r->nflags; i++)
        cache_set_flags(c, r->flags[i].uid, r->flags[i].flags);
    cache_drop_missing(c, r->uids, r->nuids);
    if (c->n > 0 && c->msg[0].uid <= 1)
        app.more_left = false;
    save_cache();
    refill_keep_selection();
}

static void on_result(int fd, short revents, void *user)
{
    (void)fd; (void)revents; (void)user;
    net_result_t *r;
    while ((r = net_take()) != NULL) {
        if (r->kind == NJ_TEST) {
            options_test_done(r);
            net_result_free(r);
            continue;
        }
        if (app.busy > 0)
            app.busy--;
        bool current = app.cur >= 0 && strcmp(r->folder, app.folders[app.cur].raw) == 0;
        switch (r->kind) {
        case NJ_FOLDERS:
            if (r->err != 0) {
                error_status(r);
                break;
            }
            free(app.folders);
            app.folders = r->folders;
            app.nfolders = r->nfolders;
            r->folders = NULL;
            app.cur = -1;
            say("");
            fill_tree();
            break;
        case NJ_SYNC:
            if (!current)
                break;
            if (r->err != 0) {
                char text[320];
                snprintf(text, sizeof text, "Offline: showing cached headers. (%s)", r->msg);
                say(text);
                if (r->err == EACCES)
                    error_status(r);
            } else {
                apply_sync(r);
                if (r->nmsgs > 0 && app.cache.n > r->nmsgs) {
                    char text[40];
                    snprintf(text, sizeof text, "%zu new", r->nmsgs);
                    say(text);
                } else {
                    say(app.busy > 0 ? "Working..." : "");
                }
            }
            break;
        case NJ_MORE:
            if (!current)
                break;
            if (r->err != 0) {
                error_status(r);
                break;
            }
            cache_merge_headers(&app.cache, r->msgs, r->nmsgs);
            if (r->exhausted)
                app.more_left = false;
            save_cache();
            refill_keep_selection();
            say(r->nmsgs == 0 ? "No older messages." : "");
            break;
        case NJ_TEST:
            break;
        }
        net_result_free(r);
    }
}

// ---- Session and events --------------------------------------------------------------------

static void start_session(void)
{
    char host[128];
    int port;
    if (mail_hostport(app.conf.imap, MAIL_IMAP_PORT, host, sizeof host, &port) < 0) {
        say("The IMAP server in the options is not a host name or host:port.");
        return;
    }
    net_set_account(host, port, app.conf.user, app.pass);
    net_job_t j = { .kind = NJ_FOLDERS };
    submit(&j, "Connecting...");
}

static void on_check(int id, void *user)
{
    (void)id; (void)user;
    if (app.busy == 0)
        sync_folder();
}

static void restart_timer(void)
{
    if (app.timer != 0) {
        ui_timer_cancel(app.timer);
        app.timer = 0;
    }
    if (app.conf.check > 0)
        app.timer = ui_timer(app.conf.check * 60000, true, on_check, NULL);
}

// Forgets the open account's folders, list and cache (a new account or server).
static void forget_account(void)
{
    ui_tree_remove_children(app.tree, NULL);
    ui_list_clear(app.list);
    show_summary(0);
    free(app.folders);
    app.folders = NULL;
    app.nfolders = 0;
    app.cur = -1;
    app.shown = 0;
    cache_free(&app.cache);
    app.cache_file[0] = '\0';
    app.more_left = false;
}

static void do_options(bool first_run)
{
    mail_conf_t old = app.conf;
    char oldpass[MAIL_PASS_MAX];
    snprintf(oldpass, sizeof oldpass, "%s", app.pass);
    if (!options_run(app.win, &app.conf, app.pass, sizeof app.pass, first_run)) {
        memset(oldpass, 0, sizeof oldpass);
        return;
    }
    bool moved = strcmp(old.imap, app.conf.imap) != 0 || strcmp(old.user, app.conf.user) != 0
                 || strcmp(oldpass, app.pass) != 0;
    memset(oldpass, 0, sizeof oldpass);
    restart_timer();
    if (!have_account()) {
        forget_account();
        say("No account: Mail > Options...");
    } else if (moved || app.nfolders == 0) {
        forget_account();
        start_session();
    } else if (old.page != app.conf.page) {
        sync_folder();
    }
    send_menu();
}

static void do_refresh(void)
{
    if (!have_account()) {
        say("No account: Mail > Options...");
        return;
    }
    if (app.nfolders == 0)
        start_session();
    else
        sync_folder();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_REFRESH: do_refresh(); break;
    case M_OPTIONS: do_options(false); break;
    case M_MORE: do_more(); break;
    case M_HTML:
        app.conf.html = !app.conf.html;
        ace_config_set("mail", "html", app.conf.html ? "yes" : "no");
        send_menu();
        break;
    case M_QUIT: ui_quit(); break;
    }
}

static void on_tree(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_tree_node *n = ui_tree_selected(app.tree);
    intptr_t d = n != NULL ? ui_tree_data(app.tree, n) : 0;
    if (d > 0 && (int)(d - 1) != app.cur)
        open_folder((int)(d - 1));
}

static void on_list(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(app.list);
    if (sel < 0)
        return;
    uint32_t uid = (uint32_t)ui_list_data(app.list, sel);
    if (uid == 0) {                  // the "Load older messages" row
        ui_list_select_none(app.list);
        do_more();
    } else if (uid != app.shown) {
        app.shown = uid;
        show_summary(uid);
    }
}

// ---- Layout --------------------------------------------------------------------------------

static void layout_panes(void)
{
    static bool busy;   // moving rsplit makes it report its own layout
    if (busy)
        return;
    busy = true;
    int w, h;
    ui_widget_rect(ui_split_pane(app.split, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.tree, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.split, 1), NULL, NULL, &w, &h);
    ui_widget_move(app.rsplit, 0, 0, w, h);
    ui_widget_rect(ui_split_pane(app.rsplit, 0), NULL, NULL, &w, &h);
    ui_widget_move(app.list, 0, 0, w, h);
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
    app.win = ui_window_new("Mail", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.status_h = ui_font_height(app.win) + 6;
    app.split = ui_split_new(app.win, 0, 0, w, h - app.status_h, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.win, 4, h - app.status_h + 2, w - 8, app.status_h - 3, "");
    if (app.split == NULL || app.status == NULL)
        return false;
    app.tree = ui_tree_new(ui_split_pane(app.split, 0), 0, 0, TREE_W, 100);
    app.rsplit = ui_split_new(ui_split_pane(app.split, 1), 0, 0, w - TREE_W, h - app.status_h, UI_SPLIT_TOP_BOTTOM);
    if (app.tree == NULL || app.rsplit == NULL)
        return false;
    app.list = ui_list_new(ui_split_pane(app.rsplit, 0), 0, 0, 100, 100, 0);
    app.view = ui_view_new(ui_split_pane(app.rsplit, 1), 0, 0, 100, 100, 0);
    if (app.list == NULL || app.view == NULL)
        return false;
    const ui_list_column cols[] = {
        { "", 24, UI_ALIGN_LEFT }, { "From", 130, UI_ALIGN_LEFT },
        { "Subject", 0, UI_ALIGN_LEFT }, { "Date", 112, UI_ALIGN_LEFT },
    };
    ui_list_set_columns(app.list, cols, 4);
    ui_split_set_fixed(app.split, 0);
    ui_split_set_min(app.split, 80, 200);
    ui_split_set_size(app.split, TREE_W);
    ui_split_set_fixed(app.rsplit, 0);
    ui_split_set_min(app.rsplit, 48, 48);
    ui_split_set_size(app.rsplit, LIST_H);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.rsplit, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.tree, UI_CHANGED, on_tree, NULL);
    ui_on(app.list, UI_CHANGED, on_list, NULL);
    ui_on(app.list, UI_ACTIVATE, on_list, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    layout(w, h);
    layout_panes();
    return true;
}

int main(void)
{
    if (ui_init() != 0) {
        fprintf(stderr, "mail: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.cur = -1;
    if (!build()) {
        fprintf(stderr, "mail: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    int fd = net_start();
    if (fd < 0) {
        fprintf(stderr, "mail: can't start the network thread: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_watch_fd(fd, POLLIN, on_result, NULL);
    mail_conf_load(&app.conf);
    if (mail_password_load(app.pass, sizeof app.pass) < 0)
        fprintf(stderr, "mail: can't read the password file: %s\n", strerror(errno));
    send_menu();
    if (app.conf.user[0] == '\0') {
        say("No account: Mail > Options...");
        do_options(true);
    } else if (app.pass[0] == '\0') {
        say("No password: Mail > Options...");
    } else {
        start_session();
    }
    restart_timer();
    ui_widget_focus(app.list);
    ui_run();
    net_stop();
    cache_free(&app.cache);
    free(app.folders);
    memset(app.pass, 0, sizeof app.pass);
    ui_exit();
    return 0;
}
