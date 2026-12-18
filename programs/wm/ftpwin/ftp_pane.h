// ftp_pane.h: what the two lists of the FTP window show (17.2c1): sorting, row text, path
// helpers and the local listing. Pure apart from fp_read_local; host-tested.
#ifndef FTP_PANE_H
#define FTP_PANE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ftp_list.h"

// Folders first, then the rest, each group by name without regard to case (then bytewise).
void fp_sort(ftp_entry *e, int n);
// "NAME\tSIZE\tDATE" for the list's columns. A folder, or an unknown size or date, has an
// empty cell.
void fp_row_text(const ftp_entry *e, char *out, size_t size);
// The icon kind of an entry: folders and links are opened by a double click.
bool fp_is_folder(const ftp_entry *e);
// The parent of an absolute path, string-wise ("/a/b" -> "/a", "/a" -> "/", "/" -> "/").
void fp_parent(const char *path, char *out, size_t size);
// dir + "/" + name without doubling the slash at the root. false when it does not fit.
bool fp_join(const char *dir, const char *name, char *out, size_t size);
// Whether a ".." row belongs on top: not at the root.
bool fp_has_up(const char *path);
// The entries of a local folder (no "." or ".."), unsorted: 0, or -1 and errno. Free with
// ftp_entries_free.
int fp_read_local(const char *path, ftp_entry **out, int *n);

// What to do before downloading a remote file to open it: a folder of free bytes `free`.
typedef enum { FP_OPEN_GO, FP_OPEN_ASK, FP_OPEN_NO_ROOM } fp_open_rule;
#define FP_OPEN_ASK_BYTES (1024 * 1024)
// NO_ROOM when the size is known and exceeds free; else ASK above 1 MB; else GO (unknown size: -1).
fp_open_rule fp_open_check(int64_t size, int64_t free);

#endif
