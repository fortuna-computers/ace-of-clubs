// ftp_conn.c: see ftp_conn.h.
#include "ftp_conn.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    ui_window *dlg;
    ui_widget *host, *port, *user, *pass, *msg;
    ui_widget *ok;
    fc_params *out;   // filled when OK is pressed: the widgets are gone after the dialog ends
} d;

static void on_button(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    if (user != NULL) {
        char *end;
        long port = strtol(ui_widget_text(d.port), &end, 10);
        if (ui_widget_text(d.host)[0] == '\0') {
            ui_widget_set_text(d.msg, "Type the server's name or address.");
            ui_widget_focus(d.host);
            return;
        }
        if (*ui_widget_text(d.port) == '\0' || *end != '\0' || port < 1 || port > 65535) {
            ui_widget_set_text(d.msg, "The port is a number from 1 to 65535.");
            ui_widget_focus(d.port);
            return;
        }
    }
    if (user != NULL) {
        snprintf(d.out->host, sizeof d.out->host, "%s", ui_widget_text(d.host));
        d.out->port = atoi(ui_widget_text(d.port));
        snprintf(d.out->user, sizeof d.out->user, "%s", ui_widget_text(d.user));
        snprintf(d.out->pass, sizeof d.out->pass, "%s", ui_widget_text(d.pass));
    }
    ui_dialog_end(d.dlg, user != NULL ? UI_ID_OK : UI_ID_CANCEL);
}

bool fc_dialog(ui_window *owner, fc_params *p, bool focus_pass)
{
    d.out = p;
    d.dlg = ui_dialog_new(owner, "Connect to an FTP server", 340, 190, 0);
    if (d.dlg == NULL)
        return false;
    ui_label_new(d.dlg, 8, 14, 90, 16, "Host:");
    d.host = ui_field_new(d.dlg, 104, 10, 228, 0);
    ui_label_new(d.dlg, 8, 44, 90, 16, "Port:");
    d.port = ui_field_new(d.dlg, 104, 40, 60, 0);
    ui_label_new(d.dlg, 8, 74, 90, 16, "User:");
    d.user = ui_field_new(d.dlg, 104, 70, 228, 0);
    ui_label_new(d.dlg, 8, 104, 90, 16, "Password:");
    d.pass = ui_field_new(d.dlg, 104, 100, 228, 0);
    d.msg = ui_label_new(d.dlg, 8, 132, 324, 16, "Empty user: anonymous login.");
    d.ok = ui_button_new(d.dlg, 162, 156, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, 252, 156, 80, 26, "Cancel");
    if (d.host == NULL || d.port == NULL || d.user == NULL || d.pass == NULL || d.msg == NULL
        || d.ok == NULL || cancel == NULL) {
        ui_widget_destroy(d.dlg);
        return false;
    }
    ui_field_set_max_length(d.host, sizeof p->host - 1);
    ui_field_set_max_length(d.port, 5);
    ui_field_set_max_length(d.user, sizeof p->user - 1);
    ui_field_set_max_length(d.pass, sizeof p->pass - 1);
    ui_field_set_password(d.pass, true);
    char port[16];
    snprintf(port, sizeof port, "%d", p->port > 0 ? p->port : 21);
    ui_widget_set_text(d.host, p->host);
    ui_widget_set_text(d.port, port);
    ui_widget_set_text(d.user, p->user);
    ui_widget_set_text(d.pass, p->pass);
    ui_on(d.ok, UI_CLICKED, on_button, d.ok);
    ui_on(cancel, UI_CLICKED, on_button, NULL);
    ui_window_set_default(d.dlg, d.ok);
    ui_window_set_cancel(d.dlg, cancel);
    ui_widget_focus(focus_pass ? d.pass : p->host[0] != '\0' ? d.user : d.host);
    return ui_dialog_run(d.dlg) == UI_ID_OK;
}
