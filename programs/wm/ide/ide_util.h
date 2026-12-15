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

// A new project's name: 1-63 bytes, not "." or "..", no '/' or control character.
bool ide_name_ok(const char *name);

// path relative to root (both absolute, root without a trailing '/'), in out: the empty
// string for root itself. 0, or -1 when path is not root or below it, or out is too small.
int ide_rel_path(const char *root, const char *path, char *out, size_t size);

// A Markdown link as the absolute path it names, relative to the file `from` (absolute):
// "#anchor" and "?query" dropped, "." and ".." folded. 0, or -1 when it is not a local
// .md / .markdown file (empty, a "scheme:" link, another extension) or doesn't fit.
int ide_md_link_path(const char *from, const char *link, char *out, size_t size);

// Split s in place on blanks (spaces and tabs) into words: out[i] points into s for the first
// max words. Returns the number of words (more than max: the extra ones were not stored).
size_t ide_split_args(char *s, char **out, size_t max);

// One line of `git status --porcelain` (no newline): the path when its two-letter code is a
// conflict (UU, AA, DU, UD), else NULL. The path is the rest of the line after
// "XY "; it points into line.
const char *ide_porcelain_conflict(const char *line);

#endif
