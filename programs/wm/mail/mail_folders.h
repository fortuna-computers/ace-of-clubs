// mail_folders: how the server's folders are shown (17.4c1): a tree by the LIST delimiter,
// special folders first. Pure: no UI, no network.
#ifndef MAIL_FOLDERS_H
#define MAIL_FOLDERS_H

#include <stddef.h>

#include "imap_parse.h"

// One row of the tree, in display order (a parent before its children).
typedef struct {
    int folder;             // index in the LIST result, -1: a parent the server did not list
    int depth;              // 0: top level
    char name[256];         // the last name component, as shown
} fnode_t;

// Orders folders into display rows. Siblings: INBOX, Drafts, Sent, Archive or All Mail,
// Trash, Junk, then the others A-Z (case-blind). A name whose parent is not in the list
// gets a row for it (folder -1). *out is allocated (free()). 0, or -1 with errno (ENOMEM).
int folders_tree(const imap_folder_t *f, size_t n, fnode_t **out, size_t *nout);

// The special folders the actions use.
typedef enum { FR_TRASH, FR_ARCHIVE, FR_DRAFTS, FR_SENT } folder_role_t;

// The index in f of the folder that plays the role, or -1. First the server's LIST attribute
// (Archive: \Archive, else \All), then the usual names: Trash "[Gmail]/Trash", "Trash",
// "INBOX.Trash"; Archive "Archive"; Drafts "Drafts", "INBOX.Drafts"; Sent "Sent", "INBOX.Sent"
// (case-blind, on the decoded name). A \Noselect folder never plays a role.
int folders_find_role(const imap_folder_t *f, size_t n, folder_role_t role);

#endif
