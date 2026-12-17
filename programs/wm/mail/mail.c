// mail: the e-mail client (task 8.18f): folders, message list and reading, over IMAP on the
// network thread (net.c), with the header cache (cache.c) shown at once. Sending and the
// actions on messages come with 8.18g-h.
//
//   mail
//
// Settings in [mail] (imap, smtp, user, name, check); the App Password is in
// $HOME/.mail-password.
#include <ace/config.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "cache.h"
#include "net.h"
#include "ui.h"
#include "ui_md.h"

#define WIN_W 600
#define WIN_H 400
#define TREE_W 140
#define LIST_H 150
#define ST_H 16
#define HID_F5 0x3E
#define CACHE_ROOT "/sd/var/mail"
#define IMAP_DEFAULT "imap.gmail.com:993"
#define SMTP_DEFAULT "smtp.gmail.com:465"
#define FIRST_LOAD 50
#define MAX_FOLDERS 128

enum { M_ACCOUNT = 1, M_REFRESH, M_QUIT };

typedef struct {
    char name[96], user[128], imap[128], smtp[128], pass[128];
    int check_min;
} account_t;

static struct {
    ui_window *win;
    ui_widget *tree, *list, *md, *status;
    account_t acct;
    imap_folder_t *folders;         // the server's list, as LIST gave it
    size_t nfolders;
    int cur;                        // index in folders of the open one, -1: none
    cache_t cache;
    char cache_file[320];
    uint32_t shown;                 // UID of the message in the reading pane (0: none)
    int busy;                       // jobs submitted and not yet answered
    int timer;
} app;

static void say(const char *text)
{
    ui_widget_set_text(app.status, text);
}

// ---- Account -----------------------------------------------------------------------------

static void password_path(char *path, size_t n)
{
    const char *home = getenv("HOME");
    snprintf(path, n, "%s/.mail-password", home != NULL && home[0] != '\0' ? home : "/sd");
}

static void load_account(void)
{
    memset(&app.acct, 0, sizeof app.acct);
    ace_config_get("mail", "imap", IMAP_DEFAULT, app.acct.imap, sizeof app.acct.imap);
    ace_config_get("mail", "smtp", SMTP_DEFAULT, app.acct.smtp, sizeof app.acct.smtp);
    ace_config_get("mail", "user", "", app.acct.user, sizeof app.acct.user);
    ace_config_get("mail", "name", "", app.acct.name, sizeof app.acct.name);
    char check[16];
    ace_config_get("mail", "check", "5", check, sizeof check);
    app.acct.check_min = atoi(check);
    char path[160];
    password_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (f != NULL) {
        if (fgets(app.acct.pass, sizeof app.acct.pass, f) != NULL)
            app.acct.pass[strcspn(app.acct.pass, "\r\n")] = '\0';
        fclose(f);
    }
}

// "host:port" into host and port (default 993).
static void split_hostport(const char *hp, char *host, size_t n, int *port)
{
    snprintf(host, n, "%s", hp);
    char *colon = strrchr(host, ':');
    *port = 993;
    if (colon != NULL) {
        *port = atoi(colon + 1);
        *colon = '\0';
    }
}

static void apply_account(void)
{
    char host[128];
    int port;
    split_hostport(app.acct.imap, host, sizeof host, &port);
    net_set_account(host, port, app.acct.user, app.acct.pass);
}

static bool save_password(const char *pass)
{
    char path[160];
    password_path(path, sizeof path);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return false;
    chmod(path, 0600);   // the file system may not keep it; nothing to do then
    char line[160];
    int n = snprintf(line, sizeof line, "%s\n", pass);
    bool ok = write(fd, line, (size_t)n) == n;
    memset(line, 0, sizeof line);
    return close(fd) == 0 && ok;
}

static struct {
    ui_window *dlg;
    ui_widget *name, *addr, *imap, *smtp, *pass;
    account_t out;
} ad;

