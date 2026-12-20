// mail_compose: see mail_compose.h.
#include "mail_compose.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wm_client.h>

#include "compose.h"
#include "mail_draft.h"
#include "ui.h"

#define WIN_W 580
#define WIN_H 420
#define LBL_W 64
#define ROW 26
#define FIELD_H 22  // a one-line field: 16 px of text + 6 (ui_widget_move makes a height 0 explicit)
#define BTN_W 84
#define ATT_MAX 16
#define LIST_H 54
#define BODY_MAX (200u * 1024)
#define ADDR_MAX 32

typedef struct {
    char name[128];             // shown, and the file name of the part
    char path[256];             // a file; "" for a part in memory
    char type[64];              // memory parts: the content type ("" : from the name)
    void *data;                 // memory parts: malloc'd
    size_t len;
} att_t;

static struct {
    compose_hooks_t hooks;
    mail_conf_t conf;
    char pass[MAIL_PASS_MAX];
    char sent_folder[256], drafts_folder[256];
    bool have_sent, have_drafts;
    unsigned serial;            // counts the windows opened: late answers for another are dropped

    ui_window *win;
    ui_widget *from, *to, *cc, *subject, *atts_list, *attach, *remove, *body, *status, *send, *save, *close;
    compose_start_t start;      // strings owned by `strs`
    char *strs;
    char *init_to, *init_cc, *init_subject, *init_body;     // what the window started with
    att_t atts[ATT_MAX];
    size_t natts;
    bool atts_changed;
    int pending;                // attachments of a forward still on their way
    char pend_name[ATT_MAX][128], pend_type[ATT_MAX][64];
    bool pend_open[ATT_MAX];
    bool sending;
    bool saving;                // a NJ_DRAFT job is out
    bool close_after_save, quit_after_save;
    uint32_t draft_uid;         // the copy of this message on the server (0: none, or unknown)
    char draft_id[320];         // its Message-ID ("": no draft saved yet)
    unsigned draft_count;       // makes the ids of two drafts differ
    char sent_text[160];
    char answer_folder[256];
    uint32_t answer_uid;
} c;

static void say_main(const char *t)
{
    if (c.hooks.say != NULL)
        c.hooks.say(t);
}

static void set_status(const char *t)
{
    if (c.win != NULL)
        ui_widget_set_text(c.status, t);
}

void compose_init(const compose_hooks_t *hooks)
{
    c.hooks = *hooks;
}

void compose_set_account(const mail_conf_t *conf, const char *pass, const char *sent_folder, const char *drafts_folder)
{
    c.have_drafts = drafts_folder != NULL;
    snprintf(c.drafts_folder, sizeof c.drafts_folder, "%s", drafts_folder != NULL ? drafts_folder : "");
    c.conf = *conf;
    snprintf(c.pass, sizeof c.pass, "%s", pass);
    c.have_sent = sent_folder != NULL;
    snprintf(c.sent_folder, sizeof c.sent_folder, "%s", sent_folder != NULL ? sent_folder : "");
}

bool compose_is_open(void)
{
    return c.win != NULL;
}

unsigned compose_serial(void)
{
    return c.serial;
}

// ---- State ---------------------------------------------------------------------------------

static void free_atts(void)
{
    for (size_t i = 0; i < c.natts; i++)
        free(c.atts[i].data);
    memset(c.atts, 0, sizeof c.atts);
    c.natts = 0;
}

static void free_texts(void)
{
    free(c.init_to);
    free(c.init_cc);
    free(c.init_subject);
    free(c.init_body);
    c.init_to = c.init_cc = c.init_subject = c.init_body = NULL;
}

static void forget_window(void)
{
    c.win = NULL;
    c.sending = c.saving = false;
    c.close_after_save = c.quit_after_save = false;
    c.pending = 0;
    memset(c.pend_open, 0, sizeof c.pend_open);
    free_atts();
    free_texts();
    c.atts_changed = false;
}

