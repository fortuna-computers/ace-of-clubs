// mail_move: the "Move to..." dialog (17.4c3): the folder tree, OK and Cancel.
#ifndef MAIL_MOVE_H
#define MAIL_MOVE_H

#include <stddef.h>

#include "imap_parse.h"
#include "ui.h"

// Runs the dialog over owner. The tree is the window's (folders_tree); a folder the server
// cannot select is shown but not choosable, and neither is the folder at index `from` (-1:
// none). Returns the index in f of the chosen folder, or -1 for Cancel (or an error).
int move_pick(ui_window *owner, const imap_folder_t *f, size_t n, int from);

#endif
