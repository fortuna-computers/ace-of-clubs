// mail_options: see mail_options.h.
#include "mail_options.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DLG_W 580
#define DLG_H 332
#define ROW 28
#define LBL_W 118

static struct {
    ui_window *dlg;
    ui_widget *imap, *smtp, *user, *name, *pass, *check, *page;
    ui_widget *html, *remote, *mark, *sent, *confirm;
    ui_widget *sig, *test, *result;
    bool testing;
} d;

static void read_fields(mail_conf_t *c, char *pass, size_t passn)
{
    snprintf(c->imap, sizeof c->imap, "%s", ui_widget_text(d.imap));
    snprintf(c->smtp, sizeof c->smtp, "%s", ui_widget_text(d.smtp));
    snprintf(c->user, sizeof c->user, "%s", ui_widget_text(d.user));
    snprintf(c->name, sizeof c->name, "%s", ui_widget_text(d.name));
    snprintf(pass, passn, "%s", ui_widget_text(d.pass));
    // A number field that is not a number is -1: mail_conf_check names it.
    const char *s = ui_widget_text(d.check);
    char *end;
    long v = strtol(s, &end, 10);
    c->check = (end != s && *end == '\0') ? (int)v : -1;
    s = ui_widget_text(d.page);
    v = strtol(s, &end, 10);
    c->page = (end != s && *end == '\0') ? (int)v : -1;
    c->html = ui_check_get(d.html);
    c->remote_images = ui_check_get(d.remote);
    c->mark_read = ui_check_get(d.mark);
    c->sent_copy = ui_check_get(d.sent);
    c->confirm_delete = ui_check_get(d.confirm);
}

static void on_test(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    mail_conf_t c;
    char pass[MAIL_PASS_MAX];
    read_fields(&c, pass, sizeof pass);
    net_job_t j = { .kind = NJ_TEST };
    if (mail_hostport(c.imap, MAIL_IMAP_PORT, j.host, sizeof j.host, &j.port) < 0) {
        ui_widget_set_text(d.result, "The IMAP server is not a host name or host:port.");
        return;
    }
    if (c.user[0] == '\0' || pass[0] == '\0') {
        ui_widget_set_text(d.result, "Fill in the user and the password first.");
        return;
    }
    snprintf(j.user, sizeof j.user, "%s", c.user);
    snprintf(j.pass, sizeof j.pass, "%s", pass);
    int rc = net_submit(&j);
    memset(&j, 0, sizeof j);
    memset(pass, 0, sizeof pass);
    if (rc < 0) {
        ui_widget_set_text(d.result, "The network thread is busy: try again in a moment.");
        return;
    }
    d.testing = true;
    ui_widget_enable(d.test, false);
    ui_widget_set_text(d.result, "Connecting...");
}

void options_test_done(const net_result_t *r)
{
    if (!d.testing || d.dlg == NULL)
        return;
    d.testing = false;
    ui_widget_enable(d.test, true);
    if (r->err == 0) {
        ui_widget_set_text(d.result, "Connected: the login works.");
    } else {
        char text[300];
        snprintf(text, sizeof text, "Failed: %s", r->msg);
        ui_widget_set_text(d.result, text);
    }
}

