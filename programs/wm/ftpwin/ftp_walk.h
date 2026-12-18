// ftp_walk.h: how the FTP window expands a folder into the work queue (17.2c3): a stack of
// folders still to visit (depth-first) and the rule applied to one folder's listing. Pure (the
// UI supplies the listings and the two callbacks); host-tested.
#ifndef FTP_WALK_H
#define FTP_WALK_H

#include <stdint.h>

#include "ftp_list.h"

#define FW_MAX_DEPTH 16   // levels below the folder the user picked (the 16 fds per process)

typedef struct {
    char *remote, *local;   // the same folder on the server and on this side ("" when unused)
    int depth;              // 1 for a folder the user picked
} fw_dir;

typedef struct fw fw;

// What the walk found, in the order it must be acted on. A callback returns 0, or -1 to
// abandon the folder (fw_fold stops and returns -1).
typedef struct {
    int (*folder)(void *ctx, const char *remote, const char *local);              // a sub-folder
    int (*file)(void *ctx, const char *remote, const char *local, int64_t size);  // a file
} fw_ops;

fw *fw_new(void);
void fw_free(fw *w);
// Visit this folder later (paths copied). -1 and errno ELOOP when depth > FW_MAX_DEPTH
// (counted in fw_too_deep), ENOMEM.
int fw_push(fw *w, const char *remote, const char *local, int depth);
// The next folder (the newest pushed: depth-first); the caller frees it with fw_dir_free.
int fw_pop(fw *w, fw_dir *out);   // 1, or 0 when none is left
void fw_dir_free(fw_dir *d);
// Fold the listing e[0..n) of d: each file goes to ops->file, each folder to ops->folder and is
// pushed; links and other kinds are skipped and counted.
int fw_fold(fw *w, const fw_dir *d, const ftp_entry *e, int n, const fw_ops *ops, void *ctx);
int fw_skipped(const fw *w);    // links and other kinds
int fw_too_deep(const fw *w);   // folders not entered because of FW_MAX_DEPTH
int fw_pending(const fw *w);

#endif
