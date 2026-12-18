// ftp: what the one-shot and the interactive parts share (17.2b): messages, the password
// prompt, the progress meter and the four operations that move bytes or names.
#pragma once
#include <stdbool.h>

#include "ftp.h"

extern bool cli_quiet;     // -q: no progress meter
extern bool cli_verbose;   // -v: trace the dialog on stderr

// "ftp: " + message on stderr.
void cli_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// "ftp: WHAT: <the session's last error>" (the server's text, or "HOST: reason").
void cli_fail(const ftp_t *f, const char *what);

// Reads a password: prompt on stderr with echo off when stdin is a tty, else "" (nothing
// read). 0, or -1 if the user gave up (Ctrl-D).
int cli_read_password(const char *user, char *out, size_t size);

// ftp_open with the CLI's rules: a user without a password asks for it. Prints its own
// error. NULL on failure.
ftp_t *cli_open(const char *host, int port, const char *user, const char *pass);

// Download remote to the file local ("-": stdout). 0; -1 the session failed (errno from
// the library, not printed: the caller words it); -2 the local file failed (printed). A
// failed download removes the partial file.
int cli_get(ftp_t *f, const char *remote, const char *local);

// Upload the file local to remote. Same returns.
int cli_put(ftp_t *f, const char *local, const char *remote);

// Print the entries of path (NULL: the current folder) to stdout, in server order. 0 or -1
// (not printed).
int cli_list(ftp_t *f, const char *path, bool long_form);

// The part of path after its last '/' ("" if it ends in one).
const char *cli_base_name(const char *path);

// The interactive prompt: host/port given -> "open" first. The exit status.
int ftp_shell(const char *host, int port);
