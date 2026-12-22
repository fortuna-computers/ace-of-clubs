// ftpwin: the FTP client window (task 17.2c). Two panes: the local folder on the left, the
// server's on the right. The network runs in ftp_job's worker thread; this file is the UI.
//
//   ftpwin [ftp://[user[:password]@]host[:port][/path]]
#include <ace/config.h>
#include <ace/fs.h>
#include <dirent.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

#include "ftp_conn.h"
#include "ftp_marks.h"
#include "ftp_job.h"
#include "ftp_pane.h"
#include "ftp_queue.h"
#include "ftp_walk.h"
#include "ftp_url.h"
#include "fmt_util.h"
#include "open_util.h"
#include "bookmarks.h"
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
#define HELP_PAGE "user/apps/gui/ftpwin.md"

enum { M_CONNECT = 1, M_DISCONNECT, M_QUIT, M_REFRESH, M_STOP, M_UP, M_HELP, M_UPLOAD, M_DOWNLOAD, M_NEWDIR, M_RENAME, M_DELETE, M_BM_ADD, M_BM_ORG, M_BM_MORE,
       M_BM_FIRST = 100 };   // M_BM_FIRST + i: the i-th bookmark in the menu
enum { LOCAL, REMOTE };
enum { IDLE, CONNECTING, LISTING, TRANSFER, WALKING };
#define BUTTON_COL 32   // the Upload and Download buttons, left of the remote pane

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *b_connect, *b_disconnect, *b_up, *b_refresh;
    ui_widget *split, *pane[2], *label[2], *list[2], *status;
    ui_widget *b_put, *b_get;
    unsigned menu_mask;            // what send_menu last sent (it is sent again only on a change)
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

// The transfer queue and the batch being run (17.2c2).
static struct {
    fq *q;
    fq_item cur;
    bool has_cur;
    int fd;
    int64_t done, total;           // of the running file
    int64_t t_item, t_batch;       // ms
    int ok, failed, ops_ok;
    int64_t bytes_ok;
    bool any_down, any_up;
    char err[256], err_name[256];
    char summary[640];             // the status line after the batch
    bool keep_summary;             // the refresh that follows must not overwrite it
    int skipped, too_deep;         // links and folders the walks left out
} xf;

// A folder walk (17.2c3): download and delete list the server folder by folder; the folders still
// to visit are in w (depth-first), the answers become queue items.
static struct {
    fw *w;
    bool deleting;                 // else a download
    fw_dir cur;
    bool has_cur, cancelled;
    char **dirs;                   // deleting: the folders met, in order, removed after their files
    int ndirs, capdirs;
    int files;
    char name[256];                // the folder picked, for the status line
} wk;

static int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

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
            ui_list_set_icon(l, row, fp_is_folder(e) ? ui_fileicon_folder()
                                       : ui_fileicon_type(ui_file_kind_of(e->name, false)));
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

// Selected rows of a pane that stand for entries (not "..").
static int selected_entries(int side)
{
    int n = 0;
    for (int row = 0; row < ui_list_count(app.list[side]); row++)
        if (ui_list_is_selected(app.list[side], row) && ui_list_data(app.list[side], row) >= 0)
            n++;
    return n;
}

#define FLAG(id) ((mask >> (id)) & 1u ? 0 : WM_MENU_DISABLED)

static void send_menu(unsigned mask);

static void update_buttons(void)
{
    bool idle = app.connected && app.busy == IDLE;
    ui_widget_enable(app.b_disconnect, app.connected || app.busy == CONNECTING);
    ui_widget_enable(app.b_connect, app.busy == IDLE);
    ui_widget_set_text(app.b_refresh, app.busy != IDLE ? "Stop" : "Refresh");
    ui_widget_enable(app.b_put, idle && selected_entries(LOCAL) > 0);
    ui_widget_enable(app.b_get, idle && selected_entries(REMOTE) > 0);
    ui_window_set_title(app.win, "FTP");
    if (app.connected) {
        char t[300];
        snprintf(t, sizeof t, "%s - FTP", app.conn.host);
        ui_window_set_title(app.win, t);
    }
    // The menu: remote operations are greyed when there is nothing to act on.
    int rsel = selected_entries(REMOTE);
    unsigned mask = (idle ? 1u << M_NEWDIR : 0) | (idle && rsel == 1 ? 1u << M_RENAME : 0)
                    | (idle && rsel > 0 ? 1u << M_DELETE : 0) | (idle && selected_entries(LOCAL) > 0 ? 1u << M_UPLOAD : 0)
                    | (idle && rsel > 0 ? 1u << M_DOWNLOAD : 0)
                    | (app.connected && marks_usable() ? 1u << M_BM_ADD : 0);
    if (mask != app.menu_mask || app.menu_mask == ~0u) {
        app.menu_mask = mask;
        send_menu(mask);
    }
}

static void list_remote(const char *path);

// The running file's local end: close it and, for a download, remove the partial file.
static void xfer_close_file(bool remove_partial)
{
    if (!xf.has_cur)
        return;
    if (xf.fd >= 0)
        close(xf.fd);
    if (remove_partial && xf.cur.kind != FQ_UP)
        unlink(xf.cur.local);
    fq_item_free(&xf.cur);
    xf.has_cur = false;
}

// Forget the transfer (the connection is going away, or the program quits).
static void walk_reset(void)
{
    if (wk.has_cur)
        fw_dir_free(&wk.cur);
    wk.has_cur = false;
    fw_free(wk.w);
    wk.w = NULL;
    for (int i = 0; i < wk.ndirs; i++)
        free(wk.dirs[i]);
    wk.ndirs = 0;
    wk.cancelled = false;
}

static void xfer_abort(void)
{
    walk_reset();
    xfer_close_file(true);
    fq_clear(xf.q);
    fq_reset(xf.q);
}

