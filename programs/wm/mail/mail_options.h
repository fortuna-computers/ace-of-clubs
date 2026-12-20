// mail_options: the Options dialog (17.4c1): servers, account, behaviour, signature and a
// Test connection button that runs on the network thread.
#ifndef MAIL_OPTIONS_H
#define MAIL_OPTIONS_H

#include <stdbool.h>

#include "mail_conf.h"
#include "mail_net.h"
#include "ui.h"

// Runs the dialog over owner with the current values. On OK the values are checked and
// saved (the [mail] keys, the password file, the signature file), *conf and pass hold them,
// and it returns true. Cancel: false, nothing changes. first_run adds the Gmail hint.
bool options_run(ui_window *owner, mail_conf_t *conf, char *pass, size_t passn, bool first_run);

// The mail window passes the TEST result here while the dialog is open.
void options_test_done(const net_result_t *r);

#endif