static void on_account_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg;
    if (user != NULL) {
        snprintf(ad.out.name, sizeof ad.out.name, "%s", ui_widget_text(ad.name));
        snprintf(ad.out.user, sizeof ad.out.user, "%s", ui_widget_text(ad.addr));
        snprintf(ad.out.imap, sizeof ad.out.imap, "%s", ui_widget_text(ad.imap));
        snprintf(ad.out.smtp, sizeof ad.out.smtp, "%s", ui_widget_text(ad.smtp));
        snprintf(ad.out.pass, sizeof ad.out.pass, "%s", ui_widget_text(ad.pass));
        if (ad.out.user[0] == '\0' || ad.out.pass[0] == '\0' || ad.out.imap[0] == '\0') {
            ui_message_box_run(ad.dlg, "Mail", "The address, the server and the password are needed.",
                               UI_MB_OK | UI_MB_WARNING);
            return;
        }
    }
    ui_dialog_end(ad.dlg, user != NULL ? UI_ID_OK : UI_ID_CANCEL);
}

// The Account dialog. true on OK: app.acct holds the new account and it is saved.
static bool ask_account(void)
{
    ad.dlg = ui_dialog_new(app.win, "Mail account", 380, 232, 0);
    if (ad.dlg == NULL)
        return false;
    ui_label_new(ad.dlg, 8, 12, 96, 16, "Your name:");
    ad.name = ui_field_new(ad.dlg, 108, 8, 264, 0);
    ui_label_new(ad.dlg, 8, 40, 96, 16, "E-mail address:");
    ad.addr = ui_field_new(ad.dlg, 108, 36, 264, 0);
    ui_label_new(ad.dlg, 8, 68, 96, 16, "IMAP server:");
    ad.imap = ui_field_new(ad.dlg, 108, 64, 264, 0);
    ui_label_new(ad.dlg, 8, 96, 96, 16, "SMTP server:");
    ad.smtp = ui_field_new(ad.dlg, 108, 92, 264, 0);
    ui_label_new(ad.dlg, 8, 124, 96, 16, "App Password:");
    ad.pass = ui_field_new(ad.dlg, 108, 120, 264, 0);
    ui_label_new(ad.dlg, 8, 154, 364, 32,
                 "Gmail: make an App Password at myaccount.google.com/apppasswords "
                 "(needs 2-Step Verification).");
    ui_widget *ok = ui_button_new(ad.dlg, 202, 198, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(ad.dlg, 292, 198, 80, 26, "Cancel");
    if (ad.name == NULL || ad.addr == NULL || ad.imap == NULL || ad.smtp == NULL || ad.pass == NULL
        || ok == NULL || cancel == NULL) {
        ui_widget_destroy(ad.dlg);
        return false;
    }
    ui_field_set_password(ad.pass, true);
    ui_widget_set_text(ad.name, app.acct.name);
    ui_widget_set_text(ad.addr, app.acct.user);
    ui_widget_set_text(ad.imap, app.acct.imap);
    ui_widget_set_text(ad.smtp, app.acct.smtp);
    ui_widget_set_text(ad.pass, app.acct.pass);
    ui_on(ok, UI_CLICKED, on_account_button, ok);
    ui_on(cancel, UI_CLICKED, on_account_button, NULL);
    ui_window_set_default(ad.dlg, ok);
    ui_window_set_cancel(ad.dlg, cancel);
    ui_widget_focus(ad.addr);
    bool done = ui_dialog_run(ad.dlg) == UI_ID_OK;
    if (done) {
        ad.out.check_min = app.acct.check_min;
        app.acct = ad.out;
        ace_config_set("mail", "name", app.acct.name);
        ace_config_set("mail", "user", app.acct.user);
        ace_config_set("mail", "imap", app.acct.imap);
        ace_config_set("mail", "smtp", app.acct.smtp);
        if (!save_password(app.acct.pass))
            ui_message_box_run(app.win, "Mail", "The password could not be saved: it is used only until you quit.",
                               UI_MB_OK | UI_MB_WARNING);
    }
    memset(&ad.out, 0, sizeof ad.out);
    return done;
}

// ---- The message list ---------------------------------------------------------------------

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
}

static void show_text(const char *md)
{
    ui_md_set_text(app.md, md, strlen(md));
}

