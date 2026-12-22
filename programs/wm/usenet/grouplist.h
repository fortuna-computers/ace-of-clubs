// grouplist: the server's newsgroup names, saved in $HOME/.newsgroups and seen as a tree by the
// Subscribe dialog (17.20e). The first line of the file is "# <host:port>", then one name per
// line. The names live in one buffer: there are tens of thousands of them.
// Pure: no UI, no network. Host-tested.
#ifndef USENET_GROUPLIST_H
#define USENET_GROUPLIST_H

#include <stdbool.h>
#include <stddef.h>

#define GLIST_NAME_MAX 160          // a name with its NUL (app.cur and the nodes hold as much)
#define GLIST_MAJOR_MAX 16          // names of [usenet] major that count

typedef struct {
    char server[160];               // "host:port" the list came from
    char *buf;                      // the names, each NUL-terminated
    size_t len, cap;
    size_t *off;                    // while adding
    char **names;                   // after glist_finish: sorted ('.' first), unique
    size_t n, offcap;
} glist_t;

// Adds a name, before glist_finish. Names that are not wanted are skipped with success: with
// "binaries" in them, too long, with blanks, controls, ':' or '!' (newsrc cannot hold those),
// or with an empty component. -1 with ENOMEM.
int glist_add(glist_t *l, const char *name);

// Sorts the names and drops repeats. -1 with ENOMEM.
int glist_finish(glist_t *l);

// Reads `path` into an empty list, finished. -1 with errno (ENOENT: no file; EINVAL: no header);
// the list stays empty.
int glist_load(glist_t *l, const char *path);

// Writes `path`.tmp and renames it over `path`. 0, or -1 with errno.
int glist_save(const glist_t *l, const char *path);

void glist_free(glist_t *l);

// One child of a branch: its full name is the first `len` bytes of `name`.
typedef struct {
    const char *name;
    size_t len;
    bool group;                     // it is a group itself
    size_t below;                   // groups under it
} glist_child_t;

// Return non-zero to stop.
typedef int (*glist_child_cb)(const glist_child_t *c, void *arg);

// The children of the branch `prefix` (plen bytes; 0: the top), in order, counting only the names
// that contain `filter` (any case; "": all). Returns what cb returned to stop, else 0.
int glist_children(const glist_t *l, const char *prefix, size_t plen, const char *filter,
                   glist_child_cb cb, void *arg);

// How many names contain `filter`.
size_t glist_count(const glist_t *l, const char *filter);

// Splits a [usenet] major value (names separated by spaces and/or commas) into out, in order,
// without repeats. A name with a '.', or one glist_add would skip, is left out with a line on
// stderr naming it; past `max` names the rest are left out with one line. The number kept.
int glist_parse_major(const char *val, char out[][GLIST_NAME_MAX], int max);

// Reorders the top-level children c[0..n) in place: those named in major come first, in
// major's order; the others keep their order after them. Returns how many are major.
size_t glist_order_major(glist_child_t *c, size_t n, char major[][GLIST_NAME_MAX], int nmajor);

#endif
