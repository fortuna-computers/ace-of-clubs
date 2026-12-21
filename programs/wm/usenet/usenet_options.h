// usenet_options: the Options dialog (17.20c): server, account, name and address, articles
// per load, signature, and a Test connection button that runs on the network thread.
#ifndef USENET_OPTIONS_H
#define USENET_OPTIONS_H

#include <stdbool.h>
#include <stddef.h>

#include "ui.h"
#include "usenet_conf.h"
#include "usenet_net.h"

// Runs the dialog over owner with the current values. On OK the values are checked and saved
// (the [usenet] keys, the password file, the signature file), *conf and pass hold them and it
// returns true. Cancel: false, nothing changes. A plain port with a user asks first: the password
// would go in clear.
bool usenet_options_run(ui_window *owner, usenet_conf_t *conf, char *pass, size_t passn, bool first_run);

// The main window passes the TEST result here while the dialog is open.
void usenet_options_test_done(const net_result_t *r);

#endif
