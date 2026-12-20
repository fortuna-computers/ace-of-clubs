// files_sort.c: see files_sort.h.
#include "files_sort.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

// qsort has no context argument: the order is set around the call (single thread).
static int sort_col;
static bool sort_desc;

static int by_name(const fv_entry *x, const fv_entry *y)
{
    int c = strcasecmp(x->name, y->name);
    return c != 0 ? c : strcmp(x->name, y->name);
}

static int compare(const void *a, const void *b)
{
    const fv_entry *x = a, *y = b;
    if (x->is_dir != y->is_dir)
        return x->is_dir ? -1 : 1;
    if (x->is_dir)
        return sort_col == FS_NAME && sort_desc ? -by_name(x, y) : by_name(x, y);
    int c = 0;
    if (sort_col == FS_SIZE)
        c = (x->size > y->size) - (x->size < y->size);
    else if (sort_col == FS_MODIFIED) {
        if (x->mtime == 0 || y->mtime == 0) {    // unknown dates last, in both directions
            if (x->mtime != y->mtime)
                return x->mtime == 0 ? 1 : -1;
        } else
            c = (x->mtime > y->mtime) - (x->mtime < y->mtime);
    }
    if (c == 0) {
        c = by_name(x, y);
        if (sort_col == FS_NAME)
            return sort_desc ? -c : c;
        return c;    // ties stay by name ascending
    }
    return sort_desc ? -c : c;
}

void fs_sort(fv_entry *e, int n, int col, bool desc)
{
    sort_col = col;
    sort_desc = desc;
    qsort(e, (size_t)n, sizeof *e, compare);
}
