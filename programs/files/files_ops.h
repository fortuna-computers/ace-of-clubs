// files_ops.h: the file manager's copy / move / delete engine, stepwise so the
// program can drive it from a timer. One job = one Paste, drop or Delete over
// a list of sources. Plain POSIX, no UI.
//
// Phases: scan (walks the sources, counts bytes and entries) then work. The
// walk never holds a DIR across steps and the work holds at most two fds (the
// source and destination file of the file being copied).
#ifndef FILES_OPS_H
#define FILES_OPS_H

#define FJ_STEP 4096   // bytes of work in one fj_step

typedef enum { FJ_COPY, FJ_MOVE_RENAME, FJ_MOVE_COPY, FJ_DELETE } fj_kind;
typedef enum { FJ_MORE, FJ_DONE, FJ_ASK, FJ_FAILED, FJ_CANCELLED } fj_state;
typedef enum { FJ_REPLACE, FJ_SKIP, FJ_STOP } fj_reply;
typedef struct fj_job fj_job;

// srcs: absolute paths (copied); dest: the folder (NULL for FJ_DELETE).
// NULL with errno EINVAL (bad kind, no sources, dest missing for a copy or
// move) or ENOMEM.
fj_job *fj_new(fj_kind kind, const char *const *srcs, int n, const char *dest);
// One step: at most FJ_STEP bytes of work. After FJ_DONE, FJ_FAILED or
// FJ_CANCELLED it returns the same state. FJ_ASK repeats until fj_answer.
fj_state fj_step(fj_job *j);
// FJ_ASK: the destination that already exists.
const char *fj_clash(const fj_job *j);
// After FJ_ASK. REPLACE overwrites a file (a folder is merged into: the files
// inside ask again), SKIP leaves that item alone, STOP ends as FJ_CANCELLED.
void fj_answer(fj_job *j, fj_reply r);
// The next step cleans up (closes and removes the partial file) and returns
// FJ_CANCELLED.
void fj_cancel(fj_job *j);
// Bytes done / total (known after the scan, 0 before; a delete counts one per
// entry) and the path being worked on (NULL before the first step).
void fj_progress(const fj_job *j, long long *done, long long *total, const char **current);
// FJ_FAILED: the errno, and in *path the path that failed (may be NULL).
int fj_error(const fj_job *j, const char **path);
void fj_free(fj_job *j);

#endif
