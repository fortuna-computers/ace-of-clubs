// usenet_sub: the Subscribe dialog (17.20c): a pattern, Search (LIST ACTIVE on the network
// thread), the groups found (at most NET_LIST_MAX, those with "binaries" in the name left out),
// and Subscribe / Unsubscribe on the newsrc in memory.
#ifndef USENET_SUB_H
#define USENET_SUB_H

#include <stdbool.h>

#include "newsrc.h"
#include "ui.h"
#include "usenet_net.h"

// Runs the dialog over owner. Returns true when a subscription changed (the caller saves *nr
// and redraws its group list).
bool usenet_sub_run(ui_window *owner, newsrc_t *nr);

// The main window passes the LIST result here while the dialog is open.
void usenet_sub_list_done(const net_result_t *r);

#endif
