// mail: the e-mail client (tasks 17.4c1-c2): window, Options dialog, folders, message list,
// reading (HTML or text, pictures of the message and from the web, attachments).
// Actions (flags, archive, move, delete: 17.4c3); composing: 17.4c4 (mail_compose.c, mail_reply.c).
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

#include "body.h"
#include "cache.h"
#include "http_fetch.h"
#include "image.h"
#include "mail_compose.h"
#include "mail_conf.h"
#include "mail_folders.h"
#include "mail_move.h"
#include "mail_net.h"
#include "mail_options.h"
#include "mail_reply.h"
#include "mail_draft.h"
#include "ui.h"
#include "ui_view.h"

#define WIN_W 620
#define WIN_H 400
#define TREE_W 150
#define LIST_H 150
#define HID_F5 0x3E
#define HID_DELETE 0x4C
#define CACHE_ROOT "/sd/var/mail"
#define MAX_DEPTH 16

#define FETCH_MAX (1024 * 1024)       // bytes of one picture from the web
#define SAVE_TICK_MS 500
#define IMG_PENDING_MAX 24

enum { M_REFRESH = 1, M_OPTIONS, M_QUIT, M_MORE, M_HTML, M_STOP, M_UNREAD, M_FLAG, M_ARCHIVE, M_MOVE, M_DELETE, M_NEW, M_REPLY, M_REPLY_ALL, M_FORWARD, M_THEME, M_SAVE0 = 100 };

#define QUOTE_MAX (48 * 1024)         // bytes of the original that a reply or forward carries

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
    unsigned gen;                   // counts the messages shown: late answers for another one are dropped
    mime_part_t *root;              // its structure (for the pictures that name a part by cid:)
    char *hdr;                      // its header block, raw (for Reply and Forward)
    size_t hdr_len;
    char *text;                     // its text as UTF-8 (HTML: tags dropped), NULL: none
    body_att_t atts[BODY_ATT_MAX];  // its attachments
    size_t natts;
    bool allow_remote;              // pictures from the web are loaded for this message
    int img_w, img_h;               // the box the view asked pictures for
    long long load_t0;              // when the HTML page went to ui_view_load_html (for the log)
    size_t load_len;                // and its size
    http_fetcher *fetch;            // pictures from the web, created at the first one
    int fetch_fd, fetch_watch;
    bool saving;                    // a SAVE job is out
    char save_name[260];
    int save_timer;
    int busy;                       // jobs submitted and not yet answered
    int timer;                      // the periodic check, 0: none
    bool more_left;                 // older messages may exist (until a MORE says no)
} app;

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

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

static uint32_t selected_uid(void);
static const cache_msg_t *cached(uint32_t uid);

// The folder Archive moves to, -1: the server has none.
static int archive_folder(void)
{
    return folders_find_role(app.folders, app.nfolders, FR_ARCHIVE);
}

// The Drafts folder's index, -1: the server has none.
static int drafts_folder(void)
{
    return folders_find_role(app.folders, app.nfolders, FR_DRAFTS);
}

