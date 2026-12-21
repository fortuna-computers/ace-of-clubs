// usenet_compose: see usenet_compose.h.
#include "usenet_compose.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wm_client.h>

#include "compose.h"
#include "ui.h"

#define WIN_W 580
#define WIN_H 380
#define LBL_W 80
#define ROW 26
#define FIELD_H 22
#define BTN_W 84
#define BODY_MAX (200u * 1024)
#define GROUPS_MAX 480

static struct {
    ucompose_hooks_t hooks;
    usenet_conf_t conf;
    ui_window *win;
    ui_widget *from, *groups, *subject, *body, *status, *send, *close;
    char *init_groups, *init_subject, *init_body;   // what the window started with
    char references[1100];
    bool sending;
    char posted_to[GROUPS_MAX + 16];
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

void ucompose_init(const ucompose_hooks_t *hooks)
{
    c.hooks = *hooks;
}

bool ucompose_is_open(void)
{
    return c.win != NULL;
}

static void free_texts(void)
{
    free(c.init_groups);
    free(c.init_subject);
    free(c.init_body);
    c.init_groups = c.init_subject = c.init_body = NULL;
}

static void forget_window(void)
{
    c.win = NULL;
    c.sending = false;
    free_texts();
}

static void close_window(void)
{
    ui_window *w = c.win;
    forget_window();
    ui_widget_destroy(w);
}

static bool changed(void)
{
    if (c.win == NULL)
        return false;
    return strcmp(ui_widget_text(c.groups), c.init_groups) != 0
           || strcmp(ui_widget_text(c.subject), c.init_subject) != 0
           || strcmp(ui_widget_text(c.body), c.init_body) != 0;
}

// The groups field as one comma separated list without blanks, checked: group names are letters,
// digits and . + - _ (RFC 5536). false: *why says what is wrong.
static bool clean_groups(const char *in, char *out, size_t n, const char **why)
{
    size_t o = 0;
    bool in_name = false;           // the current name has at least one character
    for (const char *p = in; *p != '\0'; p++) {
        if (*p == ' ' || *p == '\t')
            continue;
        if (o + 1 >= n) {
            *why = "Too many groups in Newsgroups.";
            return false;
        }
        if (*p == ',') {
            if (!in_name) {
                *why = "An empty group name in Newsgroups.";
                return false;
            }
            in_name = false;
        } else if (!isalnum((unsigned char)*p) && strchr(".+-_", *p) == NULL) {
            *why = "A group name has only letters, digits and . + - _ (Newsgroups).";
            return false;
        } else {
            in_name = true;
        }
        out[o++] = *p;
    }
    out[o] = '\0';
    if (!in_name) {
        *why = o == 0 ? "Type a group in Newsgroups." : "An empty group name in Newsgroups.";
        return false;
    }
    return true;
}

static void do_send(void)
{
    if (c.sending)
        return;
    if (c.conf.email[0] == '\0') {
        set_status("No e-mail address: close this and use Usenet > Options... in the main window.");
        return;
    }
    char groups[GROUPS_MAX];
    const char *why = "";
    if (!clean_groups(ui_widget_text(c.groups), groups, sizeof groups, &why)) {
        set_status(why);
        ui_widget_focus(c.groups);
        return;
    }
    const char *subject = ui_widget_text(c.subject), *body = ui_widget_text(c.body);
    if (subject[0] == '\0') {
        set_status("Type a subject.");
        ui_widget_focus(c.subject);
        return;
    }
    if (body[0] == '\0') {
        set_status("Type some text.");
        ui_widget_focus(c.body);
        return;
    }
    compose_t m = { .from_name = c.conf.name, .from_addr = c.conf.email, .to = "", .newsgroups = groups,
                    .subject = subject, .body = body,
                    .references = c.references[0] != '\0' ? c.references : NULL };
    mbuf_t b;
    char err[200] = "";
    if (compose_build(&m, &b, err, sizeof err) < 0) {
        char t[300];
        snprintf(t, sizeof t, "Can't build the article: %.200s", err[0] != '\0' ? err : strerror(errno));
        set_status(t);
        return;
    }
    net_job_t j = { .kind = NJ_POST, .post = b.p, .post_len = b.len };
    if (net_submit(&j) < 0) {
        mbuf_free(&b);
        set_status("The network thread is busy: try again in a moment.");
        return;
    }
    snprintf(c.posted_to, sizeof c.posted_to, "Posted to %s.", groups);
    if (c.hooks.job_submitted != NULL)
        c.hooks.job_submitted();
    c.sending = true;
    ui_widget_enable(c.send, false);
    set_status("Posting...");
}

void ucompose_post_done(const net_result_t *r)
{
    if (c.win == NULL || !c.sending)
        return;
    c.sending = false;
    ui_widget_enable(c.send, true);
    if (r->err != 0) {
        char t[400];
        snprintf(t, sizeof t, "Not posted: %.300s", r->msg);
        set_status(t);
        ui_message_box_run(c.win, "Post", t, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    char t[sizeof c.posted_to];
    snprintf(t, sizeof t, "%s", c.posted_to);
    close_window();
    say_main(t);
}

// true: close now. false: stay.
static bool ok_to_discard(void)
{
    if (c.sending) {
        set_status("The article is being posted: wait for the answer.");
        return false;
    }
    if (!changed())
        return true;
    return ui_message_box_run(c.win, "Post", "Discard this article?", UI_MB_YES_NO | UI_MB_QUESTION) == UI_ID_YES;
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (ok_to_discard())
        close_window();
}

bool ucompose_confirm_quit(void)
{
    if (c.win == NULL)
        return true;
    if (!ok_to_discard())
        return false;
    close_window();
    return true;
}

static void on_send(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_send();
}

enum { M_SEND = 1, M_CLOSE };

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_SEND: do_send(); break;
    case M_CLOSE: on_close(NULL, 0, NULL, NULL); break;
    }
}

static void set_menu(void)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "Article" },
        { 1, 0, M_SEND, 0, 0, "Post" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_CLOSE, 0, 0, "Close" },
    };
    ui_window_set_menu(c.win, items, sizeof items / sizeof items[0]);
}