static bool changed(void)
{
    if (c.win == NULL)
        return false;
    return c.atts_changed || strcmp(ui_widget_text(c.to), c.init_to) != 0
           || strcmp(ui_widget_text(c.cc), c.init_cc) != 0
           || strcmp(ui_widget_text(c.subject), c.init_subject) != 0
           || strcmp(ui_widget_text(c.body), c.init_body) != 0;
}

static void refresh_list(void)
{
    ui_list_clear(c.atts_list);
    for (size_t i = 0; i < c.natts; i++) {
        char row[200];
        if (c.atts[i].path[0] == '\0')
            snprintf(row, sizeof row, "%.128s  (%zu KB)", c.atts[i].name, (c.atts[i].len + 1023) / 1024);
        else
            snprintf(row, sizeof row, "%.128s", c.atts[i].name);
        ui_list_add(c.atts_list, row, (intptr_t)i);
    }
}

static void lock_controls(bool busy)
{
    ui_widget_enable(c.send, !busy);
    ui_widget_enable(c.save, !busy && c.have_drafts);
    ui_widget_enable(c.attach, !busy);
    ui_widget_enable(c.remove, !busy);
}

// ---- Attachments ---------------------------------------------------------------------------

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s != NULL ? s + 1 : path;
}

static void on_attach(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (c.sending || c.saving)
        return;
    if (c.natts + (size_t)c.pending >= ATT_MAX) {
        set_status("Too many attachments.");
        return;
    }
    char path[256] = "";
    if (ui_file_dialog_run(c.win, UI_FILE_OPEN, "Attach file", NULL, path, sizeof path) != UI_ID_OK)
        return;
    att_t *a = &c.atts[c.natts];
    memset(a, 0, sizeof *a);
    snprintf(a->path, sizeof a->path, "%s", path);
    snprintf(a->name, sizeof a->name, "%.127s", base_name(path));
    c.natts++;
    c.atts_changed = true;
    refresh_list();
    set_status("");
}

static void on_remove(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(c.atts_list);
    if (c.sending || c.saving || sel < 0 || (size_t)sel >= c.natts)
        return;
    free(c.atts[sel].data);
    memmove(&c.atts[sel], &c.atts[sel + 1], (c.natts - (size_t)sel - 1) * sizeof c.atts[0]);
    c.natts--;
    memset(&c.atts[c.natts], 0, sizeof c.atts[0]);
    c.atts_changed = true;
    refresh_list();
}

int compose_expect_attachment(const char *name, const char *type)
{
    if (c.win == NULL)
        return -1;
    for (int i = 0; i < ATT_MAX; i++) {
        if (c.pend_open[i])
            continue;
        c.pend_open[i] = true;
        snprintf(c.pend_name[i], sizeof c.pend_name[i], "%s", name);
        snprintf(c.pend_type[i], sizeof c.pend_type[i], "%s", type);
        c.pending++;
        return i;
    }
    return -1;
}

// A copy within `c` itself, which snprintf's "%s" would flag as overlapping.
static void cpy(char *dst, size_t n, const char *src)
{
    size_t l = strnlen(src, n - 1);
    memmove(dst, src, l);
    dst[l] = '\0';
}

void compose_attachment_done(net_result_t *r)
{
    if (c.win == NULL || r->gen != c.serial || r->tag < 0 || r->tag >= ATT_MAX || !c.pend_open[r->tag])
        return;
    int i = r->tag;
    c.pend_open[i] = false;
    c.pending--;
    char t[300];
    if (r->err != 0) {
        snprintf(t, sizeof t, "Attachment %.100s was not fetched: %.150s", c.pend_name[i], r->msg);
        set_status(t);
        return;
    }
    if (c.natts >= ATT_MAX)
        return;
    att_t *a = &c.atts[c.natts++];
    memset(a, 0, sizeof *a);
    cpy(a->name, sizeof a->name, c.pend_name[i]);
    cpy(a->type, sizeof a->type, c.pend_type[i]);
    a->data = r->raw;
    a->len = r->raw_len;
    r->raw = NULL;
    refresh_list();
    if (c.pending == 0)
        set_status("");
}

// ---- Sending -------------------------------------------------------------------------------