static void send_menu(void)
{
    static char labels[BODY_ATT_MAX][64];
    wm_menu_item items[32 + BODY_ATT_MAX] = {
        { 0, 0, 0, 0, 0, "Mail" },
        { 1, 0, M_REFRESH, 0, WM_KEY_HID(HID_F5), "Refresh" },
        { 1, 0, M_OPTIONS, 0, 0, "Options..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_QUIT, WM_MOD_CTRL, 'q', "Quit" },
        { 0, 0, 0, 0, 0, "Message" },
        { 1, 0, M_NEW, WM_MOD_CTRL, 'n', "New message" },
        { 1, app.more_left && app.cache.n > 0 ? 0 : WM_MENU_DISABLED, M_MORE, 0, 0, "Load older messages" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
    };
    size_t n = 9;
    uint32_t sel = app.cur >= 0 ? selected_uid() : 0;
    const cache_msg_t *m = sel != 0 ? cached(sel) : NULL;
    int off = m == NULL ? WM_MENU_DISABLED : 0;
    int arch = archive_folder();
    bool can_archive = m != NULL && arch >= 0 && arch != app.cur;
    int rdy = m != NULL && app.hdr != NULL && app.shown == sel ? 0 : WM_MENU_DISABLED;
    items[n++] = (wm_menu_item){ 1, rdy, M_REPLY, WM_MOD_CTRL, 'r', "Reply" };
    items[n++] = (wm_menu_item){ 1, rdy, M_REPLY_ALL, WM_MOD_CTRL | WM_MOD_SHIFT, 'R', "Reply all" };
    items[n++] = (wm_menu_item){ 1, rdy, M_FORWARD, WM_MOD_CTRL | WM_MOD_SHIFT, 'F', "Forward" };
    items[n++] = (wm_menu_item){ 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL };
    items[n++] = (wm_menu_item){ 1, off, M_UNREAD, WM_MOD_CTRL, 'u',
                                 m != NULL && !(m->flags & IMAP_F_SEEN) ? "Mark read" : "Mark unread" };
    items[n++] = (wm_menu_item){ 1, off, M_FLAG, WM_MOD_CTRL, 'l',
                                 m != NULL && (m->flags & IMAP_F_FLAGGED) ? "Remove flag" : "Flag" };
    items[n++] = (wm_menu_item){ 1, can_archive ? 0 : WM_MENU_DISABLED, M_ARCHIVE, 0, 'a',
                                 arch < 0 && app.nfolders > 0 ? "Archive (no archive folder)" : "Archive" };
    items[n++] = (wm_menu_item){ 1, off, M_MOVE, WM_MOD_CTRL, 'm', "Move to..." };
    items[n++] = (wm_menu_item){ 1, off, M_DELETE, 0, WM_KEY_HID(HID_DELETE), "Delete" };
    items[n++] = (wm_menu_item){ 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL };
    if (app.natts == 0)
        items[n++] = (wm_menu_item){ 1, WM_MENU_DISABLED, M_SAVE0, 0, 0, "Save attachment..." };
    for (size_t i = 0; i < app.natts; i++) {
        snprintf(labels[i], sizeof labels[i], "Save %.40s...", app.atts[i].name);
        items[n++] = (wm_menu_item){ 1, app.saving ? WM_MENU_DISABLED : 0, (int)(M_SAVE0 + i), 0, 0, labels[i] };
    }
    items[n++] = (wm_menu_item){ 1, app.saving ? 0 : WM_MENU_DISABLED, M_STOP, 0, 0, "Stop saving" };
    items[n++] = (wm_menu_item){ 0, 0, 0, 0, 0, "View" };
    items[n++] = (wm_menu_item){ 1, app.conf.html ? WM_MENU_CHECKED : 0, M_HTML, 0, 0, "Prefer HTML" };
    items[n++] = (wm_menu_item){ 1, 0, M_THEME, 0, 0, "Theme..." };
    ui_window_set_menu(app.win, items, n);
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

static bool submit(const net_job_t *j, const char *status);

// ---- The reading pane ----------------------------------------------------------------------

static void view_text(const char *md)
{
    ui_view_set_markdown(app.view, md, strlen(md));
}

// Empties the pane and forgets the open message; answers still on their way for it are dropped.
static void clear_message(void)
{
    app.shown = 0;
    app.gen++;
    net_set_generation(app.gen);
    if (app.fetch != NULL)
        http_fetch_clear(app.fetch);
    imap_part_free(app.root);
    app.root = NULL;
    free(app.hdr);
    free(app.text);
    app.hdr = app.text = NULL;
    app.hdr_len = 0;
    app.natts = 0;
    app.allow_remote = false;
    view_text("");
    send_menu();
}

static const cache_msg_t *cached(uint32_t uid)
{
    for (size_t i = 0; i < app.cache.n; i++)
        if (app.cache.msg[i].uid == uid)
            return &app.cache.msg[i];
    return NULL;
}

// Asks for the message uid; the pane shows it when the BODY job answers.
static void show_message(uint32_t uid)
{
    const cache_msg_t *m = cached(uid);
    clear_message();
    if (m == NULL || app.cur < 0)
        return;
    app.shown = uid;
    app.allow_remote = app.conf.remote_images;
    net_job_t j = { .kind = NJ_BODY, .uid = uid, .prefer_html = app.conf.html,
                    .mark_seen = app.conf.mark_read && !(m->flags & IMAP_F_SEEN) };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    // The pane says so until show_body or message_failed replaces it; a refused job leaves it blank.
    if (submit(&j, "Reading the message..."))
        view_text("*Loading...*");
}

// ---- Jobs ----------------------------------------------------------------------------------

// False when the network thread is busy (the job was not queued).
static bool submit(const net_job_t *j, const char *status)
{
    if (net_submit(j) < 0) {
        say("Busy: try again in a moment.");
        return false;
    }
    app.busy++;
    say(status);
    return true;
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
    cache_free(&app.cache);
    if (cache_path(app.cache_file, sizeof app.cache_file, CACHE_ROOT, app.conf.user, app.folders[idx].raw) == 0)
        cache_load(app.cache_file, &app.cache);
    else
        app.cache_file[0] = '\0';
    app.more_left = app.cache.n > 0 && app.cache.msg[0].uid > 1;
    fill_list();
    clear_message();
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

// ---- Reading: the message, its pictures and attachments -------------------------------------

static void message_failed(const net_result_t *r)
{
    view_text("");
    error_status(r);
}

// The BODY job answered: show the message. The text part comes as sent; an HTML part goes to
// the view with only its transfer encoding undone (the view reads the charset), behind a
// header block that is pure ASCII so that the page's charset does not matter.
static void show_body(net_result_t *r)
{
    if (r->err != 0) {
        message_failed(r);
        return;
    }
    imap_part_free(app.root);
    app.root = r->root;         // r->shown points into it
    r->root = NULL;
    app.natts = body_attachments(app.root, r->shown, app.atts, BODY_ATT_MAX);
    const char *hdr = r->hdr != NULL ? r->hdr : "";
    const char *raw = r->raw != NULL ? r->raw : "";
    free(app.hdr);
    free(app.text);
    app.hdr = malloc(r->hdr_len + 1);
    if (app.hdr != NULL) {
        memcpy(app.hdr, hdr, r->hdr_len);
        app.hdr[r->hdr_len] = '\0';
        app.hdr_len = r->hdr_len;
    }
    app.text = r->shown != NULL ? body_text(r->shown, raw, r->raw_len) : NULL;
    bool html = r->shown != NULL && strcmp(r->shown->subtype, "html") == 0;
    int rc = -1;
    if (html) {
        size_t n = 0;
        uint8_t *bin = body_transfer_decode(r->shown, raw, r->raw_len, &n);
        if (bin != NULL) {
            bool bar = !app.allow_remote && body_has_remote_images((const char *)bin, n);
            char *head = body_html_head(hdr, r->hdr_len, app.atts, app.natts, bar);
            size_t hl = head != NULL ? strlen(head) : 0;
            char *page = head != NULL ? malloc(hl + n + 1) : NULL;
            if (page != NULL) {
                memcpy(page, head, hl);
                memcpy(page + hl, bin, n);
                const char *cs = r->shown->charset[0] != '\0' ? r->shown->charset : NULL;
                // Laid out on the view's worker: a big newsletter takes seconds (UI_LOADED ends it).
                app.load_t0 = now_ms();
                app.load_len = hl + n;
                rc = ui_view_load_html(app.view, page, hl + n, cs);
                free(page);
            }
            free(head);
            free(bin);
        }
    } else {
        const char *text = r->shown == NULL ? "(This message has no text to show.)" : app.text;
        char *md = text != NULL ? body_render(hdr, r->hdr_len, app.atts, app.natts, text) : NULL;
        if (md != NULL)
            rc = ui_view_set_markdown(app.view, md, strlen(md));
        free(md);
    }
    if (rc < 0) {
        char t[120];
        snprintf(t, sizeof t, "Can't show the message: %s", strerror(errno));
        view_text("");
        say(t);
    } else {
        say("");
    }
    if (r->seen_set) {
        const cache_msg_t *m = cached(r->uid);
        if (m != NULL) {
            cache_set_flags(&app.cache, r->uid, m->flags | IMAP_F_SEEN);
            save_cache();
            refill_keep_selection();
        }
    }
    send_menu();
}

// The HTML page asked in show_body is shown, or could not be.
static void on_loaded(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    int err = *(int *)arg;
    if (err != 0) {
        char t[120];
        snprintf(t, sizeof t, "Can't show the message: %s", strerror(err));
        view_text("");
        say(t);
        return;
    }
    fprintf(stderr, "mail: view %zu KB html in %lld ms\n", app.load_len / 1024, now_ms() - app.load_t0);
}

// A picture of the message (job or web): convert it to fit the box the view gave and hand it over.
static void give_image(int index, const void *data, size_t n)
{
    void *fvb = NULL;
    size_t fvb_n = 0;
    if (img_convert(data, n, app.img_w, app.img_h, ui_color(UI_COLOR_FIELD), IMG_DITHER_FS, &fvb, &fvb_n, NULL,
                    NULL) < 0) {
        fprintf(stderr, "mail: image %d: can't decode it: %s\n", index, strerror(errno));
        ui_view_image_failed(app.view, index);
        return;
    }
    if (ui_view_set_image(app.view, index, fvb, fvb_n) < 0) {
        fprintf(stderr, "mail: image %d: can't show it: %s\n", index, strerror(errno));
        ui_view_image_failed(app.view, index);
    }
    free(fvb);
}

static void show_part(const net_result_t *r)
{
    if (r->gen != app.gen)
        return;
    if (r->err != 0) {
        fprintf(stderr, "mail: image %d: %s\n", r->tag, r->msg);
        ui_view_image_failed(app.view, r->tag);
        return;
    }
    give_image(r->tag, r->raw, r->raw_len);
}

static void on_fetch(int fd, short revents, void *user)
{
    (void)fd; (void)revents; (void)user;
    http_fetch_result r;
    while (app.fetch != NULL && http_fetch_next(app.fetch, &r) == 1) {
        if (r.status == 200 && r.body != NULL && !r.truncated) {
            give_image(r.tag, r.body, r.len);
        } else {
            fprintf(stderr, "mail: image %d: %s\n", r.tag, r.err[0] != '\0' ? r.err : r.truncated ? "over 1 MB" : "HTTP error");
            ui_view_image_failed(app.view, r.tag);
        }
        free(r.body);
    }
}

// The view wants a picture: "cid:" from the message's own parts, "http(s):" from the web only
// when allowed (the "Load images" link, or the remote_images option).
static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_view_image_req *q = arg;
    app.img_w = q->max_w;
    app.img_h = q->max_h;
    if (strncasecmp(q->src, "cid:", 4) == 0) {
        const mime_part_t *p = body_find_cid(app.root, q->src);
        net_job_t j = { .kind = NJ_PART, .uid = app.shown, .tag = q->index, .gen = app.gen };
        if (p != NULL && app.cur >= 0) {
            snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
            snprintf(j.section, sizeof j.section, "%s", p->section);
            snprintf(j.encoding, sizeof j.encoding, "%s", p->encoding);
            if (net_submit(&j) == 0) {
                app.busy++;
                return;
            }
        }
        fprintf(stderr, "mail: image %s: %s\n", q->src, p == NULL ? "no such part" : "queue full");
    } else if ((strncasecmp(q->src, "http://", 7) == 0 || strncasecmp(q->src, "https://", 8) == 0) && app.allow_remote) {
        if (app.fetch == NULL) {
            app.fetch = http_fetcher_new(NULL, 2, FETCH_MAX, "Ace of Clubs mail", &app.fetch_fd);
            if (app.fetch != NULL)
                app.fetch_watch = ui_watch_fd(app.fetch_fd, POLLIN, on_fetch, NULL);
        }
        if (app.fetch != NULL && http_fetch_add(app.fetch, q->src, q->index) == 0)
            return;
        fprintf(stderr, "mail: image %s: can't fetch it: %s\n", q->src, strerror(errno));
    }
    ui_view_image_failed(app.view, q->index);
}

// ---- Saving an attachment ------------------------------------------------------------------

static void save_tick(int id, void *user)
{
    (void)id; (void)user;
    char t[320];
    snprintf(t, sizeof t, "Saving %s: %zu KB (Message > Stop saving)", app.save_name, net_progress() / 1024);
    ui_widget_set_text(app.status, t);
}

static void save_attachment(size_t i)
{
    if (i >= app.natts || app.saving || app.shown == 0 || app.cur < 0)
        return;
    const body_att_t *a = &app.atts[i];
    char path[256];
    size_t o = 0;
    for (const char *p = a->name; *p != '\0' && o + 1 < sizeof path; p++)
        path[o++] = *p == '/' ? '_' : *p;
    path[o] = '\0';
    if (ui_file_dialog_run(app.win, UI_FILE_SAVE, "Save attachment", NULL, path, sizeof path) != UI_ID_OK)
        return;
    net_job_t j = { .kind = NJ_SAVE, .uid = app.shown };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    snprintf(j.section, sizeof j.section, "%s", a->section);
    snprintf(j.encoding, sizeof j.encoding, "%s", a->encoding);
    snprintf(j.path, sizeof j.path, "%s", path);
    snprintf(app.save_name, sizeof app.save_name, "%s", a->name);
    char t[320];
    snprintf(t, sizeof t, "Saving %s...", a->name);
    submit(&j, t);
    app.saving = true;
    app.save_timer = ui_timer(SAVE_TICK_MS, true, save_tick, NULL);
    send_menu();
}

static void save_done(const net_result_t *r)
{
    app.saving = false;
    if (app.save_timer != 0) {
        ui_timer_cancel(app.save_timer);
        app.save_timer = 0;
    }
    if (r->err != 0) {
        error_status(r);
    } else {
        char t[320];
        snprintf(t, sizeof t, "Saved %s (%zu KB).", app.save_name, (r->saved + 1023) / 1024);
        say(t);
    }
    send_menu();
}

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const char *t = ((const ui_view_link *)arg)->target;
    if (strcmp(t, "mail:images") == 0) {
        uint32_t uid = app.shown;
        show_message(uid);
        app.allow_remote = true;
    } else if (strncmp(t, "mail:save:", 10) == 0) {
        save_attachment((size_t)atoi(t + 10));
    } else {
        char s[320];
        snprintf(s, sizeof s, "Link: %.280s", t);
        say(s);
    }
}

// An action's answer. Success needs nothing (the list changed when it was asked for). A
// failure says so and brings the server's state back: a sync restores flags and drops what the
// server no longer has; a message removed here but still there is fetched again by
// starting the folder's cache over.
static void action_done(const net_result_t *r, bool current)
{
    if (r->err == 0)
        return;
    char text[340];
    snprintf(text, sizeof text, "%s (the list will show the server's state again)", r->msg);
    if (r->err == EACCES)
        error_status(r);
    else
        say(text);
    if (r->kind == NJ_FLAGS) {
        if (current)
            sync_folder();
        return;
    }
    if (current) {
        cache_reset(&app.cache, app.cache.uidvalidity);
        save_cache();
        fill_list();
        sync_folder();
        say(text);
    } else {
        char path[320];
        if (cache_path(path, sizeof path, CACHE_ROOT, app.conf.user, r->folder) == 0)
            remove(path);
    }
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
        case NJ_BODY:
            if (current && r->uid == app.shown)
                show_body(r);
            break;
        case NJ_PART:
            show_part(r);
            break;
        case NJ_SAVE:
            save_done(r);
            break;
        case NJ_ATTACH:
            compose_attachment_done(r);
            break;
        case NJ_SEND:
            compose_send_done(r);
            break;
        case NJ_DRAFT:
            compose_draft_done(r);
            if (r->err == 0 && app.cur >= 0 && app.cur == drafts_folder())
                sync_folder();      // the Drafts list shows the copy just saved
            break;
        case NJ_FLAGS:
        case NJ_MOVE:
        case NJ_DELETE:
            action_done(r, current);
            break;
        case NJ_TEST:
            break;
        }
        net_result_free(r);
    }
}

