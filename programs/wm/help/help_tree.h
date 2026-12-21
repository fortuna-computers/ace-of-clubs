// help_tree.h: the tree of doc pages that Help shows, built from doc/README.md.
#ifndef HELP_TREE_H
#define HELP_TREE_H

#include <stddef.h>

typedef struct help_node {
    char *text;                 // the link text (UTF-8, inline markup dropped)
    char *page;                 // the link target as written ("user/volumes.md", "#x" kept)
    struct help_node *child;    // first child, NULL: a leaf
    struct help_node *next;     // next sibling
} help_node;

// Parses md (len bytes) and returns the first node of its first top-level list
// of links. NULL with errno EINVAL when there is no such list; NULL with errno
// ENOMEM when memory runs out. Free the result with help_tree_free.
help_node *help_tree_parse(const char *md, size_t len);

void help_tree_free(help_node *n);

// The first node, depth-first, whose page equals page; NULL when none does.
const help_node *help_tree_find(const help_node *n, const char *page);

#endif
