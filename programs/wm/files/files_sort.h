// files_sort.h: the entries of a folder and the order the file manager shows them in.
#ifndef FILES_SORT_H
#define FILES_SORT_H

#include <stdbool.h>
#include <sys/types.h>
#include <time.h>

typedef struct {
    char *name;
    bool is_dir;
    bool is_exec;    // a file with the owner's execute bit
    off_t size;      // files only
    time_t mtime;    // 0: unknown (a ROM file)
} fv_entry;

// The list's columns, in the order of the header.
enum { FS_NAME, FS_SIZE, FS_MODIFIED };

// Sort e[0..n) by column col (FS_*), descending or not. Folders stay first in both
// directions and go by name (ascending) whatever the column. Names compare without
// regard to case; ties go by name; a file with no date (mtime 0) goes last.
void fs_sort(fv_entry *e, int n, int col, bool desc);

#endif