// ---- Actions on the selected message (17.4c3) -----------------------------------------------

static void action_job(net_kind_t kind, uint32_t uid, const char *status)
{
    net_job_t j = { .kind = kind, .uid = uid };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    submit(&j, status);
}

// Adds or removes one flag, at once in the list and the cache, then on the server.
static void set_flag(uint32_t uid, uint32_t bit, const char *name, bool add, const char *status)
{
    const cache_msg_t *m = cached(uid);
    if (m == NULL)
        return;
    cache_set_flags(&app.cache, uid, add ? m->flags | bit : m->flags & ~bit);
    save_cache();
    refill_keep_selection();
    net_job_t j = { .kind = NJ_FLAGS, .uid = uid, .add = add };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    snprintf(j.flags, sizeof j.flags, "%s", name);
    submit(&j, status);
}

// The message is gone from the folder: drop it from the list and the cache and show the one
// that takes its place (the next row, else the last).
static void remove_and_advance(uint32_t uid)
{
    int row = row_of(uid);
    cache_remove(&app.cache, uid);
    save_cache();
    clear_message();
    fill_list();
    int last = ui_list_count(app.list) - 1;
    if (last >= 0 && (uint32_t)ui_list_data(app.list, last) == 0)
        last--;                     // not the "Load older messages" row
    if (row > last)
        row = last;
    if (row >= 0) {
        ui_list_select(app.list, row, true);
        uint32_t next = selected_uid();
        if (next != 0 && next != app.shown)
            show_message(next);
    }
    send_menu();
}

