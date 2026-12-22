// usenet_options: see usenet_options.h.
#include "usenet_options.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mail_conf.h"

#define DLG_W 480
#define DLG_H 322
#define ROW 28
#define LBL_W 118

static struct {
    ui_window *dlg;
    ui_widget *server, *user, *pass, *name, *email, *page, *sig, *test, *result;
    bool testing;
} d;

static void read_fields(usenet_conf_t *c, char *pass, size_t passn)
{
    snprintf(c->server, sizeof c->server, "%s", ui_widget_text(d.server));
    snprintf(c->user, sizeof c->user, "%s", ui_widget_text(d.user));
    snprintf(c->name, sizeof c->name, "%s", ui_widget_text(d.name));
    snprintf(c->email, sizeof c->email, "%s", ui_widget_text(d.email));
    snprintf(pass, passn, "%s", ui_widget_text(d.pass));
    // A number field that is not a number is -1: usenet_conf_check names it.
    char *end;
    const char *s = ui_widget_text(d.page);
    long v = strtol(s, &end, 10);
    c->page = (end != s && *end == '\0') ? (int)v : -1;
}

static void on_test(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    usenet_conf_t c;
    char pass[USENET_PASS_MAX];
    read_fields(&c, pass, sizeof pass);
    net_job_t j = { .kind = NJ_TEST };
    if (mail_hostport(c.server, USENET_DEFAULT_PORT, j.host, sizeof j.host, &j.port) < 0) {
        ui_widget_set_text(d.result, "The server is not a host name or host:port.");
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

void usenet_options_test_done(const net_result_t *r)
{
    if (!d.testing || d.dlg == NULL)
        return;
    d.testing = false;
    ui_widget_enable(d.test, true);
    if (r->err == 0) {
        ui_widget_set_text(d.result, r->can_post ? "Connected: posting is allowed."
                                                 : "Connected: this server does not allow posting.");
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
    usenet_conf_t *conf = ((void **)user)[0];
    char *pass = ((void **)user)[1];
    size_t passn = *(size_t *)((void **)user)[2];
    usenet_conf_t c = *conf;            // keeps what the dialog has no field for
    char np[USENET_PASS_MAX], why[240], host[128];
    int port;
    read_fields(&c, np, sizeof np);
    if (usenet_conf_check(&c, why, sizeof why) < 0) {
        ui_message_box_run(d.dlg, "Usenet options", why, UI_MB_OK | UI_MB_WARNING);
        return;
    }
    // A password on a plain port is sent as typed (no STARTTLS here).
    if (c.user[0] != '\0' && mail_hostport(c.server, USENET_DEFAULT_PORT, host, sizeof host, &port) == 0
        && port != USENET_DEFAULT_PORT
        && ui_message_box_run(d.dlg, "Usenet options",
                              "Only port 563 is encrypted. On this port your password goes over the "
                              "network in clear. Save anyway?",
                              UI_MB_YES_NO | UI_MB_WARNING | UI_MB_DEFAULT2) != UI_ID_YES) {
        memset(np, 0, sizeof np);
        return;
    }
    if (usenet_conf_save(&c) < 0) {
        snprintf(why, sizeof why, "The settings could not be saved: %s.", strerror(errno));
        ui_message_box_run(d.dlg, "Usenet options", why, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    if (usenet_password_save(np) < 0) {
        snprintf(why, sizeof why, "The password could not be saved (it is used until you quit): %s.", strerror(errno));
        ui_message_box_run(d.dlg, "Usenet options", why, UI_MB_OK | UI_MB_WARNING);
    }
    if (usenet_signature_save(ui_widget_text(d.sig)) < 0) {
        snprintf(why, sizeof why, "The signature could not be saved: %s.", strerror(errno));
        ui_message_box_run(d.dlg, "Usenet options", why, UI_MB_OK | UI_MB_WARNING);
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

bool usenet_options_run(ui_window *owner, usenet_conf_t *conf, char *pass, size_t passn, bool first_run)
{
    memset(&d, 0, sizeof d);
    d.dlg = ui_dialog_new(owner, "Usenet options", DLG_W, DLG_H, 0);
    if (d.dlg == NULL)
        return false;
    char num[16];
    const int fw = 250;
    int y = 8;
    d.server = row(y, "Server:", fw, conf->server, sizeof conf->server - 1);
    d.user = row(y += ROW, "User (optional):", fw, conf->user, sizeof conf->user - 1);
    d.pass = row(y += ROW, "Password:", fw, pass, USENET_PASS_MAX - 1);
    d.name = row(y += ROW, "Your name:", fw, conf->name, sizeof conf->name - 1);
    d.email = row(y += ROW, "Your address:", fw, conf->email, sizeof conf->email - 1);
    snprintf(num, sizeof num, "%d", conf->page);
    d.page = row(y += ROW, "Per load:", 60, num, 4);
    int sy = y + ROW + 4;
    ui_label_new(d.dlg, 8, sy, 200, 16, "Signature:");
    d.sig = ui_area_new(d.dlg, 8, sy + 18, DLG_W - 16, 56, 0);
    ui_label_new(d.dlg, 8 + LBL_W + 70, y + 4, DLG_W - LBL_W - 86, 16,
                 first_run ? "Eternal September: free account at eternal-september.org."
                           : "The password is kept in ~/.usenet-password.");
    int by = sy + 18 + 56 + 10;
    d.test = ui_button_new(d.dlg, 8, by, 120, 26, "Test connection");
    d.result = ui_label_new(d.dlg, 136, by + 5, DLG_W - 136 - 190, 16, "");
    ui_widget *ok = ui_button_new(d.dlg, DLG_W - 176, by, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, DLG_W - 88, by, 80, 26, "Cancel");
    if (d.server == NULL || d.user == NULL || d.pass == NULL || d.name == NULL || d.email == NULL
        || d.page == NULL || d.sig == NULL || d.test == NULL || d.result == NULL || ok == NULL
        || cancel == NULL) {
        ui_widget_destroy(d.dlg);
        memset(&d, 0, sizeof d);
        return false;
    }
    ui_field_set_password(d.pass, true);
    ui_area_set_max_length(d.sig, USENET_SIG_MAX - 1);
    char sig[USENET_SIG_MAX];
    usenet_signature_load(sig, sizeof sig);
    ui_widget_set_text(d.sig, sig);
    size_t pn = passn;
    void *okarg[3] = { conf, pass, &pn };
    ui_on(d.test, UI_CLICKED, on_test, NULL);
    ui_on(ok, UI_CLICKED, on_ok, okarg);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
    ui_window_set_default(d.dlg, ok);
    ui_window_set_cancel(d.dlg, cancel);
    ui_widget_focus(first_run ? d.name : d.server);
    bool done = ui_dialog_run(d.dlg) == UI_ID_OK;
    memset(&d, 0, sizeof d);
    return done;
}
