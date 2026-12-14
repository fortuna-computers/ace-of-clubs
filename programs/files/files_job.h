// files_job.h: runs one file job (files_ops.h) inside the UI: steps it from
// a 0 ms timer so the window stays live, shows a modal progress dialog once
// it has run 500 ms, asks about name clashes, and reports the end. One job
// at a time.
#ifndef FILES_JOB_H
#define FILES_JOB_H

#include <stdbool.h>

#include "files_ops.h"
#include "ui.h"

// The job ended: FJ_DONE, FJ_FAILED (err and the path that failed) or
// FJ_CANCELLED. The job is already freed; starting another one is allowed.
typedef void (*fjob_done_cb)(fj_state st, int err, const char *path, void *user);

// Start a job over owner's window (dialogs go over it). -1 and errno: EBUSY
// (one runs), or what fj_new gives. done is called once, never from here.
int fjob_start(ui_window *owner, fj_kind kind, const char *const *srcs, int n, const char *dest,
               fjob_done_cb done, void *user);
bool fjob_busy(void);
// "Copying", "Moving" or "Deleting" for the running job (the status bar).
const char *fjob_verb(void);
// Drop the running job without a callback (the program is exiting).
void fjob_abort(void);

#endif