static void do_unread(void)
{
    uint32_t uid = selected_uid();
    const cache_msg_t *m = uid != 0 ? cached(uid) : NULL;
    if (m == NULL || app.cur < 0)
        return;
    bool seen = m->flags & IMAP_F_SEEN;
    set_flag(uid, IMAP_F_SEEN, "\\Seen", !seen, seen ? "Marked unread." : "Marked read.");
}

static void do_flag(void)
{
    uint32_t uid = selected_uid();
    const cache_msg_t *m = uid != 0 ? cached(uid) : NULL;
    if (m == NULL || app.cur < 0)
        return;
    bool on = m->flags & IMAP_F_FLAGGED;
    set_flag(uid, IMAP_F_FLAGGED, "\\Flagged", !on, on ? "Flag removed." : "Flagged.");
}

static void move_to(uint32_t uid, int dest)
{
    net_job_t j = { .kind = NJ_MOVE, .uid = uid };
    snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
    snprintf(j.dest, sizeof j.dest, "%s", app.folders[dest].raw);
    char t[320];
    snprintf(t, sizeof t, "Moving to %.200s...", app.folders[dest].name);
    remove_and_advance(uid);
    submit(&j, t);
}

static void do_archive(void)
{
    uint32_t uid = selected_uid();
    int arch = archive_folder();
    if (uid == 0 || app.cur < 0)
        return;
    if (arch < 0) {
        say("No archive folder on this server.");
        return;
    }
    if (arch != app.cur)
        move_to(uid, arch);
}

