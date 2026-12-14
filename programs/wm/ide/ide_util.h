// ide_util.h -- the IDE window's pure helpers (no widgets): tree order, tab
// names, text repair. Host-tested in test/test_ide.c.
#ifndef IDE_UTIL_H
#define IDE_UTIL_H
#include <stdbool.h>
#include <stddef.h>

// One folder entry as the tree shows it.
typedef struct {
    char *name;
    bool dir;
} ide_entry;

// Whether the tree shows a name: not "", not starting with '.' (dot-files, "." and "..").
bool ide_tree_shown(const char *name);
// Folders first, then files; each group by name, ignoring ASCII case (ties by bytes).
void ide_tree_sort(ide_entry *e, size_t n);

// The tab text for paths[i] among the n open paths: its file name, or "name - parent/"
// when another open path has the same file name (parent: the folder's own name; "" for
// a file at the root, which gives "name - /").
void ide_tab_name(const char *const *paths, int n, int i, char *out, size_t size);

// A copy of len bytes as valid UTF-8, NUL-ended: each NUL or byte that doesn't start a
// valid sequence becomes U+FFFD, counted in *bad. NULL when out of memory.
char *ide_text_fix(const char *s, size_t len, size_t *bad);

#endif
