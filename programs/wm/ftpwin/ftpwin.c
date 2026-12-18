// ftpwin: the FTP client window (task 17.2c). Two panes: the local folder on the left, the
// server's on the right. The network runs in ftp_job's worker thread; this file is the UI.
//
//   ftpwin [ftp://[user[:password]@]host[:port][/path]]
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wm_client.h>

#include "ftp_conn.h"
#include "ftp_job.h"
#include "ftp_pane.h"
#include "ftp_url.h"
#include "ui.h"
#include "ui_fileicons.h"

#define WIN_W 760
#define WIN_H 440
#define TB_H 30
#define STATUS_H 22
#define LABEL_H 18
#define PATH_MAX_LEN 1024
#define HID_ESC 0x29
#define HID_F5 0x3E
#define HELP_PROG "/sys/wm/help"
#define HELP_PAGE "user/apps/gui/ftp.md"

enum { M_CONNECT = 1, M_DISCONNECT, M_QUIT, M_REFRESH, M_STOP, M_UP, M_HELP };
enum { LOCAL, REMOTE };
enum { IDLE, CONNECTING, LISTING };

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *b_connect, *b_disconnect, *b_up, *b_refresh;
    ui_widget *split, *pane[2], *label[2], *list[2], *status;
    char path[2][PATH_MAX_LEN];
    ftp_entry *ent[2];
    int nent[2];
    ftp_job *job;
    int msg_fd, watch_id;
    int busy;                      // IDLE, CONNECTING or LISTING
    char want[PATH_MAX_LEN];       // the remote folder being listed
    char start_path[PATH_MAX_LEN]; // a URL's path, listed after the login ("" = the PWD)
    fc_params conn;                // the server of the open session
    bool connected;
} app;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    char text[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    ui_widget_set_text(app.status, text);
}

// ---- Panes ----------------------------------------------------------------------------------

static void set_label(int side)
{
    char text[PATH_MAX_LEN + 300];
    if (side == LOCAL)
        snprintf(text, sizeof text, "Local: %s", app.path[LOCAL]);
    else if (app.connected)
        snprintf(text, sizeof text, "%s: %s", app.conn.host, app.path[REMOTE]);
    else
        snprintf(text, sizeof text, "Not connected");
    ui_widget_set_text(app.label[side], text);
}

static bool pane_has_up(int side)
{
    return (side == LOCAL || app.connected) && fp_has_up(app.path[side]);
}

// Rebuild a list from its entries (already sorted): ".." first (data -1), then the rows.
static void fill(int side)
{
    ui_widget *l = app.list[side];
    ui_list_clear(l);
    if (pane_has_up(side)) {
        int row = ui_list_add(l, "..", -1);
        if (row >= 0)
            ui_list_set_icon(l, row, ui_fileicon_folder());
    }
    for (int i = 0; i < app.nent[side]; i++) {
        char text[PATH_MAX_LEN + 64];
        const ftp_entry *e = &app.ent[side][i];
        fp_row_text(e, text, sizeof text);
        int row = ui_list_add(l, text, i);
        if (row >= 0)
            ui_list_set_icon(l, row, fp_is_folder(e) ? ui_fileicon_folder() : ui_fileicon_file());
    }
    set_label(side);
}

static void set_entries(int side, ftp_entry *e, int n)
{
    ftp_entries_free(app.ent[side], app.nent[side]);
    fp_sort(e, n);
    app.ent[side] = e;
    app.nent[side] = n;
}

static void load_local(const char *path)
{
    ftp_entry *e;
    int n;
    if (fp_read_local(path, &e, &n) != 0) {
        say("%s: %s", path, strerror(errno));
        return;
    }
    snprintf(app.path[LOCAL], sizeof app.path[LOCAL], "%s", path);
    set_entries(LOCAL, e, n);
    fill(LOCAL);
    say("%d items", n);
}

// ---- The worker ------------------------------------------------------------------------------