static void do_move(void)
{
    uint32_t uid = selected_uid();
    if (uid == 0 || app.cur < 0)
        return;
    int dest = move_pick(app.win, app.folders, app.nfolders, app.cur);
    if (dest >= 0 && dest != app.cur)
        move_to(uid, dest);
}

// Delete goes to the Trash; in the Trash itself, or with no Trash on the server, it removes
// the message for good and always asks.
static void do_delete(void)
{
    uint32_t uid = selected_uid();
    if (uid == 0 || app.cur < 0)
        return;
    int trash = folders_find_role(app.folders, app.nfolders, FR_TRASH);
    bool for_good = trash < 0 || trash == app.cur;
    if (for_good || app.conf.confirm_delete) {
        const char *q = for_good ? "Delete this message for good? It can't be brought back."
                                 : "Move this message to the Trash?";
        if (ui_message_box_run(app.win, "Delete", q, UI_MB_YES_NO | UI_MB_QUESTION) != UI_ID_YES)
            return;
    }
    if (!for_good) {
        move_to(uid, trash);
        return;
    }
    remove_and_advance(uid);
    action_job(NJ_DELETE, uid, "Deleting...");
}

// ---- Composing (17.4c4) --------------------------------------------------------------------

static void job_submitted(void)
{
    app.busy++;
}