// A copy of the strings into one block, so the job owns what it reads off the thread.
static char *put(char **p, const char *s)
{
    char *at = *p;
    size_t n = strlen(s) + 1;
    memcpy(at, s, n);
    *p += n;
    return at;
}

static net_send_t *make_send(const char *to, const char *cc, const char *subject, const char *body, bool draft)
{
    net_send_t *s = calloc(1, sizeof *s);
    if (s == NULL)
        return NULL;
    const char *irt = c.start.in_reply_to != NULL ? c.start.in_reply_to : "";
    const char *refs = c.start.references != NULL ? c.start.references : "";
    size_t total = strlen(to) + strlen(cc) + strlen(subject) + strlen(body) + strlen(irt) + strlen(refs)
                   + strlen(c.conf.name) + strlen(c.conf.user) + strlen(c.draft_id) + 9;
    size_t nfiles = 0, nparts = 0;
    for (size_t i = 0; i < c.natts; i++) {
        if (c.atts[i].path[0] != '\0') {
            nfiles++;
            total += strlen(c.atts[i].path) + 1;
        } else {
            nparts++;
        }
    }
    s->strs = malloc(total);
    s->paths = calloc(nfiles + 1, sizeof *s->paths);
    s->parts = calloc(nparts + 1, sizeof *s->parts);
    if (s->strs == NULL || s->paths == NULL || s->parts == NULL) {
        net_send_free(s);
        return NULL;
    }
    char *p = s->strs;
    s->c.from_name = put(&p, c.conf.name);
    s->c.from_addr = put(&p, c.conf.user);
    s->c.to = put(&p, to);
    s->c.cc = put(&p, cc);
    s->c.subject = put(&p, subject);
    s->c.body = put(&p, body);
    s->c.in_reply_to = irt[0] != '\0' ? put(&p, irt) : NULL;
    s->c.references = refs[0] != '\0' ? put(&p, refs) : NULL;
    if (draft) {
        s->c.draft = true;
        s->c.message_id = put(&p, c.draft_id);
    }
    size_t f = 0, m = 0;
    for (size_t i = 0; i < c.natts; i++) {
        if (c.atts[i].path[0] != '\0') {
            s->paths[f++] = put(&p, c.atts[i].path);
        } else {
            // the data stays with the window, which cannot change or close while the job runs
            s->parts[m++] = (compose_part_t){ .name = c.atts[i].name,
                                              .type = c.atts[i].type[0] != '\0' ? c.atts[i].type : NULL,
                                              .data = c.atts[i].data, .len = c.atts[i].len };
        }
    }
    s->c.attach = s->paths;
    s->c.nattach = nfiles;
    s->c.parts = s->parts;
    s->c.nparts = nparts;
    return s;
}

// Checks one address field; the first address goes to *first. false: the status says why.
static bool check_field(const char *field, const char *text, int *n, compose_addr_t *first, bool *have_first)
{
    compose_addr_t a[ADDR_MAX];
    *n = compose_parse_addrs(text, a, ADDR_MAX);
    if (*n < 0) {
        char t[300];
        if (errno == E2BIG)
            snprintf(t, sizeof t, "Too many addresses in %s (at most %d).", field, ADDR_MAX);
        else
            snprintf(t, sizeof t, "Bad address in %s: \"%.120s\"", field, text);
        set_status(t);
        return false;
    }
    if (*n > 0 && !*have_first) {
        *first = a[0];
        *have_first = true;
    }
    return true;
}