// OK: check, save, close. A problem is said in a box and the dialog stays.
static void on_ok(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg;
    mail_conf_t *conf = ((void **)user)[0];
    char *pass = ((void **)user)[1];
    size_t passn = *(size_t *)((void **)user)[2];
    mail_conf_t c;
    char np[MAIL_PASS_MAX], why[200];
    read_fields(&c, np, sizeof np);
    if (mail_conf_check(&c, why, sizeof why) < 0) {
        ui_message_box_run(d.dlg, "Mail options", why, UI_MB_OK | UI_MB_WARNING);
        return;
    }
    if (mail_conf_save(&c) < 0) {
        snprintf(why, sizeof why, "The settings could not be saved: %s.", strerror(errno));
        ui_message_box_run(d.dlg, "Mail options", why, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    if (mail_password_save(np) < 0) {
        snprintf(why, sizeof why, "The password could not be saved (it is used until you quit): %s.", strerror(errno));
        ui_message_box_run(d.dlg, "Mail options", why, UI_MB_OK | UI_MB_WARNING);
    }
    if (mail_signature_save(ui_widget_text(d.sig)) < 0) {
        snprintf(why, sizeof why, "The signature could not be saved: %s.", strerror(errno));
        ui_message_box_run(d.dlg, "Mail options", why, UI_MB_OK | UI_MB_WARNING);
    }
    *conf = c;
    snprintf(pass, passn, "%s", np);
    memset(np, 0, sizeof np);
    ui_dialog_end(d.dlg, UI_ID_OK);
}

static void on_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_dialog_end(d.dlg, UI_ID_CANCEL);
}

static ui_widget *row(int y, const char *label, int fw, const char *text, size_t max)
{
    ui_label_new(d.dlg, 8, y + 4, LBL_W, 16, label);
    ui_widget *f = ui_field_new(d.dlg, 8 + LBL_W, y, fw, 0);
    if (f != NULL) {
        ui_field_set_max_length(f, max);
        ui_widget_set_text(f, text);
    }
    return f;
}

static ui_widget *check(int y, const char *label, bool on)
{
    ui_widget *c = ui_check_new(d.dlg, 330, y, 0, 0, label);
    if (c != NULL)
        ui_check_set(c, on);
    return c;
}

bool options_run(ui_window *owner, mail_conf_t *conf, char *pass, size_t passn, bool first_run)
{
    memset(&d, 0, sizeof d);
    d.dlg = ui_dialog_new(owner, "Mail options", DLG_W, DLG_H, 0);
    if (d.dlg == NULL)
        return false;
    char num[16];
    const int fw = 190;
    int y = 8;
    d.imap = row(y, "IMAP server:", fw, conf->imap, sizeof conf->imap - 1);
    d.smtp = row(y += ROW, "SMTP server:", fw, conf->smtp, sizeof conf->smtp - 1);
    d.user = row(y += ROW, "User (address):", fw, conf->user, sizeof conf->user - 1);
    d.name = row(y += ROW, "Your name:", fw, conf->name, sizeof conf->name - 1);
    d.pass = row(y += ROW, "Password:", fw, pass, MAIL_PASS_MAX - 1);
    snprintf(num, sizeof num, "%d", conf->check);
    d.check = row(y += ROW, "Check (minutes):", 50, num, 4);
    snprintf(num, sizeof num, "%d", conf->page);
    d.page = row(y += ROW, "Per load:", 50, num, 3);
    d.html = check(8, "Prefer HTML", conf->html);
    d.remote = check(8 + 24, "Load remote images", conf->remote_images);
    d.mark = check(8 + 48, "Mark read on open", conf->mark_read);
    d.sent = check(8 + 72, "Save a copy in Sent", conf->sent_copy);
    d.confirm = check(8 + 96, "Confirm Delete", conf->confirm_delete);
    int sy = y + ROW + 4;
    ui_label_new(d.dlg, 8, sy, 200, 16, "Signature:");
    d.sig = ui_area_new(d.dlg, 8, sy + 18, DLG_W - 16, 56, 0);
    ui_widget *hint = ui_label_new(d.dlg, 330, 8 + 124, DLG_W - 338, 52,
                                   first_run ? "Gmail needs an App Password, not your account password: "
                                               "myaccount.google.com/apppasswords (2-Step Verification must be on)."
                                             : "The password is kept in ~/.mail-password.");
    int by = sy + 18 + 56 + 10;
    d.test = ui_button_new(d.dlg, 8, by, 120, 26, "Test connection");
    d.result = ui_label_new(d.dlg, 136, by + 5, DLG_W - 136 - 190, 16, "");
    ui_widget *ok = ui_button_new(d.dlg, DLG_W - 176, by, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, DLG_W - 88, by, 80, 26, "Cancel");
    if (d.imap == NULL || d.smtp == NULL || d.user == NULL || d.name == NULL || d.pass == NULL
        || d.check == NULL || d.page == NULL || d.html == NULL || d.remote == NULL || d.mark == NULL
        || d.sent == NULL || d.confirm == NULL || d.sig == NULL || hint == NULL || d.test == NULL
        || d.result == NULL || ok == NULL || cancel == NULL) {
        ui_widget_destroy(d.dlg);
        memset(&d, 0, sizeof d);
        return false;
    }
    ui_field_set_password(d.pass, true);
    ui_area_set_max_length(d.sig, MAIL_SIG_MAX - 1);
    char sig[MAIL_SIG_MAX];
    mail_signature_load(sig, sizeof sig);
    ui_widget_set_text(d.sig, sig);
    size_t pn = passn;
    void *okarg[3] = { conf, pass, &pn };
    ui_on(d.test, UI_CLICKED, on_test, NULL);
    ui_on(ok, UI_CLICKED, on_ok, okarg);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
    ui_window_set_default(d.dlg, ok);
    ui_window_set_cancel(d.dlg, cancel);
    ui_widget_focus(first_run ? d.user : d.imap);
    bool done = ui_dialog_run(d.dlg) == UI_ID_OK;
    memset(&d, 0, sizeof d);
    return done;
}