// The signature, "" when there is none.
static void load_signature(char *sig, size_t n)
{
    if (mail_signature_load(sig, n) < 0) {
        fprintf(stderr, "mail: can't read the signature: %s\n", strerror(errno));
        sig[0] = '\0';
    }
}

// The Compose window needs the settings and the Sent folder as they are now.
static bool open_compose(const compose_start_t *s)
{
    if (!have_account()) {
        say("No account: Mail > Options...");
        return false;
    }
    int sent = folders_find_role(app.folders, app.nfolders, FR_SENT);
    int drafts = drafts_folder();
    compose_set_account(&app.conf, app.pass, sent >= 0 ? app.folders[sent].raw : NULL,
                        drafts >= 0 ? app.folders[drafts].raw : NULL);
    return compose_open(s);
}

static void do_new(void)
{
    char sig[MAIL_SIG_MAX];
    load_signature(sig, sizeof sig);
    char *body = reply_new_text(sig);
    compose_start_t s = { .body = body };
    open_compose(&s);
    free(body);
}

// The original's text for a quote: cut at a line end when it is long.
static char *quotable(void)
{
    const char *t = app.text != NULL ? app.text : "";
    size_t n = strlen(t);
    if (n <= QUOTE_MAX)
        return strdup(t);
    size_t cut = QUOTE_MAX;
    while (cut > 0 && t[cut - 1] != '\n')
        cut--;
    if (cut == 0)
        cut = QUOTE_MAX;
    while (cut > 0 && ((unsigned char)t[cut] & 0xC0) == 0x80)   // not inside a UTF-8 character
        cut--;
    char *q = malloc(cut + 24);
    if (q != NULL) {
        memcpy(q, t, cut);
        strcpy(q + cut, "\n[... cut ...]\n");
    }
    return q;
}