static void do_send(void)
{
    if (c.sending || c.saving)
        return;
    if (c.pending > 0) {
        set_status("Still fetching the original's attachments: wait a moment.");
        return;
    }
    if (c.conf.user[0] == '\0' || c.pass[0] == '\0') {
        set_status("No account: close this and use Mail > Options... in the main window.");
        return;
    }
    const char *to = ui_widget_text(c.to), *cc = ui_widget_text(c.cc);
    int nto, ncc;
    compose_addr_t first;
    bool have = false;
    if (!check_field("To", to, &nto, &first, &have) || !check_field("Cc", cc, &ncc, &first, &have))
        return;
    if (nto + ncc == 0) {
        set_status("Type a recipient in To.");
        ui_widget_focus(c.to);
        return;
    }
    net_send_t *s = make_send(to, cc, ui_widget_text(c.subject), ui_widget_text(c.body), false);
    if (s == NULL) {
        set_status("Out of memory.");
        return;
    }
    net_job_t j = { .kind = NJ_SEND, .send = s, .uid = c.answer_uid };
    if (mail_hostport(c.conf.smtp, MAIL_SMTP_PORT, j.host, sizeof j.host, &j.port) < 0) {
        net_send_free(s);
        set_status("The SMTP server in the options is not a host name or host:port.");
        return;
    }
    snprintf(j.user, sizeof j.user, "%s", c.conf.user);
    snprintf(j.pass, sizeof j.pass, "%s", c.pass);
    snprintf(j.folder, sizeof j.folder, "%s", c.answer_folder);
    if (c.conf.sent_copy && c.have_sent)
        snprintf(j.dest, sizeof j.dest, "%s", c.sent_folder);
    if (c.have_drafts && (c.draft_uid != 0 || c.draft_id[0] != '\0')) {
        snprintf(j.draft_folder, sizeof j.draft_folder, "%s", c.drafts_folder);
        j.draft_uid = c.draft_uid;
        snprintf(j.draft_id, sizeof j.draft_id, "%s", c.draft_id);
    }
    int rc = net_submit(&j);
    memset(j.pass, 0, sizeof j.pass);
    if (rc < 0) {
        net_send_free(s);
        set_status("The network thread is busy: try again in a moment.");
        return;
    }
    if (c.hooks.job_submitted != NULL)
        c.hooks.job_submitted();
    snprintf(c.sent_text, sizeof c.sent_text, "Sent to %.100s%s", first.addr, "");
    if (nto + ncc > 1) {
        size_t l = strlen(c.sent_text);
        snprintf(c.sent_text + l, sizeof c.sent_text - l, " (+%d)", nto + ncc - 1);
    }
    c.sending = true;
    lock_controls(true);
    set_status("Sending...");
}