static void layout(int w, int h)
{
    int rw = w - TREE_W, ph = h - ST_H;
    int lh = ph < LIST_H + 60 ? ph / 2 : LIST_H;
    ui_widget_move(app.tree, 0, 0, TREE_W, ph);
    ui_widget_move(app.list, TREE_W, 0, rw, lh);
    ui_widget_move(app.md, TREE_W, lh, rw, ph - lh);
    ui_widget_move(app.status, 2, h - ST_H, w - 4, ST_H);
}

// ---- Jobs ---------------------------------------------------------------------------------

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
    net_job_t j = { .kind = NJ_SYNC, .first_n = FIRST_LOAD, .uidvalidity = app.cache.uidvalidity,
                    .top_uid = cache_top_uid(&app.cache),
                    .low_uid = app.cache.n > 0 ? app.cache.msg[0].uid : 0 };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    submit(&j, "Connecting...");
}

static void open_folder(int idx)
{
    if (idx < 0 || (size_t)idx >= app.nfolders || (app.folders[idx].attrs & IMAP_L_NOSELECT))
        return;
    app.cur = idx;
    app.shown = 0;
    cache_free(&app.cache);
    if (cache_path(app.cache_file, sizeof app.cache_file, CACHE_ROOT, app.acct.user, app.folders[idx].raw) == 0)
        cache_load(app.cache_file, &app.cache);
    else
        app.cache_file[0] = '\0';
    fill_list();
    show_text("");
    sync_folder();
}

static void request_body(uint32_t uid)
{
    if (app.cur < 0)
        return;
    app.shown = uid;
    net_job_t j = { .kind = NJ_BODY, .uid = uid };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    show_text("*Loading...*");
    submit(&j, "Loading the message...");
}

// ---- Folder tree --------------------------------------------------------------------------

typedef struct {
    char name[256];
    ui_tree_node *node;
} known_t;

static ui_tree_node *tree_node_for(known_t *known, size_t *nknown, const char *name, char delim)
{
    for (size_t i = 0; i < *nknown; i++)
        if (strcmp(known[i].name, name) == 0)
            return known[i].node;
    ui_tree_node *parent = NULL;
    const char *last = name;
    if (delim != '\0') {
        const char *cut = strrchr(name, delim);
        if (cut != NULL) {
            char up[256];
            snprintf(up, sizeof up, "%.*s", (int)(cut - name), name);
            parent = tree_node_for(known, nknown, up, delim);
            last = cut + 1;
        }
    }
    if (*nknown >= MAX_FOLDERS)
        return NULL;
    ui_tree_node *n = ui_tree_add(app.tree, parent, last, 0);
    if (n != NULL) {
        snprintf(known[*nknown].name, sizeof known[*nknown].name, "%s", name);
        known[(*nknown)++].node = n;
        if (parent != NULL)
            ui_tree_expand(app.tree, parent, true);
    }
    return n;
}

static void fill_tree(void)
{
    known_t *known = calloc(MAX_FOLDERS, sizeof *known);
    if (known == NULL)
        return;
    size_t nknown = 0;
    ui_tree_remove_children(app.tree, NULL);
    int inbox = -1;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < app.nfolders; i++) {
            bool is_inbox = strcasecmp(app.folders[i].name, "INBOX") == 0;
            if ((pass == 0) != is_inbox)
                continue;
            if (is_inbox)
                inbox = (int)i;
            ui_tree_node *n = tree_node_for(known, &nknown, app.folders[i].name, app.folders[i].delim);
            if (n != NULL)
                ui_tree_set_data(app.tree, n, (intptr_t)i + 1);
        }
    }
    free(known);
    if (inbox >= 0) {
        for (int i = 0; i < ui_tree_child_count(app.tree, NULL); i++) {
            ui_tree_node *n = ui_tree_child(app.tree, NULL, i);
            if (ui_tree_data(app.tree, n) == (intptr_t)inbox + 1) {
                ui_tree_select(app.tree, n);
                break;
            }
        }
        open_folder(inbox);
    }
}

// ---- Results ------------------------------------------------------------------------------