static bool message_ready(void)
{
    uint32_t uid = selected_uid();
    if (uid == 0 || app.cur < 0) {
        say("Select a message first.");
        return false;
    }
    if (app.hdr == NULL || app.shown != uid) {
        say("The message is still loading: try again in a moment.");
        return false;
    }
    return true;
}

static void do_reply(bool all)
{
    if (!message_ready())
        return;
    reply_t r;
    char why[200];
    if (reply_make(app.hdr, app.hdr_len, app.conf.user, all, &r, why, sizeof why) < 0) {
        char t[260];
        snprintf(t, sizeof t, "Can't reply: %s.", why);
        say(t);
        return;
    }
    char sig[MAIL_SIG_MAX];
    load_signature(sig, sizeof sig);
    char *q = quotable();
    char *body = q != NULL ? reply_quote_text(sig, &r, q) : NULL;
    free(q);
    if (body == NULL) {
        say("Out of memory.");
        return;
    }
    compose_start_t s = { .to = r.to, .cc = r.cc, .subject = r.subject, .body = body,
                          .in_reply_to = r.in_reply_to, .references = r.references,
                          .answer_folder = app.folders[app.cur].raw, .answer_uid = app.shown };
    open_compose(&s);
    free(body);
}

// The attachments of the message shown go to the Compose window that just opened (forward, draft).
static void fetch_attachments(void)
{
    for (size_t i = 0; i < app.natts; i++) {
        int tag = compose_expect_attachment(app.atts[i].name, app.atts[i].type);
        if (tag < 0)
            break;
        net_job_t j = { .kind = NJ_ATTACH, .uid = app.shown, .tag = tag, .gen = compose_serial() };
        snprintf(j.folder, sizeof j.folder, "%s", app.folders[app.cur].raw);
        snprintf(j.section, sizeof j.section, "%s", app.atts[i].section);
        snprintf(j.encoding, sizeof j.encoding, "%s", app.atts[i].encoding);
        if (net_submit(&j) < 0) {
            say("Busy: some attachments were not fetched.");
            break;
        }
        app.busy++;
    }
}