static void layout(int w, int h)
{
    int fw = w - LBL_W - 8;
    ui_widget_move(c.from, LBL_W, 8, fw, 18);
    ui_widget_move(c.groups, LBL_W, 6 + ROW, fw, FIELD_H);
    ui_widget_move(c.subject, LBL_W, 6 + 2 * ROW, fw, FIELD_H);
    int by = 6 + 3 * ROW + 4;
    int bh = h - by - 36;
    ui_widget_move(c.body, 8, by, w - 16, bh > 40 ? bh : 40);
    ui_widget_move(c.status, 8, h - 28, w - 2 * BTN_W - 32 > 20 ? w - 2 * BTN_W - 32 : 20, 18);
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

static char *dup_or_empty(const char *s)
{
    return strdup(s != NULL ? s : "");
}

static bool fail_open(void)
{
    free_texts();
    ui_widget_destroy(c.win);
    c.win = NULL;
    say_main("Can't open the article window.");
    return false;
}

bool ucompose_open(const usenet_conf_t *conf, const ucompose_start_t *s)
{
    if (c.win != NULL) {
        ui_widget_focus(c.body);
        say_main("An article is already being written: finish or close it first.");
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
    c.conf = *conf;
    c.win = ui_window_new(s->references != NULL ? "Follow-up" : "New post", w, h, UI_RESIZABLE);
    if (c.win == NULL) {
        say_main("Can't open the article window.");
        return false;
    }
    char from[300];
    if (conf->name[0] != '\0')
        snprintf(from, sizeof from, "%.120s <%.150s>", conf->name, conf->email);
    else
        snprintf(from, sizeof from, "%.200s", conf->email);
    label(4, "From:");
    c.from = ui_label_new(c.win, LBL_W, 8, w - LBL_W - 8, 18, from);
    label(6 + ROW, "Newsgroups:");
    c.groups = ui_field_new(c.win, LBL_W, 6 + ROW, w - LBL_W - 8, FIELD_H);
    label(6 + 2 * ROW, "Subject:");
    c.subject = ui_field_new(c.win, LBL_W, 6 + 2 * ROW, w - LBL_W - 8, FIELD_H);
    c.body = ui_area_new(c.win, 8, 100, w - 16, 150, 0);
    c.status = ui_label_new(c.win, 8, h - 28, w - 200, 18, "");
    c.send = ui_button_new(c.win, w - 2 * BTN_W - 16, h - 32, BTN_W, 26, "Post");
    c.close = ui_button_new(c.win, w - BTN_W - 8, h - 32, BTN_W, 26, "Close");
    if (c.from == NULL || c.groups == NULL || c.subject == NULL || c.body == NULL || c.status == NULL
        || c.send == NULL || c.close == NULL)
        return fail_open();
    ui_field_set_max_length(c.groups, GROUPS_MAX - 1);
    ui_field_set_max_length(c.subject, 300);
    ui_area_set_max_length(c.body, BODY_MAX);
    ui_widget_set_text(c.groups, s->groups != NULL ? s->groups : "");
    ui_widget_set_text(c.subject, s->subject != NULL ? s->subject : "");
    if (ui_widget_set_text(c.body, s->body != NULL ? s->body : "") < 0)
        ui_widget_set_text(c.body, "");
    if (s->groups_locked)
        ui_widget_enable(c.groups, false);
    // what the fields really hold (a limit may have cut a text) is what "changed" compares with
    c.init_groups = dup_or_empty(ui_widget_text(c.groups));
    c.init_subject = dup_or_empty(ui_widget_text(c.subject));
    c.init_body = dup_or_empty(ui_widget_text(c.body));
    if (c.init_groups == NULL || c.init_subject == NULL || c.init_body == NULL)
        return fail_open();
    snprintf(c.references, sizeof c.references, "%s", s->references != NULL ? s->references : "");
    c.sending = false;
    layout(w, h);
    ui_on(c.win, UI_CLOSE, on_close, NULL);
    ui_on(c.win, UI_RESIZED, on_resized, NULL);
    ui_on(c.win, UI_MENU, on_menu, NULL);
    ui_on(c.send, UI_CLICKED, on_send, NULL);
    ui_on(c.close, UI_CLICKED, on_close, NULL);
    ui_window_set_default(c.win, c.send);
    set_menu();
    ui_widget_focus(s->groups_locked || (s->groups != NULL && s->groups[0] != '\0') ? c.subject : c.groups);
    if (s->body != NULL && s->body[0] != '\0' && s->references != NULL)
        ui_widget_focus(c.body);
    return true;
}
