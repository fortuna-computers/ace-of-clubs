// ftp_job.h: the FTP window's worker (17.2c1). One thread owns the ftp_t and runs one request
// at a time, so the UI never blocks on the network; no UI calls in here. The UI watches
// *msg_fd and reads whole fj_msg values from it.
#ifndef FTP_JOB_H
#define FTP_JOB_H

#include <stddef.h>
#include <stdint.h>

#include "ftp.h"

typedef enum {
    FJ_CONNECT,   // log in (replaces the session); on DONE the text is PWD
    FJ_LIST,      // a = path (NULL: the current folder); on DONE the entries
    FJ_GET,       // a = remote path, fd = local file to write (not closed here)
    FJ_PUT,       // a = remote path, fd = local file to read (not closed here)
    FJ_MKDIR,     // a
    FJ_RMDIR,     // a
    FJ_DELETE,    // a
    FJ_RENAME,    // a -> b
} fj_op;

// a and b are copied; the caller keeps its strings.
typedef struct {
    fj_op op;
    const char *a, *b;
    int fd;
} fj_req;

typedef enum { FJ_PROGRESS, FJ_DONE, FJ_FAILED, FJ_CANCELLED } fj_kind;
// What the pipe carries. done/total: bytes of a transfer (total -1: unknown); for FJ_DONE
// of a transfer, done is the byte count.
typedef struct {
    fj_kind kind;
    int64_t done, total;
} fj_msg;

typedef struct ftp_job ftp_job;

// A worker for one server (16 KB thread stack). The login happens with FJ_CONNECT. NULL and
// errno on failure. *msg_fd: the read end of the message pipe (owned by the job).
ftp_job *ftp_job_new(const char *host, int port, const char *user, const char *pass, int *msg_fd);
// Start a request: 0, or -1 with EBUSY while one runs (EINVAL: bad op or missing path).
int ftp_job_submit(ftp_job *j, const fj_req *r);
// Cancel the running request (no effect when idle): it ends with FJ_CANCELLED.
void ftp_job_cancel(ftp_job *j);
// After DONE, FAILED or CANCELLED (read from msg_fd): the list in *entries / *n (caller
// frees with ftp_entries_free; either pointer may be NULL), and text: the error for FAILED,
// the working folder for a DONE FJ_CONNECT, else "".
void ftp_job_result(ftp_job *j, ftp_entry **entries, int *n, char *text, size_t text_size);
// Cancel, join the thread, close the session and the pipes.
void ftp_job_free(ftp_job *j);

#endif