// A forward carries the text and, fetched in the background, the original's attachments.
static void do_forward(void)
{
    if (!message_ready())
        return;
    char sig[MAIL_SIG_MAX], subject[320];
    load_signature(sig, sizeof sig);
    reply_subject(app.hdr, app.hdr_len, true, subject, sizeof subject);
    char *q = quotable();
    char *body = q != NULL ? reply_forward_text(sig, app.hdr, app.hdr_len, q) : NULL;
    free(q);
    if (body == NULL) {
        say("Out of memory.");
        return;
    }
    compose_start_t s = { .subject = subject, .body = body };
    bool open = open_compose(&s);
    free(body);
    if (!open)
        return;
    fetch_attachments();
}

// Enter on a message of the Drafts folder: it opens in Compose, with its attachments.
static void open_draft(uint32_t uid)
{
    if (app.hdr == NULL || app.shown != uid) {
        say("The draft is still loading: press Enter again in a moment.");
        return;
    }
    draft_fields_t d;
    draft_read(app.hdr, app.hdr_len, &d);
    compose_start_t s = { .to = d.to, .cc = d.cc, .subject = d.subject, .body = app.text,
                          .in_reply_to = d.in_reply_to, .references = d.references,
                          .draft_uid = uid, .draft_id = d.message_id };
    if (open_compose(&s))
        fetch_attachments();
}

// Quit, or the main window's close box: a message being written is asked about first.
static void do_quit(void)
{
    if (compose_confirm_quit())
        ui_quit();
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_quit();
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
    clear_message();
    free(app.folders);
    app.folders = NULL;
    app.nfolders = 0;
    app.cur = -1;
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
    case M_NEW: do_new(); break;
    case M_REPLY: do_reply(false); break;
    case M_REPLY_ALL: do_reply(true); break;
    case M_FORWARD: do_forward(); break;
    case M_STOP:
        net_stop_job();
        break;
    case M_UNREAD: do_unread(); break;
    case M_FLAG: do_flag(); break;
    case M_ARCHIVE: do_archive(); break;
    case M_MOVE: do_move(); break;
    case M_DELETE: do_delete(); break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "mail", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.view, &t);
        break;
    }
    case M_HTML:
        app.conf.html = !app.conf.html;
        ace_config_set("mail", "html", app.conf.html ? "yes" : "no");
        send_menu();
        break;
    case M_QUIT: do_quit(); break;
    default:
        if (*(int *)arg >= M_SAVE0)
            save_attachment((size_t)(*(int *)arg - M_SAVE0));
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
    (void)w; (void)arg; (void)user;
    int sel = ui_list_selected(app.list);
    if (sel < 0)
        return;
    uint32_t uid = (uint32_t)ui_list_data(app.list, sel);
    if (uid == 0) {                  // the "Load older messages" row
        ui_list_select_none(app.list);
        do_more();
    } else if (uid != app.shown) {
        show_message(uid);
    } else if (event == UI_ACTIVATE && app.cur >= 0 && app.cur == drafts_folder()) {
        open_draft(uid);
    }
    send_menu();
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
    ui_text_theme theme;
    ui_theme_for("mail", "light", &theme);
    ui_view_set_theme(app.view, &theme);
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
    ui_on(app.view, UI_IMAGE, on_image, NULL);
    ui_on(app.view, UI_LINK, on_link, NULL);
    ui_on(app.view, UI_LOADED, on_loaded, NULL);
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
    compose_init(&(compose_hooks_t){ .say = say, .job_submitted = job_submitted, .quit = ui_quit });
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
    compose_free();
    if (app.fetch != NULL)
        http_fetcher_free(app.fetch);
    imap_part_free(app.root);
    free(app.hdr);
    free(app.text);
    cache_free(&app.cache);
    free(app.folders);
    memset(app.pass, 0, sizeof app.pass);
    ui_exit();
    return 0;
}