static void update_buttons(void)
{
    ui_widget_enable(app.b_disconnect, app.connected || app.busy == CONNECTING);
    ui_widget_enable(app.b_connect, app.busy == IDLE);
    ui_widget_set_text(app.b_refresh, app.busy != IDLE ? "Stop" : "Refresh");
    ui_window_set_title(app.win, "FTP");
    if (app.connected) {
        char t[300];
        snprintf(t, sizeof t, "%s - FTP", app.conn.host);
        ui_window_set_title(app.win, t);
    }
}

static void drop_job(void)
{
    if (app.watch_id >= 0)
        ui_unwatch_fd(app.watch_id);
    app.watch_id = -1;
    ftp_job_free(app.job);
    app.job = NULL;
    app.busy = IDLE;
}

static void list_remote(const char *path)
{
    fj_req r = { .op = FJ_LIST, .a = path, .fd = -1 };
    if (app.job == NULL || ftp_job_submit(app.job, &r) != 0) {
        say("busy: wait for the current request or press Stop");
        return;
    }
    snprintf(app.want, sizeof app.want, "%s", path);
    app.busy = LISTING;
    say("Listing %s...", path);
    update_buttons();
}

static void save_config(void)
{
    char port[16];
    snprintf(port, sizeof port, "%d", app.conn.port);
    ace_config_set("ftp", "host", app.conn.host);   // never the password
    ace_config_set("ftp", "port", port);
    ace_config_set("ftp", "user", app.conn.user);
}

static void disconnect(void)
{
    drop_job();
    app.connected = false;
    set_entries(REMOTE, NULL, 0);
    app.path[REMOTE][0] = '\0';
    fill(REMOTE);
    say("Disconnected");
    update_buttons();
}

static void stop(void)
{
    if (app.busy != IDLE && app.job != NULL)
        ftp_job_cancel(app.job);
}

static void on_msg(int fd, short revents, void *user);

static void begin_connect(const fc_params *p)
{
    drop_job();
    app.connected = false;
    set_entries(REMOTE, NULL, 0);
    app.conn = *p;
    app.job = ftp_job_new(p->host, p->port, p->user[0] != '\0' ? p->user : NULL,
                          p->user[0] != '\0' ? p->pass : NULL, &app.msg_fd);
    if (app.job == NULL) {
        say("Can't start the worker: %s", strerror(errno));
        fill(REMOTE);
        update_buttons();
        return;
    }
    app.watch_id = ui_watch_fd(app.msg_fd, POLLIN, on_msg, NULL);
    fj_req r = { .op = FJ_CONNECT, .fd = -1 };
    ftp_job_submit(app.job, &r);
    app.busy = CONNECTING;
    fill(REMOTE);
    say("Connecting to %s...", p->host);
    update_buttons();
}

static void on_msg(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    fj_msg m;
    if (read(fd, &m, sizeof m) != (ssize_t)sizeof m || m.kind == FJ_PROGRESS)
        return;
    char text[256];
    ftp_entry *e = NULL;
    int n = 0;
    ftp_job_result(app.job, &e, &n, text, sizeof text);
    int was = app.busy;
    app.busy = IDLE;
    if (was == CONNECTING) {
        if (m.kind == FJ_DONE) {
            app.connected = true;
            save_config();
            const char *first = app.start_path[0] != '\0' ? app.start_path : text[0] != '\0' ? text : "/";
            snprintf(app.want, sizeof app.want, "%s", first);
            app.start_path[0] = '\0';
            list_remote(app.want);
            fill(REMOTE);
        } else if (m.kind == FJ_FAILED) {
            fprintf(stderr, "ftpwin: CONNECT %s: %s\n", app.conn.host, text);
            drop_job();
            say("Not connected");
            update_buttons();
            ui_message_box_run(app.win, "FTP", text, UI_MB_OK | UI_MB_ERROR);
            return;
        } else {
            drop_job();
            say("Stopped");
        }
    } else if (was == LISTING) {
        if (m.kind == FJ_DONE) {
            snprintf(app.path[REMOTE], sizeof app.path[REMOTE], "%s", app.want);
            set_entries(REMOTE, e, n);
            e = NULL;
            fill(REMOTE);
            say("%d items", n);
            fprintf(stderr, "ftpwin: LIST %s: %d entries\n", app.want, n);
        } else if (m.kind == FJ_FAILED) {
            say("%s", text);
            fprintf(stderr, "ftpwin: LIST %s: %s\n", app.want, text);
        } else {
            say("Stopped");
        }
    }
    ftp_entries_free(e, n);
    update_buttons();
}

