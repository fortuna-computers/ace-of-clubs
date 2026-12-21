// newsrc: the read state of the newsreader, in the standard `.newsrc` format (17.20b):
//   group: 1-1000,1005      subscribed, these articles read
//   group! 1-12             unsubscribed (the ranges are kept)
// Any other line (blank, `options ...`, unknown) is kept as it is and written back in place.
// Pure: no UI, no network. Host-tested.
#ifndef USENET_NEWSRC_H
#define USENET_NEWSRC_H

#include <stdbool.h>
#include <stddef.h>

typedef struct { long lo, hi; } nr_range_t;     // articles lo..hi, both read

typedef struct {
    char *name;
    bool subscribed;
    nr_range_t *r;                              // sorted, apart (never touching), lo <= hi
    size_t n, cap;
} nr_group_t;

typedef struct {
    struct nr_entry *e;                         // lines in file order (a group or a kept line)
    size_t n, cap;
} newsrc_t;

// Reads `path`. A missing file is an empty newsrc (0). -1 with errno on any other error or ENOMEM.
// A range that does not parse is dropped; the rest of its line stays.
int newsrc_load(newsrc_t *nr, const char *path);

// Writes `path`.tmp and renames it over `path`. 0, or -1 with errno.
int newsrc_save(const newsrc_t *nr, const char *path);

void newsrc_free(newsrc_t *nr);

// The group `name` (case-sensitive), NULL when the file has no line for it. A group that is not
// in the file is unsubscribed with nothing read.
nr_group_t *newsrc_find(const newsrc_t *nr, const char *name);

// The i-th group line (0-based, file order), NULL past the last.
nr_group_t *newsrc_group_at(const newsrc_t *nr, size_t i);

// Subscribes `name`, adding a line at the end when it has none. NULL with errno ENOMEM or EINVAL
// (an empty name or one with a blank, colon or `!`).
nr_group_t *newsrc_subscribe(newsrc_t *nr, const char *name);

// The ranges are kept. Unknown group: nothing happens.
void newsrc_unsubscribe(newsrc_t *nr, const char *name);

bool newsrc_is_read(const nr_group_t *g, long num);

// Marks article `num` read (read = true) or unread. 0, or -1 with ENOMEM.
int newsrc_mark(nr_group_t *g, long num, bool read);

// Marks 1..num read: "Mark group read" (num = the group's high), and, with low - 1, the
// articles the server no longer has, which keeps the saved line short.
int newsrc_mark_upto(nr_group_t *g, long num);

// How many of low..high are not read. g may be NULL (nothing read).
long newsrc_unread(const nr_group_t *g, long low, long high);

#endif