static void error_status(const net_result_t *r)
{
    char text[320];
    if (r->err == EACCES)
        snprintf(text, sizeof text, "%s Check the address and the App Password (Mail > Account).", r->msg);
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
    if (app.cache_file[0] != '\0' && cache_save(app.cache_file, c) < 0)
        fprintf(stderr, "mail: can't save %s: %s\n", app.cache_file, strerror(errno));
    // Keep the selection across the refill.
    int sel = ui_list_selected(app.list);
    intptr_t keep = sel >= 0 ? ui_list_data(app.list, sel) : 0;
    fill_list();
    for (int i = 0; keep != 0 && i < ui_list_count(app.list); i++)
        if (ui_list_data(app.list, i) == keep) {
            ui_list_select(app.list, i, true);
            break;
        }
}

static void on_result(int fd, short revents, void *user)
{
    (void)fd; (void)revents; (void)user;
    net_result_t *r;
    while ((r = net_take()) != NULL) {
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
                say(app.busy > 0 ? "Working..." : "");
            }
            break;
        case NJ_BODY:
            if (!current || r->uid != app.shown)
                break;
            if (r->err != 0) {
                error_status(r);
                show_text("*This message could not be loaded.*");
            } else {
                ui_md_set_text(app.md, r->text, strlen(r->text));
                say(app.busy > 0 ? "Working..." : "");
            }
            break;
        }
        net_result_free(r);
    }
}

// ---- Events -------------------------------------------------------------------------------

static void start_session(void)
{
    apply_account();
    net_job_t j = { .kind = NJ_FOLDERS };
    submit(&j, "Connecting...");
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
    if (uid != app.shown)
        request_body(uid);
}

static void do_account(void)
{
    if (ask_account())
        start_session();
}

static void do_refresh(void)
{
    if (app.nfolders == 0) {
        start_session();
        return;
    }
    sync_folder();
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_ACCOUNT: do_account(); break;
    case M_REFRESH: do_refresh(); break;
    case M_QUIT: ui_quit(); break;
    }
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static void on_check(int id, void *user)
{
    (void)id; (void)user;
    if (app.busy == 0)
        do_refresh();
}

int main(void)
{
    if (ui_init() != 0) {
        fprintf(stderr, "mail: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.cur = -1;
    app.win = ui_window_new("Mail", WIN_W, WIN_H, UI_RESIZABLE);
    if (app.win != NULL) {
        app.tree = ui_tree_new(app.win, 0, 0, TREE_W, WIN_H - ST_H);
        app.list = ui_list_new(app.win, TREE_W, 0, WIN_W - TREE_W, LIST_H, 0);
        app.md = ui_md_new(app.win, TREE_W, LIST_H, WIN_W - TREE_W, WIN_H - ST_H - LIST_H, 0);
        app.status = ui_label_new(app.win, 2, WIN_H - ST_H, WIN_W - 4, ST_H, "");
    }
    if (app.win == NULL || app.tree == NULL || app.list == NULL || app.md == NULL || app.status == NULL) {
        fprintf(stderr, "mail: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    const ui_list_column cols[] = {
        { "", 24, UI_ALIGN_LEFT }, { "From", 130, UI_ALIGN_LEFT },
        { "Subject", 0, UI_ALIGN_LEFT }, { "Date", 112, UI_ALIGN_LEFT },
    };
    ui_list_set_columns(app.list, cols, 4);
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Mail" },
        { 1, 0, M_ACCOUNT, 0, 0, "Account..." },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.tree, UI_CHANGED, on_tree, NULL);
    ui_on(app.list, UI_CHANGED, on_list, NULL);
    layout(WIN_W, WIN_H);

    int fd = net_start();
    if (fd < 0) {
        fprintf(stderr, "mail: can't start the network thread: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_watch_fd(fd, POLLIN, on_result, NULL);

    load_account();
    if (app.acct.user[0] == '\0' || app.acct.pass[0] == '\0') {
        say("Set up your account: Mail > Account.");
        if (!ask_account())
            say("No account set up: Mail > Account.");
        else
            start_session();
    } else {
        start_session();
    }
    if (app.acct.check_min > 0)
        app.timer = ui_timer(app.acct.check_min * 60000, true, on_check, NULL);
    ui_widget_focus(app.list);
    ui_run();
    net_stop();
    cache_free(&app.cache);
    free(app.folders);
    memset(&app.acct, 0, sizeof app.acct);
    ui_exit();
    return 0;
}