void compose_send_done(const net_result_t *r)
{
    if (c.win == NULL || !c.sending)
        return;
    c.sending = false;
    lock_controls(false);
    if (r->err != 0) {
        char t[400];
        snprintf(t, sizeof t, "Not sent: %.300s", r->msg);
        set_status(t);
        ui_message_box_run(c.win, "Send", t, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    char t[400];
    snprintf(t, sizeof t, "%.150s.%s%.200s", c.sent_text, r->msg[0] != '\0' ? " " : "", r->msg);
    ui_window *w = c.win;
    forget_window();
    ui_widget_destroy(w);
    say_main(t);
}

static void close_window(void);

static char *dup_or_empty(const char *s)
{
    return strdup(s != NULL ? s : "");
}

// ---- Drafts --------------------------------------------------------------------------------

// Remembers what the window holds as the saved state: "changed" compares with it.
static void mark_saved(void)
{
    free_texts();
    c.init_to = dup_or_empty(ui_widget_text(c.to));
    c.init_cc = dup_or_empty(ui_widget_text(c.cc));
    c.init_subject = dup_or_empty(ui_widget_text(c.subject));
    c.init_body = dup_or_empty(ui_widget_text(c.body));
    c.atts_changed = false;
}

// Starts the save. false: it did not start (the status says why).
static bool start_save(void)
{
    if (c.sending || c.saving)
        return false;
    if (!c.have_drafts) {
        set_status("The server has no Drafts folder: nothing to save to.");
        return false;
    }
    if (c.pending > 0) {
        set_status("Still fetching the attachments: wait a moment.");
        return false;
    }
    if (c.conf.user[0] == '\0' || c.pass[0] == '\0') {
        set_status("No account: close this and use Mail > Options... in the main window.");
        return false;
    }
    int n;
    compose_addr_t first;
    bool have = false;
    if (!check_field("To", ui_widget_text(c.to), &n, &first, &have) || !check_field("Cc", ui_widget_text(c.cc), &n, &first, &have))
        return false;
    if (c.draft_id[0] == '\0')
        draft_new_id(++c.draft_count, (long)time(NULL), c.draft_id, sizeof c.draft_id);
    net_send_t *s = make_send(ui_widget_text(c.to), ui_widget_text(c.cc), ui_widget_text(c.subject), ui_widget_text(c.body), true);
    if (s == NULL) {
        set_status("Out of memory.");
        return false;
    }
    net_job_t j = { .kind = NJ_DRAFT, .send = s, .uid = c.draft_uid };
    snprintf(j.dest, sizeof j.dest, "%s", c.drafts_folder);
    if (net_submit(&j) < 0) {
        net_send_free(s);
        set_status("The network thread is busy: try again in a moment.");
        return false;
    }
    if (c.hooks.job_submitted != NULL)
        c.hooks.job_submitted();
    c.saving = true;
    lock_controls(true);
    set_status("Saving the draft...");
    return true;
}

void compose_draft_done(const net_result_t *r)
{
    if (c.win == NULL || !c.saving)
        return;
    c.saving = false;
    lock_controls(false);
    c.close_after_save = c.close_after_save && r->err == 0;
    if (r->err != 0) {
        char t[400];
        c.quit_after_save = false;
        snprintf(t, sizeof t, "Draft not saved: %.300s", r->msg);
        set_status(t);
        ui_message_box_run(c.win, "Save draft", t, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    c.draft_uid = r->uid;           // 0 when the server did not say: the next save searches
    mark_saved();
    char t[300];
    snprintf(t, sizeof t, "Draft saved.%s%.200s", r->msg[0] != '\0' ? " " : "", r->msg);
    if (c.close_after_save) {
        bool quit = c.quit_after_save;
        close_window();
        say_main(t);
        if (quit && c.hooks.quit != NULL)
            c.hooks.quit();
        return;
    }
    set_status(t);
}

static void on_save(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    start_save();
}

// ---- Closing -------------------------------------------------------------------------------

// Asks when there are changes. true: close now. false: stay; with "Save" the save is started and
// the window closes when it is done (and the app quits too when `quitting`).
static bool ok_to_discard(bool quitting)
{
    if (c.sending || c.saving) {
        set_status(c.sending ? "The message is being sent: wait for the answer." : "The draft is being saved: wait for the answer.");
        return false;
    }
    if (!changed())
        return true;
    if (!c.have_drafts)
        return ui_message_box_run(c.win, "Compose", "Discard this message?", UI_MB_YES_NO | UI_MB_QUESTION) == UI_ID_YES;
    int a = ui_message_box_run(c.win, "Compose", "Save this message as a draft?  (Yes: save, No: discard)",
                               UI_MB_YES_NO_CANCEL | UI_MB_QUESTION);
    if (a == UI_ID_NO)
        return true;
    if (a == UI_ID_YES && start_save()) {
        c.close_after_save = true;
        c.quit_after_save = quitting;
    }
    return false;
}

static void close_window(void)
{
    ui_window *w = c.win;
    forget_window();
    ui_widget_destroy(w);
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (ok_to_discard(false))
        close_window();
}

bool compose_confirm_quit(void)
{
    if (c.win == NULL)
        return true;
    if (!ok_to_discard(true))
        return false;
    close_window();
    return true;
}

static void on_send(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_send();
}

static void on_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_send();
}

// The window's menu: Ctrl+S saves the draft.
enum { M_SEND = 1, M_SAVE, M_CLOSE };

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_SEND: do_send(); break;
    case M_SAVE: start_save(); break;
    case M_CLOSE: on_close(NULL, 0, NULL, NULL); break;
    }
}

static void set_menu(void)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Message" },
        { 1, 0, M_SEND, 0, 0, "Send" },
        { 1, c.have_drafts ? 0 : WM_MENU_DISABLED, M_SAVE, WM_MOD_CTRL, 's', "Save draft" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_CLOSE, 0, 0, "Close" },
    };
    ui_window_set_menu(c.win, items, sizeof items / sizeof items[0]);
}

