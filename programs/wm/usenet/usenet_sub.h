// usenet_sub: the Subscribe dialog (17.20c, a tree since 17.20e): the server's groups by
// hierarchy, from the saved list (grouplist.h) or downloaded on the network thread, a Filter,
// and Subscribe / Unsubscribe on the newsrc in memory.
#ifndef USENET_SUB_H
#define USENET_SUB_H

#include <stdbool.h>

#include "newsrc.h"
#include "ui.h"
#include "usenet_net.h"

// Runs the dialog over owner. server is "host:port" (a list saved from another one is downloaded
// again); path is where the list is saved; major is the [usenet] major value. Returns true when a subscription changed (the caller
// saves *nr and redraws its group list).
bool usenet_sub_run(ui_window *owner, newsrc_t *nr, const char *server, const char *path,
                    const char *major);

// The main window passes a LIST result here; the dialog takes r->list when it is open.
void usenet_sub_list_done(net_result_t *r);

#endif