// ---- Commands --------------------------------------------------------------------------------

static void connect_dialog(void)
{
    if (app.busy != IDLE)
        return;
    fc_params p = app.conn;
    if (p.host[0] == '\0') {
        char port[16];
        ace_config_get("ftp", "host", "", p.host, sizeof p.host);
        ace_config_get("ftp", "port", "21", port, sizeof port);
        ace_config_get("ftp", "user", "", p.user, sizeof p.user);
        p.port = atoi(port);
    }
    p.pass[0] = '\0';
    if (fc_dialog(app.win, &p, false))
        begin_connect(&p);
}

static int focused_side(void)
{
    return ui_window_focused(app.win) == app.list[REMOTE] ? REMOTE : LOCAL;
}

static void go_up(int side)
{
    char parent[PATH_MAX_LEN];
    if (!pane_has_up(side))
        return;
    fp_parent(app.path[side], parent, sizeof parent);
    if (side == LOCAL)
        load_local(parent);
    else
        list_remote(parent);
}

static void refresh(void)
{
    if (app.busy != IDLE) {
        stop();
        return;
    }
    load_local(app.path[LOCAL]);
    if (app.connected)
        list_remote(app.path[REMOTE]);
}

static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
}

static void help(void)
{
    char *argv[] = { HELP_PROG, HELP_PAGE, NULL };
    pid_t pid;
    if (posix_spawn(&pid, HELP_PROG, NULL, NULL, argv, environ) != 0)
        say("Can't start the help: %s", strerror(errno));
}

static void on_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    int side = (int)(intptr_t)user;
    int row = ui_list_selected(w);
    if (row < 0)
        return;
    intptr_t idx = ui_list_data(w, row);
    if (idx < 0) {
        go_up(side);
        return;
    }
    const ftp_entry *e = &app.ent[side][idx];
    char path[PATH_MAX_LEN];
    if (!fp_is_folder(e) || !fp_join(app.path[side], e->name, path, sizeof path))
        return;   // files: no action in this pane yet
    if (side == LOCAL)
        load_local(path);
    else
        list_remote(path);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_CONNECT: connect_dialog(); break;
    case M_DISCONNECT: disconnect(); break;
    case M_QUIT: ui_quit(); break;
    case M_REFRESH: refresh(); break;
    case M_STOP: stop(); break;
    case M_UP: go_up(focused_side()); break;
    case M_HELP: help(); break;
    }
}

static void on_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    if (w == app.b_connect) connect_dialog();
    else if (w == app.b_disconnect) disconnect();
    else if (w == app.b_up) go_up(focused_side());
    else if (w == app.b_refresh) refresh();
}

static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ui_fileicons_upload();
    fill(LOCAL);
    fill(REMOTE);
}

// ---- Window ----------------------------------------------------------------------------------

static void on_split(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    for (int s = 0; s < 2; s++) {
        int pw, ph;
        ui_widget_rect(app.pane[s], NULL, NULL, &pw, &ph);
        ui_widget_move(app.label[s], 2, 0, pw > 4 ? pw - 4 : 1, LABEL_H);
        ui_widget_move(app.list[s], 0, LABEL_H, pw, ph > LABEL_H + 16 ? ph - LABEL_H : 16);
    }
}

