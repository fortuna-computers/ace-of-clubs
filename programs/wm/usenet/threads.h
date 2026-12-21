// threads: the thread tree of a group's overview (17.20b). From each article's Message-ID and
// References it finds the parent, then lists the articles depth-first for the tree widget.
// Pure: no UI, no network. Host-tested.
#ifndef USENET_THREADS_H
#define USENET_THREADS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct {
    const char *msgid;          // "<id@host>"; "" when the server sent none
    const char *refs;           // References header: ids separated by blanks; "" when none
    time_t date;                // 0 when unknown
} thr_in_t;

typedef struct {
    int idx;                    // index into the input array
    int depth;                  // 0 for a root
} thr_row_t;

// The parent of an article is the last id of its References that is in the set (so an unknown
// id, or a grandparent when the parent is missing, is skipped), else it is a root. A cycle
// (bad References) makes all its articles roots. Roots come newest thread first (a thread is as
// new as its newest article); children come oldest first. Duplicate Message-IDs: the first
// one is the parent others point to.
//
// parent[0..n) gets the parent index or -1; rows[0..n) gets every article once, in display
// order (a parent before its children). 0, or -1 with ENOMEM.
int threads_build(const thr_in_t *in, size_t n, int *parent, thr_row_t *rows);

// An RFC 5322 date ("Tue, 1 Jan 2024 10:00:00 +0200", the weekday and the seconds optional,
// two-digit years, UT/GMT/Z and the US zone names, a trailing "(comment)") as seconds since the
// epoch, UTC. 0 when it does not parse.
int64_t threads_parse_date(const char *s);

#endif