static void drop_job(void)
{
    xfer_abort();
    if (app.watch_id >= 0)
        ui_unwatch_fd(app.watch_id);
    app.watch_id = -1;
    ftp_job_free(app.job);
    app.job = NULL;
    app.busy = IDLE;
}

static void list_remote(const char *path)
{
    if (app.busy == TRANSFER || app.busy == WALKING) {
        say("busy: transfer running");
        return;
    }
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
static void show_progress(void);
static void pump(void);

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

static void transfer_ended(const fj_msg *m, const char *text);
static void walk_listed(const fj_msg *m, const char *text, ftp_entry *e, int n);

static void on_msg(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    fj_msg m;
    if (read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        return;
    if (m.kind == FJ_PROGRESS) {
        if (app.busy == TRANSFER && xf.has_cur) {
            xf.done = m.done;
            if (m.total >= 0)
                xf.total = m.total;
            show_progress();
        }
        return;
    }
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
    } else if (was == TRANSFER) {
        transfer_ended(&m, text);
        ftp_entries_free(e, n);
        return;
    } else if (was == WALKING) {
        walk_listed(&m, text, e, n);
        return;
    } else if (was == LISTING) {
        if (m.kind == FJ_DONE) {
            snprintf(app.path[REMOTE], sizeof app.path[REMOTE], "%s", app.want);
            set_entries(REMOTE, e, n);
            e = NULL;
            fill(REMOTE);
            if (xf.keep_summary)
                say("%s", xf.summary);
            else
                say("%d items", n);
            xf.keep_summary = false;
            fprintf(stderr, "ftpwin: LIST %s: %d entries\n", app.want, n);
        } else if (m.kind == FJ_FAILED) {
            say("%s", text);
            xf.keep_summary = false;
            fprintf(stderr, "ftpwin: LIST %s: %s\n", app.want, text);
        } else {
            say("Stopped");
        }
    }
    ftp_entries_free(e, n);
    update_buttons();
}

// ---- Transfers and remote operations ---------------------------------------------------------

static const char *base_name(const char *path)
{
    const char *b = strrchr(path, '/');
    return b != NULL ? b + 1 : path;
}

static void size_text(int64_t n, char *out, size_t size)
{
    fmt_size((off_t)(n < 0 ? 0 : n), out, size);
}

static bool is_file_kind(fq_kind k) { return k == FQ_UP || k == FQ_DOWN || k == FQ_OPEN; }

static const char *log_verb(fq_kind k)
{
    static const char *const v[] = { "PUT", "GET", "MKD", "DELE", "RMD", "RENAME", "GET" };
    return v[k];
}

static void show_progress(void)
{
    if (!is_file_kind(xf.cur.kind)) {
        static const char *const v[] = { "", "", "Creating", "Deleting", "Removing", "Renaming" };
        say("%s %s (%d of %d)", v[xf.cur.kind], base_name(xf.cur.remote), fq_taken(xf.q), fq_added(xf.q));
        return;
    }
    char done[24], total[24], rate[24], pct[16] = "";
    int64_t ms = now_ms() - xf.t_item;
    size_text(xf.done, done, sizeof done);
    size_text(ms > 0 ? xf.done * 1000 / ms : 0, rate, sizeof rate);
    if (xf.total > 0) {
        size_text(xf.total, total, sizeof total);
        snprintf(pct, sizeof pct, "  %d%%", (int)(xf.done * 100 / xf.total));
    } else {
        snprintf(total, sizeof total, "?");
    }
    say("%s %s (%d of %d)  %s / %s%s  %s/s", xf.cur.kind != FQ_UP ? "Downloading" : "Uploading",
        base_name(xf.cur.remote), fq_taken(xf.q), fq_added(xf.q), done, total, pct, rate);
}

static void fail_item(const fq_item *it, const char *why)
{
    xf.failed++;
    snprintf(xf.err_name, sizeof xf.err_name, "%s", base_name(it->remote));
    snprintf(xf.err, sizeof xf.err, "%s", why);
    fprintf(stderr, "ftpwin: %s %s: %s\n", log_verb(it->kind), it->remote, why);
}

// Counts of a new batch of work.
static void batch_begin(void)
{
    fq_reset(xf.q);
    xf.ok = xf.failed = xf.ops_ok = 0;
    xf.bytes_ok = 0;
    xf.any_down = xf.any_up = false;
    xf.skipped = xf.too_deep = 0;
    xf.t_batch = now_ms();
}

// The queue is empty: the summary line, then the folders the work changed are read again.
static void finish_batch(void)
{
    char total[24], extra[80] = "", head[200];
    int64_t secs = (now_ms() - xf.t_batch + 500) / 1000;
    size_text(xf.bytes_ok, total, sizeof total);
    if (xf.skipped > 0)
        snprintf(extra, sizeof extra, ", %d link%s skipped", xf.skipped, xf.skipped == 1 ? "" : "s");
    if (xf.too_deep > 0)
        snprintf(extra + strlen(extra), sizeof extra - strlen(extra), ", %d folder%s too deep", xf.too_deep,
                 xf.too_deep == 1 ? "" : "s");
    if (xf.ok > 0 || xf.ops_ok == 0)
        snprintf(head, sizeof head, "%d file%s, %s in %d s", xf.ok, xf.ok == 1 ? "" : "s", total, (int)secs);
    else
        snprintf(head, sizeof head, "%d item%s done in %d s", xf.ops_ok, xf.ops_ok == 1 ? "" : "s", (int)secs);
    if (xf.failed == 0)
        snprintf(xf.summary, sizeof xf.summary, "%s%s", head, extra);
    else
        snprintf(xf.summary, sizeof xf.summary, "%d done, %d failed: %s: %s%s", xf.ok + xf.ops_ok, xf.failed,
                 xf.err_name, xf.err, extra);
    app.busy = IDLE;
    bool up = xf.any_up, down = xf.any_down;
    walk_reset();
    fq_reset(xf.q);
    if (down)
        load_local(app.path[LOCAL]);
    say("%s", xf.summary);
    if (up && app.connected) {
        xf.keep_summary = true;
        list_remote(app.path[REMOTE]);
    }
    update_buttons();
}

// Start the next queued item, or end the batch.
static void pump(void)
{
    fq_item it;
    while (fq_take(xf.q, &it)) {
        int fd = -1;
        fj_req r = { .a = it.remote, .b = NULL, .fd = -1 };
        switch (it.kind) {
        case FQ_UP:
        case FQ_DOWN:
        case FQ_OPEN:
            fd = it.kind != FQ_UP ? open(it.local, O_WRONLY | O_CREAT | O_TRUNC, 0644) : open(it.local, O_RDONLY);
            if (fd < 0) {
                fail_item(&it, strerror(errno));
                fq_item_free(&it);
                continue;
            }
            r.op = it.kind != FQ_UP ? FJ_GET : FJ_PUT;
            r.fd = fd;
            break;
        case FQ_MKDIR: r.op = FJ_MKDIR; break;
        case FQ_DELETE: r.op = FJ_DELETE; break;
        case FQ_RMDIR: r.op = FJ_RMDIR; break;
        case FQ_RENAME: r.op = FJ_RENAME; r.b = it.local; break;
        }
        if (ftp_job_submit(app.job, &r) != 0) {
            fail_item(&it, strerror(errno));
            if (fd >= 0)
                close(fd);
            fq_item_free(&it);
            continue;
        }
        xf.cur = it;
        xf.has_cur = true;
        xf.fd = fd;
        xf.done = 0;
        xf.total = it.size;
        xf.t_item = now_ms();
        app.busy = TRANSFER;
        show_progress();
        update_buttons();
        return;
    }
    finish_batch();
}

// Open a local file in the program File Manager would pick; the error shows in a box.
static void open_local(const char *path)
{
    const char *prog = NULL;
    int err = open_file(path, &prog);
    if (err == 0) {
        fprintf(stderr, "ftpwin: open %s: %s\n", path, prog != NULL ? prog : path);
        return;
    }
    char msg[PATH_MAX_LEN + 96];
    if (prog != NULL && strcmp(prog, path) != 0)
        snprintf(msg, sizeof msg, "Can't open %s: %s: %s", base_name(path), prog, strerror(err));
    else
        snprintf(msg, sizeof msg, "Can't open %s: %s", base_name(path), strerror(err));
    fprintf(stderr, "ftpwin: %s\n", msg);
    ui_message_box_run(app.win, "FTP", msg, UI_MB_OK | UI_MB_ERROR);
}

static void transfer_ended(const fj_msg *m, const char *text)
{
    fq_item cur = xf.cur;
    bool file = is_file_kind(cur.kind);
    bool exists = cur.kind == FQ_MKDIR && m->kind == FJ_FAILED && strncmp(text, "550", 3) == 0;   // a merge
    if (m->kind == FJ_DONE || exists) {
        int64_t bytes = m->done >= 0 ? m->done : xf.done;
        if (file) {
            xf.ok++;
            xf.bytes_ok += bytes;
            if (cur.kind == FQ_DOWN) xf.any_down = true; else if (cur.kind == FQ_UP) xf.any_up = true;
            fprintf(stderr, "ftpwin: %s %s: %lld bytes\n", log_verb(cur.kind), cur.remote, (long long)bytes);
        } else {
            xf.ops_ok++;
            xf.any_up = true;
            fprintf(stderr, "ftpwin: %s %s: ok\n", log_verb(cur.kind), cur.remote);
        }
        char opened[PATH_MAX_LEN] = "";
        if (cur.kind == FQ_OPEN)
            snprintf(opened, sizeof opened, "%s", cur.local);
        xfer_close_file(false);   // closes the file first: the program reads what was written
        pump();
        if (opened[0] != '\0')
            open_local(opened);
    } else if (m->kind == FJ_FAILED) {
        fail_item(&cur, text);
        xfer_close_file(true);
        pump();
    } else {   // Stop: the rest of the queue goes too
        xfer_close_file(true);
        fq_clear(xf.q);
        fq_reset(xf.q);
        walk_reset();
        app.busy = IDLE;
        if (xf.any_down)
            load_local(app.path[LOCAL]);
        if (xf.any_up && app.connected)
            list_remote(app.path[REMOTE]);
        say("Stopped");
        update_buttons();
    }
}

// ---- Folder walks

static int walk_dir_note(const char *remote)
{
    if (wk.ndirs == wk.capdirs) {
        int cap = wk.capdirs == 0 ? 16 : wk.capdirs * 2;
        char **v = realloc(wk.dirs, (size_t)cap * sizeof *v);
        if (v == NULL)
            return -1;
        wk.dirs = v;
        wk.capdirs = cap;
    }
    wk.dirs[wk.ndirs] = strdup(remote);
    if (wk.dirs[wk.ndirs] == NULL)
        return -1;
    wk.ndirs++;
    return 0;
}

// The overwrite question for one existing target: 1 queue it, 0 skip it, -1 stop asking.
static int ask_replace(const char *name)
{
    char q[PATH_MAX_LEN + 40];
    snprintf(q, sizeof q, "%s exists. Replace it?", name);
    int r = ui_message_box_run(app.win, "FTP", q, UI_MB_YES_NO_CANCEL | UI_MB_QUESTION);
    return r == UI_ID_YES ? 1 : r == UI_ID_NO ? 0 : -1;
}

static int walk_folder_down(void *ctx, const char *remote, const char *local)
{
    (void)ctx;
    (void)remote;
    if (mkdir(local, 0755) != 0 && errno != EEXIST) {
        say("%s: %s", local, strerror(errno));
        return -1;
    }
    return 0;
}

static int walk_file_down(void *ctx, const char *remote, const char *local, int64_t size)
{
    (void)ctx;
    struct stat st;
    wk.files++;
    if (stat(local, &st) == 0) {
        int r = ask_replace(base_name(local));
        if (r < 0)
            wk.cancelled = true;
        if (r <= 0)
            return r < 0 ? -1 : 0;
    }
    return fq_add(xf.q, FQ_DOWN, local, remote, size);
}

static int walk_folder_del(void *ctx, const char *remote, const char *local)
{
    (void)ctx;
    (void)local;
    return walk_dir_note(remote);
}

static int walk_file_del(void *ctx, const char *remote, const char *local, int64_t size)
{
    (void)ctx;
    (void)local;
    (void)size;
    wk.files++;
    return fq_add(xf.q, FQ_DELETE, "", remote, -1);
}

// All folders are listed: the queue is complete.
static void walk_done(void)
{
    xf.skipped += fw_skipped(wk.w);
    xf.too_deep += fw_too_deep(wk.w);
    if (wk.deleting)
        for (int i = wk.ndirs - 1; i >= 0; i--)   // the last met is the deepest: it goes first
            fq_add(xf.q, FQ_RMDIR, "", wk.dirs[i], -1);
    app.busy = IDLE;
    if (fq_pending(xf.q) > 0)
        pump();
    else
        finish_batch();
}

// List the next folder of the walk.
static void walk_next(void)
{
    if (wk.has_cur)
        fw_dir_free(&wk.cur);
    wk.has_cur = fw_pop(wk.w, &wk.cur) == 1;
    if (!wk.has_cur || wk.cancelled) {
        walk_done();
        return;
    }
    fj_req r = { .op = FJ_LIST, .a = wk.cur.remote, .fd = -1 };
    if (ftp_job_submit(app.job, &r) != 0) {
        say("%s", strerror(errno));
        walk_done();
        return;
    }
    snprintf(app.want, sizeof app.want, "%s", wk.cur.remote);
    app.busy = WALKING;
    say("Scanning %s... %d files", wk.name, wk.files);
    update_buttons();
}

static void walk_listed(const fj_msg *m, const char *text, ftp_entry *e, int n)
{
    if (m->kind == FJ_DONE) {
        static const fw_ops down = { walk_folder_down, walk_file_down };
        static const fw_ops del = { walk_folder_del, walk_file_del };
        fprintf(stderr, "ftpwin: LIST %s: %d entries\n", wk.cur.remote, n);
        fw_fold(wk.w, &wk.cur, e, n, wk.deleting ? &del : &down, NULL);
        ftp_entries_free(e, n);
        walk_next();
    } else if (m->kind == FJ_FAILED) {
        fprintf(stderr, "ftpwin: LIST %s: %s\n", wk.cur.remote, text);
        xf.failed++;
        snprintf(xf.err_name, sizeof xf.err_name, "%s", base_name(wk.cur.remote));
        snprintf(xf.err, sizeof xf.err, "%s", text);
        ftp_entries_free(e, n);
        walk_next();   // a folder that can't be listed is left out; the rest goes on
    } else {
        ftp_entries_free(e, n);
        fq_clear(xf.q);
        fq_reset(xf.q);
        walk_reset();
        app.busy = IDLE;
        say("Stopped");
        update_buttons();
    }
}

// Queue the files and folders under a local folder for upload: synchronous, the local side is
// read at once. The folders to make on the server are queue items before their files.
static int up_folder(void *ctx, const char *remote, const char *local)
{
    (void)ctx;
    (void)local;
    return fq_add(xf.q, FQ_MKDIR, "", remote, -1);
}

static int up_file(void *ctx, const char *remote, const char *local, int64_t size)
{
    (void)ctx;
    return fq_add(xf.q, FQ_UP, local, remote, size);
}

static void upload_tree(const char *remote_root, const char *local_root)
{
    static const fw_ops ops = { up_folder, up_file };
    fw *w = fw_new();
    if (w == NULL || fq_add(xf.q, FQ_MKDIR, "", remote_root, -1) != 0 || fw_push(w, remote_root, local_root, 1) != 0) {
        fw_free(w);
        say("Out of memory");
        return;
    }
    fw_dir d;
    while (fw_pop(w, &d) == 1) {
        ftp_entry *e;
        int n;
        if (fp_read_local(d.local, &e, &n) == 0) {   // closed again before the next folder: no fds pile up
            fw_fold(w, &d, e, n, &ops, NULL);
            ftp_entries_free(e, n);
        } else {
            xf.failed++;
            snprintf(xf.err_name, sizeof xf.err_name, "%s", base_name(d.local));
            snprintf(xf.err, sizeof xf.err, "%s", strerror(errno));
        }
        fw_dir_free(&d);
    }
    xf.skipped += fw_skipped(w);
    xf.too_deep += fw_too_deep(w);
    fw_free(w);
}

// A name in the remote pane's listing (the upload clash check: no round trip).
static bool remote_has(const char *name)
{
    for (int i = 0; i < app.nent[REMOTE]; i++)
        if (strcmp(app.ent[REMOTE][i].name, name) == 0)
            return true;
    return false;
}

static bool can_start(void)
{
    if (!app.connected || app.job == NULL)
        return false;
    if (app.busy != IDLE) {
        say(app.busy == TRANSFER || app.busy == WALKING ? "busy: transfer running"
                                                        : "busy: wait for the current request or press Stop");
        return false;
    }
    return true;
}

// After the work was queued (and maybe folders left to list): go.
static void start_work(void)
{
    if (wk.w != NULL && fw_pending(wk.w) > 0)
        walk_next();
    else if (fq_pending(xf.q) > 0)
        pump();
    else if (xf.failed > 0)
        finish_batch();
    else
        say("Nothing to do");
}

// Copy the selected rows of the source pane across, into target_dir of the other pane (NULL: its
// current folder). Existing target files ask Yes / No / Cancel.
static void start_transfer(fq_kind dir, const char *target_dir)
{
    int src = dir == FQ_UP ? LOCAL : REMOTE, dst = 1 - src;
    if (!can_start())
        return;
    if (target_dir == NULL)
        target_dir = app.path[dst];
    batch_begin();
    walk_reset();
    wk.deleting = false;
    wk.files = 0;
    bool cancelled = false, at_current = strcmp(target_dir, app.path[dst]) == 0;
    for (int row = 0; row < ui_list_count(app.list[src]) && !cancelled; row++) {
        if (!ui_list_is_selected(app.list[src], row))
            continue;
        intptr_t idx = ui_list_data(app.list[src], row);
        if (idx < 0)
            continue;
        const ftp_entry *e = &app.ent[src][idx];
        char local[PATH_MAX_LEN], remote[PATH_MAX_LEN], from[PATH_MAX_LEN];
        if (!fp_join(dir == FQ_UP ? app.path[LOCAL] : target_dir, e->name, local, sizeof local)
            || !fp_join(dir == FQ_UP ? target_dir : app.path[REMOTE], e->name, remote, sizeof remote)
            || !fp_join(app.path[LOCAL], e->name, from, sizeof from))
            continue;
        if (fp_is_folder(e)) {
            if (dir == FQ_UP) {
                upload_tree(remote, from);
            } else {   // download: the walk lists it, then queues the files
                if (mkdir(local, 0755) != 0 && errno != EEXIST) {
                    say("%s: %s", local, strerror(errno));
                    continue;
                }
                if (wk.w == NULL)
                    wk.w = fw_new();
                snprintf(wk.name, sizeof wk.name, "%s", e->name);
                if (wk.w == NULL || fw_push(wk.w, remote, local, 1) != 0)
                    say("Out of memory");
            }
            continue;
        }
        struct stat st;
        bool exists = dir == FQ_DOWN ? stat(local, &st) == 0 : at_current && remote_has(e->name);
        if (exists) {
            int r = ask_replace(e->name);
            if (r < 0)
                cancelled = true;
            if (r <= 0)
                continue;
        }
        if (fq_add(xf.q, dir, local, remote, e->size) != 0)
            say("Out of memory");
    }
    if (cancelled && fq_pending(xf.q) == 0 && (wk.w == NULL || fw_pending(wk.w) == 0))
        return;
    start_work();
}

static void start_delete(void)
{
    int n = selected_entries(REMOTE);
    if (!can_start() || n == 0)
        return;
    char q[64];
    snprintf(q, sizeof q, "Delete %d item%s?", n, n == 1 ? "" : "s");
    if (ui_message_box_run(app.win, "FTP", q, UI_MB_YES_NO | UI_MB_WARNING) != UI_ID_YES)
        return;
    batch_begin();
    walk_reset();
    wk.deleting = true;
    wk.files = 0;
    for (int row = 0; row < ui_list_count(app.list[REMOTE]); row++) {
        if (!ui_list_is_selected(app.list[REMOTE], row))
            continue;
        intptr_t idx = ui_list_data(app.list[REMOTE], row);
        if (idx < 0)
            continue;
        const ftp_entry *e = &app.ent[REMOTE][idx];
        char remote[PATH_MAX_LEN];
        if (!fp_join(app.path[REMOTE], e->name, remote, sizeof remote))
            continue;
        if (e->type == FTP_DIR) {
            if (wk.w == NULL)
                wk.w = fw_new();
            snprintf(wk.name, sizeof wk.name, "%s", e->name);
            if (wk.w == NULL || walk_dir_note(remote) != 0 || fw_push(wk.w, remote, "", 1) != 0)
                say("Out of memory");
        } else {
            fq_add(xf.q, FQ_DELETE, "", remote, -1);   // files and links
        }
    }
    start_work();
}

static void new_folder(void)
{
    char name[256] = "";
    if (!can_start()
        || ui_input_box_run(app.win, "New Folder", "Name of the new folder:", "", 0, name, sizeof name) != UI_ID_OK
        || name[0] == '\0')
        return;
    char remote[PATH_MAX_LEN];
    if (strchr(name, '/') != NULL || !fp_join(app.path[REMOTE], name, remote, sizeof remote)) {
        say("A folder name has no '/'");
        return;
    }
    batch_begin();
    walk_reset();
    fq_add(xf.q, FQ_MKDIR, "", remote, -1);
    pump();
}

static void rename_entry(void)
{
    if (!can_start() || selected_entries(REMOTE) != 1)
        return;
    int row = ui_list_selected(app.list[REMOTE]);
    intptr_t idx = row >= 0 ? ui_list_data(app.list[REMOTE], row) : -1;
    if (idx < 0)
        return;
    const char *old = app.ent[REMOTE][idx].name;
    char name[256];
    snprintf(name, sizeof name, "%s", old);
    if (ui_input_box_run(app.win, "Rename", "New name:", old, 0, name, sizeof name) != UI_ID_OK
        || name[0] == '\0' || strcmp(name, old) == 0)
        return;
    char from[PATH_MAX_LEN], to[PATH_MAX_LEN];
    if (strchr(name, '/') != NULL || !fp_join(app.path[REMOTE], old, from, sizeof from)
        || !fp_join(app.path[REMOTE], name, to, sizeof to)) {
        say("A name has no '/'");
        return;
    }
    batch_begin();
    walk_reset();
    fq_add(xf.q, FQ_RENAME, to, from, -1);
    pump();
}

// ---- Commands --------------------------------------------------------------------------------

// Starts a session from a URL (the argument or a bookmark): the login, then its folder.
static void open_url(const ftp_url_t *u)
{
    fc_params p = { .port = u->port };
    snprintf(p.host, sizeof p.host, "%s", u->host);
    snprintf(p.user, sizeof p.user, "%s", u->user);
    snprintf(p.pass, sizeof p.pass, "%s", u->pass);
    app.start_path[0] = '\0';
    if (strcmp(u->path, "/") != 0) {   // "/sub/" lists "/sub"; none or "/" lists the PWD
        snprintf(app.start_path, sizeof app.start_path, "%s", u->path);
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

// A bookmark picked in the menu or in Organize.
static void open_bookmark(int i)
{
    const char *text = marks_url(i);
    ftp_url_t u;
    if (text == NULL)
        return;
    if (ftp_url_parse(text, &u) != 0) {
        char msg[1100];
        char shown[1024];
        snprintf(msg, sizeof msg, "Bad bookmark: %s", bm_url_display(text, shown, sizeof shown));
        ui_message_box_run(app.win, "Bookmarks", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    if (app.busy != IDLE) {
        say(app.busy == TRANSFER || app.busy == WALKING ? "busy: transfer running"
                                                        : "busy: wait for the current request or press Stop");
        return;
    }
    if (app.connected && strcasecmp(u.host, app.conn.host) == 0 && u.port == app.conn.port
        && strcmp(u.user, app.conn.user) == 0) {
        char path[sizeof u.path];
        snprintf(path, sizeof path, "%s", u.path);
        size_t n = strlen(path);
        while (n > 1 && path[n - 1] == '/')
            path[--n] = '\0';
        list_remote(path);
        return;
    }
    if (app.connected)
        disconnect();
    open_url(&u);
}

static void add_bookmark(void)
{
    if (!app.connected || !marks_usable())
        return;
    ftp_url_t u = { .port = app.conn.port, .dir = true };
    snprintf(u.host, sizeof u.host, "%s", app.conn.host);
    snprintf(u.user, sizeof u.user, "%s", app.conn.user);
    if (u.user[0] != '\0')
        snprintf(u.pass, sizeof u.pass, "%s", app.conn.pass);   // the bookmark keeps it (17.2i)
    const char *dir = app.path[REMOTE][0] != '\0' ? app.path[REMOTE] : "/";
    if (strlen(dir) >= sizeof u.path) {
        ui_message_box_run(app.win, "Bookmarks", "Can't bookmark: the folder's path is too long",
                           UI_MB_OK | UI_MB_ERROR);
        return;
    }
    strcpy(u.path, dir);
    marks_add(app.win, &u);
    app.menu_mask = ~0u;   // the menu changed: send it again
    update_buttons();
}

static void organize_bookmarks(void)
{
    int pick = marks_organize(app.win);
    app.menu_mask = ~0u;
    update_buttons();
    if (pick >= 0)
        open_bookmark(pick);
}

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

// ---- Opening files (17.2h2)

// Temp folder for remote files, chosen at each open since the RAM drive can come and go.
static const char *temp_base(void)
{
    struct stat st;
    return stat("/tmp", &st) == 0 && S_ISDIR(st.st_mode) ? "/tmp" : "/sd/tmp";
}

static void remove_temp_files(const char *dir)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        char p[PATH_MAX_LEN];
        struct stat st;
        if (!fp_join(dir, de->d_name, p, sizeof p) || stat(p, &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        if (unlink(p) != 0)
            fprintf(stderr, "ftpwin: %s: %s\n", p, strerror(errno));
    }
    closedir(d);
}

// Bytes free on the drive that holds base ("/tmp" or "/sd"); INT64_MAX when unknown.
static int64_t free_on(const char *base)
{
    ace_mount_t m[8];
    int n = ace_fs_mounts(m, 8);
    for (int i = 0; i < n; i++)
        if (strcmp(m[i].path, base) == 0 || (strcmp(base, "/sd/tmp") == 0 && strcmp(m[i].path, "/sd") == 0))
            return (int64_t)m[i].free;
    return INT64_MAX;
}

static void open_remote(const ftp_entry *e)
{
    if (app.busy != IDLE) {
        say("Busy: wait or press Stop");
        return;
    }
    const char *base = temp_base();
    char dir[PATH_MAX_LEN], local[PATH_MAX_LEN], remote[PATH_MAX_LEN], t[24], msg[PATH_MAX_LEN + 128];
    if (!fp_join(app.path[REMOTE], e->name, remote, sizeof remote))
        return;
    snprintf(dir, sizeof dir, "%s/ftpwin", base);
    if (!fp_join(dir, e->name, local, sizeof local)) {
        say("Name too long: %s", e->name);
        return;
    }
    size_text(e->size, t, sizeof t);
    fp_open_rule rule = fp_open_check(e->size, free_on(base));
    if (rule == FP_OPEN_NO_ROOM) {
        char fr[24];
        size_text(free_on(base), fr, sizeof fr);
        snprintf(msg, sizeof msg, "%s (%s) doesn't fit in %s (%s free). Use < Download to copy it elsewhere.",
                 e->name, t, strcmp(base, "/tmp") == 0 ? "/tmp" : "/sd", fr);
        ui_message_box_run(app.win, "FTP", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    if (rule == FP_OPEN_ASK) {
        snprintf(msg, sizeof msg, "Download %s (%s) to open it?", e->name, t);
        if (ui_message_box_run(app.win, "FTP", msg, UI_MB_YES_NO | UI_MB_QUESTION) != UI_ID_YES)
            return;
    }
    if (strcmp(base, "/sd/tmp") == 0)
        mkdir("/sd/tmp", 0755);
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
        say("%s: %s", dir, strerror(errno));
        return;
    }
    batch_begin();
    walk_reset();
    wk.deleting = false;
    if (fq_add(xf.q, FQ_OPEN, local, remote, e->size) != 0) {
        say("Out of memory");
        return;
    }
    start_work();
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
    if (!fp_join(app.path[side], e->name, path, sizeof path))
        return;
    if (!fp_is_folder(e)) {
        if (side == LOCAL)
            open_local(path);
        else
            open_remote(e);
        return;
    }
    if (side == LOCAL)
        load_local(path);
    else
        list_remote(path);
}

static void request_quit(void)
{
    if ((app.busy == TRANSFER || app.busy == WALKING)
        && ui_message_box_run(app.win, "FTP", "A transfer is running. Stop it and quit?",
                              UI_MB_YES_NO | UI_MB_QUESTION) != UI_ID_YES)
        return;
    ui_quit();
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    request_quit();
}

static void on_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    update_buttons();
}

// ---- Drag and drop and the remote list's context menu

// The folder a drop on side (a list) at the pointer would go to, "" when the pane's own folder.
static bool drop_folder(int side, ui_widget *w, const ui_drag *d, char *out, size_t size, int *row)
{
    *row = ui_list_row_at(w, d->x, d->y);
    out[0] = '\0';
    if (*row < 0)
        return false;
    intptr_t idx = ui_list_data(w, *row);
    if (idx < 0 || !fp_is_folder(&app.ent[side][idx]))
        return false;
    return fp_join(app.path[side], app.ent[side][idx].name, out, size);
}

static void on_drag_begin(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    ui_drag *d = arg;
    int side = (int)(intptr_t)user;
    if (!app.connected || app.busy != IDLE)
        return;
    for (int row = 0; row < ui_list_count(w); row++)
        if (ui_list_is_selected(w, row) && ui_list_data(w, row) < 0)
            return;   // ".." is not draggable
    d->accept = selected_entries(side) > 0;
}

static void on_drag_over(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    ui_drag *d = arg;
    int side = (int)(intptr_t)user;
    char dir[PATH_MAX_LEN];
    int row;
    d->effect = UI_DROP_NONE;
    ui_list_set_drop_row(app.list[1 - side], -1);
    if (d->source == app.list[1 - side] && app.connected && app.busy == IDLE)
        d->effect = UI_DROP_COPY;   // always a copy: there is no move across the link
    ui_list_set_drop_row(w, d->effect != UI_DROP_NONE && drop_folder(side, w, d, dir, sizeof dir, &row) ? row : -1);
}

static void on_drop(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    ui_drag *d = arg;
    int side = (int)(intptr_t)user;
    char dir[PATH_MAX_LEN];
    int row;
    if (d->effect == UI_DROP_NONE)
        return;
    bool into = drop_folder(side, w, d, dir, sizeof dir, &row);
    start_transfer(side == REMOTE ? FQ_UP : FQ_DOWN, into ? dir : NULL);
}

static void on_drag_end(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ui_list_set_drop_row(app.list[LOCAL], -1);
    ui_list_set_drop_row(app.list[REMOTE], -1);
}

static void on_context(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_context *c = arg;
    unsigned mask = app.menu_mask;
    const wm_menu_item items[] = {
        { 0, FLAG(M_NEWDIR), M_NEWDIR, 0, 0, "New Folder" },
        { 0, FLAG(M_RENAME), M_RENAME, 0, 0, "Rename" },
        { 0, FLAG(M_DELETE), M_DELETE, 0, 0, "Delete" },
    };
    ui_popup_menu(w, c->x, c->y, items, sizeof items / sizeof items[0]);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_CONNECT: connect_dialog(); break;
    case M_DISCONNECT: disconnect(); break;
    case M_QUIT: request_quit(); break;
    case M_REFRESH: refresh(); break;
    case M_STOP: stop(); break;
    case M_UP: go_up(focused_side()); break;
    case M_UPLOAD: start_transfer(FQ_UP, NULL); break;
    case M_DOWNLOAD: start_transfer(FQ_DOWN, NULL); break;
    case M_NEWDIR: new_folder(); break;
    case M_RENAME: rename_entry(); break;
    case M_DELETE: start_delete(); break;
    case M_HELP: help(); break;
    case M_BM_ADD: add_bookmark(); break;
    case M_BM_ORG: case M_BM_MORE: organize_bookmarks(); break;
    default:
        if (*(int *)arg >= M_BM_FIRST)
            open_bookmark(*(int *)arg - M_BM_FIRST);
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
    else if (w == app.b_put) start_transfer(FQ_UP, NULL);
    else if (w == app.b_get) start_transfer(FQ_DOWN, NULL);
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
        int x0 = s == REMOTE ? BUTTON_COL + 4 : 0;   // the remote pane has the transfer buttons at its left
        ui_widget_move(app.label[s], x0 + 2, 0, pw > x0 + 4 ? pw - x0 - 4 : 1, LABEL_H);
        ui_widget_move(app.list[s], x0, LABEL_H, pw > x0 ? pw - x0 : 1, ph > LABEL_H + 16 ? ph - LABEL_H : 16);
        if (s == REMOTE) {
            int my = LABEL_H + (ph - LABEL_H) / 2 - 30;
            ui_widget_move(app.b_put, 0, my > 0 ? my : 0, BUTTON_COL, 26);
            ui_widget_move(app.b_get, 0, (my > 0 ? my : 0) + 32, BUTTON_COL, 26);
        }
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

static void send_menu(unsigned mask)
{
    const unsigned CS = WM_MOD_CTRL | WM_MOD_SHIFT;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_CONNECT, WM_MOD_CTRL, 'k', "Connect..." },
        { 1, 0, M_DISCONNECT, 0, 0, "Disconnect" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, FLAG(M_NEWDIR), M_NEWDIR, CS, 'n', "New Folder" },
        { 1, FLAG(M_RENAME), M_RENAME, 0, WM_KEY_HID(0x3B), "Rename" },
        { 1, FLAG(M_DELETE), M_DELETE, 0, WM_KEY_HID(0x4C), "Delete" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, 0, M_UP, WM_MOD_ALT, WM_KEY_HID(0x52), "Up" },
        { 0, 0, 0, 0, 0, "Transfer" },
        { 1, FLAG(M_UPLOAD), M_UPLOAD, WM_MOD_CTRL, 'u', "Upload" },
        { 1, FLAG(M_DOWNLOAD), M_DOWNLOAD, WM_MOD_CTRL, 'd', "Download" },
        { 1, 0, M_STOP, 0, WM_KEY_HID(HID_ESC), "Stop" },
    };
    const wm_menu_item bm_fixed[] = {
        { 0, 0, 0, 0, 0, "Bookmarks" },
        { 1, marks_usable() ? FLAG(M_BM_ADD) : WM_MENU_DISABLED, M_BM_ADD, WM_MOD_CTRL, 'b', "Add Bookmark" },
        { 1, marks_usable() ? 0 : WM_MENU_DISABLED, M_BM_ORG, 0, 0, "Organize Bookmarks..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
    };
    const wm_menu_item help[] = {
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "FTP Help" },
    };
    enum { NF = sizeof items / sizeof items[0], NB = sizeof bm_fixed / sizeof bm_fixed[0], NH = sizeof help / sizeof help[0] };
    wm_menu_item all[NF + NB + MARKS_MENU_MAX + 1 + NH];
    int n = 0;
    memcpy(all, items, sizeof items);
    n = NF;
    memcpy(all + n, bm_fixed, sizeof bm_fixed);
    n += NB;
    n += marks_menu_items(all + n, M_BM_FIRST, M_BM_MORE);
    memcpy(all + n, help, sizeof help);
    n += NH;
    ui_window_set_menu(app.win, all, n);
}

static bool build(void)
{
    ui_fileicons_upload();
    int w = WIN_W, h = WIN_H;
    const wm_info *scr = wm_screen();
    if (scr != NULL) {
        if (w > scr->width - 16)
            w = scr->width - 16;
        if (h > scr->height - 64)
            h = scr->height - 64;
    }
    app.win = ui_window_new("FTP", w, h, UI_RESIZABLE);
    if (app.win == NULL)
        return false;
    app.b_connect = ui_button_new(app.win, 4, 3, 90, 24, "Connect...");
    app.b_disconnect = ui_button_new(app.win, 98, 3, 90, 24, "Disconnect");
    app.b_up = ui_button_new(app.win, 192, 3, 50, 24, "Up");
    app.b_refresh = ui_button_new(app.win, 246, 3, 70, 24, "Refresh");
    app.split = ui_split_new(app.win, 0, TB_H, w, h - TB_H - STATUS_H, UI_SPLIT_LEFT_RIGHT);
    app.status = ui_label_new(app.win, 4, h - STATUS_H + 3, w - 8, 16, "");
    if (app.b_connect == NULL || app.b_disconnect == NULL || app.b_up == NULL || app.b_refresh == NULL
        || app.split == NULL || app.status == NULL)
        return false;
    ui_list_column cols[] = { { "Name", 0, UI_ALIGN_LEFT }, { "Size", 70, UI_ALIGN_RIGHT } };
    for (int s = 0; s < 2; s++) {
        app.pane[s] = ui_split_pane(app.split, s);
        app.label[s] = ui_label_new(app.pane[s], 2, 0, 100, LABEL_H, "");
        app.list[s] = ui_list_new(app.pane[s], 0, LABEL_H, 100, 100, UI_LIST_MULTI);
        if (app.label[s] == NULL || app.list[s] == NULL)
            return false;
        ui_list_set_icon_size(app.list[s], 16, 16);
        ui_list_set_columns(app.list[s], cols, 2);
        ui_on(app.list[s], UI_ACTIVATE, on_activate, (void *)(intptr_t)s);
        ui_on(app.list[s], UI_CHANGED, on_changed, NULL);
        ui_on(app.list[s], UI_DRAG_BEGIN, on_drag_begin, (void *)(intptr_t)s);
        ui_on(app.list[s], UI_DRAG_OVER, on_drag_over, (void *)(intptr_t)s);
        ui_on(app.list[s], UI_DROP, on_drop, (void *)(intptr_t)s);
        ui_on(app.list[s], UI_DRAG_END, on_drag_end, NULL);
    }
    app.b_put = ui_button_new(app.pane[REMOTE], 0, 0, BUTTON_COL, 26, ">");
    app.b_get = ui_button_new(app.pane[REMOTE], 0, 0, BUTTON_COL, 26, "<");
    if (app.b_put == NULL || app.b_get == NULL)
        return false;
    ui_on(app.list[REMOTE], UI_CONTEXT, on_context, NULL);
    ui_on(app.list[REMOTE], UI_MENU, on_menu, NULL);
    ui_on(app.b_put, UI_CLICKED, on_button, NULL);
    ui_on(app.b_get, UI_CLICKED, on_button, NULL);
    ui_split_set_min(app.split, 120, 120);
    ui_on(app.split, UI_SPLIT_LAYOUT, on_split, NULL);
    ui_on(app.b_connect, UI_CLICKED, on_button, NULL);
    ui_on(app.b_disconnect, UI_CLICKED, on_button, NULL);
    ui_on(app.b_up, UI_CLICKED, on_button, NULL);
    ui_on(app.b_refresh, UI_CLICKED, on_button, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.win, UI_CLOSE, on_close, NULL);
    ui_on(app.win, UI_LOST, on_lost, NULL);
    ui_timer(1000, true, reap, NULL);
    app.menu_mask = ~0u;
    layout(w, h);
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
    remove_temp_files("/tmp/ftpwin");
    remove_temp_files("/sd/tmp/ftpwin");
    xf.q = fq_new();
    if (xf.q == NULL) {
        fprintf(stderr, "ftpwin: out of memory\n");
        ui_exit();
        return 1;
    }
    if (!build()) {
        fprintf(stderr, "ftpwin: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    const char *home = getenv("HOME");
    marks_load();
    load_local(home != NULL && home[0] == '/' ? home : "/");
    fill(REMOTE);
    say("Not connected");
    update_buttons();
    if (argc == 2)
        open_url(&url);
    ui_run();
    drop_job();   // also removes a partial download
    fq_free(xf.q);
    ui_exit();
    ftp_entries_free(app.ent[LOCAL], app.nent[LOCAL]);
    ftp_entries_free(app.ent[REMOTE], app.nent[REMOTE]);
    return 0;
}