// ---- Layout and creation -------------------------------------------------------------------

static void layout(int w, int h)
{
    int fw = w - LBL_W - 8;
    ui_widget_move(c.from, LBL_W, 8, fw, 18);
    ui_widget_move(c.to, LBL_W, 6 + ROW, fw, FIELD_H);
    ui_widget_move(c.cc, LBL_W, 6 + 2 * ROW, fw, FIELD_H);
    ui_widget_move(c.subject, LBL_W, 6 + 3 * ROW, fw, FIELD_H);
    int ay = 6 + 4 * ROW + 2;
    ui_widget_move(c.atts_list, LBL_W, ay, fw - BTN_W - 6, LIST_H);
    ui_widget_move(c.attach, w - BTN_W - 8, ay, BTN_W, 24);
    ui_widget_move(c.remove, w - BTN_W - 8, ay + 28, BTN_W, 24);
    int by = ay + LIST_H + 6;
    int bh = h - by - 36;
    ui_widget_move(c.body, 8, by, w - 16, bh > 40 ? bh : 40);
    ui_widget_move(c.status, 8, h - 28, w - 3 * BTN_W - 40 > 20 ? w - 3 * BTN_W - 40 : 20, 18);
    ui_widget_move(c.save, w - 3 * BTN_W - 24, h - 32, BTN_W, 26);
    ui_widget_move(c.send, w - 2 * BTN_W - 16, h - 32, BTN_W, 26);
    ui_widget_move(c.close, w - BTN_W - 8, h - 32, BTN_W, 26);
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static ui_widget *label(int y, const char *text)
{
    return ui_label_new(c.win, 8, y + 4, LBL_W - 8, 16, text);
}

static bool fail_open(void)
{
    ui_widget_destroy(c.win);
    c.win = NULL;
    say_main("Can't open the compose window.");
    return false;
}

bool compose_open(const compose_start_t *s)
{
    if (c.win != NULL) {
        ui_widget_focus(c.body);
        say_main("A message is already being written: finish or close it first.");
        return false;
    }
    int w = WIN_W, h = WIN_H;
    const wm_info *scr = wm_screen();
    if (scr != NULL) {
        if (w > scr->width - 16)
            w = scr->width - 16;
        if (h > scr->height - 64)
            h = scr->height - 64;
    }
    c.win = ui_window_new("New message", w, h, UI_RESIZABLE);
    if (c.win == NULL) {
        say_main("Can't open the compose window.");
        return false;
    }
    char from[300];
    if (c.conf.name[0] != '\0')
        snprintf(from, sizeof from, "%.120s <%.150s>", c.conf.name, c.conf.user);
    else
        snprintf(from, sizeof from, "%.200s", c.conf.user);
    label(4, "From:");
    c.from = ui_label_new(c.win, LBL_W, 8, w - LBL_W - 8, 18, from);
    label(6 + ROW, "To:");
    c.to = ui_field_new(c.win, LBL_W, 6 + ROW, w - LBL_W - 8, FIELD_H);
    label(6 + 2 * ROW, "Cc:");
    c.cc = ui_field_new(c.win, LBL_W, 6 + 2 * ROW, w - LBL_W - 8, FIELD_H);
    label(6 + 3 * ROW, "Subject:");
    c.subject = ui_field_new(c.win, LBL_W, 6 + 3 * ROW, w - LBL_W - 8, FIELD_H);
    label(6 + 4 * ROW + 2, "Attach:");
    c.atts_list = ui_list_new(c.win, LBL_W, 6 + 4 * ROW + 2, w - LBL_W - BTN_W - 14, LIST_H, 0);
    c.attach = ui_button_new(c.win, w - BTN_W - 8, 6 + 4 * ROW + 2, BTN_W, 24, "Attach...");
    c.remove = ui_button_new(c.win, w - BTN_W - 8, 6 + 4 * ROW + 30, BTN_W, 24, "Remove");
    c.body = ui_area_new(c.win, 8, 150, w - 16, 150, 0);
    c.status = ui_label_new(c.win, 8, h - 28, w - 200, 18, "");
    c.save = ui_button_new(c.win, w - 3 * BTN_W - 24, h - 32, BTN_W, 26, "Save draft");
    c.send = ui_button_new(c.win, w - 2 * BTN_W - 16, h - 32, BTN_W, 26, "Send");
    c.close = ui_button_new(c.win, w - BTN_W - 8, h - 32, BTN_W, 26, "Close");
    if (c.from == NULL || c.to == NULL || c.cc == NULL || c.subject == NULL || c.atts_list == NULL || c.attach == NULL
        || c.remove == NULL || c.body == NULL || c.status == NULL || c.send == NULL || c.save == NULL || c.close == NULL) {
        return fail_open();
    }
    ui_field_set_max_length(c.to, 2047);
    ui_field_set_max_length(c.cc, 2047);
    ui_field_set_max_length(c.subject, 300);
    ui_area_set_max_length(c.body, BODY_MAX);
    c.start = *s;
    ui_widget_set_text(c.to, s->to != NULL ? s->to : "");
    ui_widget_set_text(c.cc, s->cc != NULL ? s->cc : "");
    ui_widget_set_text(c.subject, s->subject != NULL ? s->subject : "");
    if (ui_widget_set_text(c.body, s->body != NULL ? s->body : "") < 0)
        ui_widget_set_text(c.body, "");
    // what the fields really hold (a limit may have cut a text) is what "changed" compares with
    c.init_to = dup_or_empty(ui_widget_text(c.to));
    c.init_cc = dup_or_empty(ui_widget_text(c.cc));
    c.init_subject = dup_or_empty(ui_widget_text(c.subject));
    c.init_body = dup_or_empty(ui_widget_text(c.body));
    // the threading headers and the original's place outlive the caller's strings
    free(c.strs);
    size_t n = (s->in_reply_to != NULL ? strlen(s->in_reply_to) : 0) + (s->references != NULL ? strlen(s->references) : 0) + 2;
    c.strs = malloc(n);
    if (c.init_to == NULL || c.init_cc == NULL || c.init_subject == NULL || c.init_body == NULL || c.strs == NULL) {
        free_texts();
        return fail_open();
    }
    char *p = c.strs;
    c.start.in_reply_to = put(&p, s->in_reply_to != NULL ? s->in_reply_to : "");
    c.start.references = put(&p, s->references != NULL ? s->references : "");
    snprintf(c.answer_folder, sizeof c.answer_folder, "%s", s->answer_folder != NULL ? s->answer_folder : "");
    c.answer_uid = s->answer_uid;
    c.natts = 0;
    c.atts_changed = false;
    c.pending = 0;
    c.sending = c.saving = false;
    c.close_after_save = c.quit_after_save = false;
    c.draft_uid = s->draft_uid;
    snprintf(c.draft_id, sizeof c.draft_id, "%s", s->draft_id != NULL ? s->draft_id : "");
    c.serial++;
    layout(w, h);
    ui_on(c.win, UI_CLOSE, on_close, NULL);
    ui_on(c.win, UI_RESIZED, on_resized, NULL);
    ui_on(c.send, UI_CLICKED, on_send, NULL);
    ui_on(c.save, UI_CLICKED, on_save, NULL);
    ui_on(c.win, UI_MENU, on_menu, NULL);
    ui_on(c.close, UI_CLICKED, on_close, NULL);
    ui_on(c.attach, UI_CLICKED, on_attach, NULL);
    ui_on(c.remove, UI_CLICKED, on_remove, NULL);
    ui_on(c.body, UI_ACTIVATE, on_activate, NULL);
    ui_window_set_default(c.win, c.send);
    set_menu();
    ui_widget_enable(c.save, c.have_drafts);
    if (!c.have_drafts)
        set_status("The server has no Drafts folder: Save draft is off.");
    ui_widget_focus(c.to != NULL && (s->to == NULL || s->to[0] == '\0') ? c.to : c.body);
    return true;
}

void compose_free(void)
{
    free_atts();
    free_texts();
    free(c.strs);
    c.strs = NULL;
    memset(c.pass, 0, sizeof c.pass);
}
