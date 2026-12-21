// FTP client session, SDK FTP library (17.2a2): connect, log in, list, get, put and the small
// commands, over passive-mode FTP. Every call blocks, with a timeout and a cancel fd.
// Behavior and errors: doc/developer/lib-ftp.md.
#pragma once
#include <stdint.h>
#include <stdio.h>

#include "ftp_list.h"
#include "ftp_reply.h"
#include "ftp_url.h"

typedef struct ftp ftp_t;

#define FTP_TIMEOUT_MS   15000   // connect and each reply
#define FTP_DATA_IDLE_MS 30000   // a data connection with no bytes moving

// Connect, read the greeting, log in (user NULL or "": anonymous / "anonymous@"; pass NULL:
// none sent unless the server asks with 331, then ""), FEAT, OPTS UTF8 ON when listed,
// TYPE I. timeout_ms <= 0: FTP_TIMEOUT_MS. cancel_fd as http_run's (-1: none; the byte
// is left unread). NULL with errno and err set ("HOST: reason" or the server's text).
ftp_t *ftp_open(const char *host, int port, const char *user, const char *pass,
                int timeout_ms, int cancel_fd, char *err, size_t err_size);

// QUIT (waits at most 1 s for its reply), close, free. NULL is fine.
void ftp_close(ftp_t *f);

// The last failure's text (the server's reply, or "HOST: reason"); "" if none.
const char *ftp_error(const ftp_t *f);

// Change the cancel fd for the next calls (the GUI's worker gets a new one per job).
void ftp_set_cancel_fd(ftp_t *f, int cancel_fd);

// Print each command and reply line to out ("> CMD", "< 220 ..."), the password as
// "PASS ****" (NULL: off).
void ftp_set_trace(ftp_t *f, FILE *out);

// How long a data connection may move no byte before ETIMEDOUT (default FTP_DATA_IDLE_MS).
void ftp_set_data_idle_ms(ftp_t *f, int ms);

// Progress: done bytes, total (-1: unknown). Nonzero return aborts with ECANCELED.
typedef int (*ftp_progress_cb)(int64_t done, int64_t total, void *ctx);

// The list of path (NULL: the current folder) in *out (n entries, free with
// ftp_entries_free), server order. *skipped (may be NULL) = lines no format matched.
int ftp_list(ftp_t *f, const char *path, ftp_entry **out, int *n, int *skipped);

// RETR remote into fd (written fully; short writes retried), total from SIZE when it
// answers. PUT reads fd to EOF and STORs it; total from fstat when fd is a regular file.
int ftp_get(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx);
int ftp_put(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx);

// PWD into out (the quoted path, "" doubled as " decoded).
int ftp_pwd(ftp_t *f, char *out, size_t size);
int ftp_cwd(ftp_t *f, const char *path);
int ftp_mkdir(ftp_t *f, const char *path);
int ftp_rmdir(ftp_t *f, const char *path);
int ftp_delete(ftp_t *f, const char *path);
int ftp_rename(ftp_t *f, const char *from, const char *to);   // RNFR + RNTO
int64_t ftp_size(ftp_t *f, const char *path);                 // -1 and errno if unknown