static void layout(int w, int h)
{
    int sh = h - TB_H - STATUS_H;
    ui_widget_move(app.split, 0, TB_H, w, sh > 48 ? sh : 48);
    ui_widget_move(app.status, 4, h - STATUS_H + 3, w > 12 ? w - 8 : 4, 16);
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static void send_menu(void)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_CONNECT, WM_MOD_CTRL, 'k', "Connect..." },
        { 1, 0, M_DISCONNECT, 0, 0, "Disconnect" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, 0, M_UP, WM_MOD_ALT, WM_KEY_HID(0x52), "Up" },
        { 1, 0, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "FTP Help" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static bool build(void)
{
    ui_fileicons_upload();
    app.win = ui_window_new("FTP", WIN_W, WIN_H, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.b_connect = ui_button_new(app.win, 4, 3, 90, 24, "Connect...");
    app.b_disconnect = ui_button_new(app.win, 98, 3, 90, 24, "Disconnect");
    app.b_up = ui_button_new(app.win, 192, 3, 50, 24, "Up");
    app.b_refresh = ui_button_new(app.win, 246, 3, 70, 24, "Refresh");
    app.split = ui_split_new(app.win, 0, TB_H, WIN_W, WIN_H - TB_H - STATUS_H, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.win, 4, WIN_H - STATUS_H + 3, WIN_W - 8, 16, "");
    if (app.b_connect == NULL || app.b_disconnect == NULL || app.b_up == NULL || app.b_refresh == NULL
        || app.split == NULL || app.status == NULL)
        return false;
    ui_list_column cols[] = { { "Name", 0, UI_ALIGN_LEFT }, { "Size", 70, UI_ALIGN_RIGHT },
                              { "Modified", 120, UI_ALIGN_LEFT } };
    for (int s = 0; s < 2; s++) {
        app.pane[s] = ui_split_pane(app.split, s);
        app.label[s] = ui_label_new(app.pane[s], 2, 0, 100, LABEL_H, "");
        app.list[s] = ui_list_new(app.pane[s], 0, LABEL_H, 100, 100, UI_LIST_MULTI);
        if (app.label[s] == NULL || app.list[s] == NULL)
            return false;
        ui_list_set_icon_size(app.list[s], 16, 16);
        ui_list_set_columns(app.list[s], cols, 3);
        ui_on(app.list[s], UI_ACTIVATE, on_activate, (void *)(intptr_t)s);
    }
    ui_split_set_min(app.split, 120, 120);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.b_connect, UI_CLICKED, on_button, NULL);
    ui_on(app.b_disconnect, UI_CLICKED, on_button, NULL);
    ui_on(app.b_up, UI_CLICKED, on_button, NULL);
    ui_on(app.b_refresh, UI_CLICKED, on_button, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.win, UI_LOST, on_lost, NULL);
    ui_timer(1000, true, reap, NULL);
    send_menu();
    layout(WIN_W, WIN_H);
    on_split(NULL, 0, NULL, NULL);
    return true;
}

int main(int argc, char **argv)
{
    ftp_url_t url;
    if (argc > 2 || (argc == 2 && ftp_url_parse(argv[1], &url) != 0)) {
        fprintf(stderr, argc > 2 ? "usage: ftpwin [ftp://[user[:password]@]host[:port][/path]]\n"
                                 : "ftpwin: bad URL: %s\nusage: ftpwin [ftp://[user[:password]@]host[:port][/path]]\n",
                argv[1]);
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "ftpwin: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.watch_id = -1;
    if (!build()) {
        fprintf(stderr, "ftpwin: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    const char *home = getenv("HOME");
    load_local(home != NULL && home[0] == '/' ? home : "/");
    fill(REMOTE);
    say("Not connected");
    update_buttons();
    if (argc == 2) {
        fc_params p = { .port = url.port };
        snprintf(p.host, sizeof p.host, "%s", url.host);
        snprintf(p.user, sizeof p.user, "%s", url.user);
        snprintf(p.pass, sizeof p.pass, "%s", url.pass);
        if (strcmp(url.path, "/") != 0) {   // "/sub/" lists "/sub"; none or "/" lists the PWD
            snprintf(app.start_path, sizeof app.start_path, "%s", url.path);
            size_t n = strlen(app.start_path);
            while (n > 1 && app.start_path[n - 1] == '/')
                app.start_path[--n] = '\0';
        }
        bool go = true;
        if (p.user[0] != '\0' && p.pass[0] == '\0')
            go = fc_dialog(app.win, &p, true);
        if (go)
            begin_connect(&p);
    }
    ui_run();
    drop_job();
    ui_exit();
    ftp_entries_free(app.ent[LOCAL], app.nent[LOCAL]);
    ftp_entries_free(app.ent[REMOTE], app.nent[REMOTE]);
    return 0;
}
