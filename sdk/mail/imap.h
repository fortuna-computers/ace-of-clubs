// IMAP4rev1 client for the mail library (task 8.18c): blocking, one connection
// per imap_t, one thread at a time. Built on mail_conn (TCP, TLS) and
// imap_parse (responses).
//
// Every call returns -1 (or NULL) with errno set and a sentence in
// imap_error(): ECONNREFUSED, EHOSTUNREACH, ETIMEDOUT, ECANCELED (the cancel
// descriptor became readable), EACCES (LOGIN refused: check the App Password),
// ENOENT (the server answered NO to another command), EPROTO (BAD, unparsable,
// or no STARTTLS offered on a plain port), EIO (connection lost: close and
// reopen), EINVAL (an argument that cannot be sent), ENOMEM. After any I/O
// error the connection is broken and every later call fails with EIO.
#pragma once
#include <stdint.h>

#include "imap_parse.h"
#include "mail_conn.h"

typedef struct imap imap_t;

// What SELECT reports.
typedef struct {
    uint32_t uidvalidity, uidnext, exists;
} imap_sel_t;

// Called once per message of a FETCH, in the server's order. m is valid only
// during the call.
typedef void (*imap_msg_cb)(void *user, const imap_fetch_t *m);

// Connects (TCP, TLS or STARTTLS), reads the greeting, and logs in with
// s->user and s->pass (LOGIN). On failure returns NULL, errno set, and a
// sentence in err.
imap_t *imap_open(const mail_server_t *s, char *err, size_t errlen);

// LIST "" "*": the folders, caller frees *out with free().
int imap_list(imap_t *m, imap_folder_t **out, size_t *n);

// SELECT of a folder by its raw (modified UTF-7) name.
int imap_select(imap_t *m, const char *raw_name, imap_sel_t *st);

// UID SEARCH: criteria such as "ALL" or "UID 10:*". *uids is allocated (free()), in
// the server's order (ascending).
int imap_search_uids(imap_t *m, const char *criteria, uint32_t **uids, size_t *n);

// UID FETCH uid_set (UID FLAGS INTERNALDATE RFC822.SIZE ENVELOPE); uid_set such as "5", "10:20" or "3,7,9".
int imap_fetch_headers(imap_t *m, const char *uid_set, imap_msg_cb cb, void *user);

// UID FETCH uid_set (UID FLAGS).
int imap_fetch_flags(imap_t *m, const char *uid_set, imap_msg_cb cb, void *user);

// UID FETCH uid (BODYSTRUCTURE): *root is a tree to free with imap_part_free().
int imap_fetch_structure(imap_t *m, uint32_t uid, mime_part_t **root);

// UID FETCH uid (BODY.PEEK[section]): the bytes go to sink as they arrive (it
// returns 0, or nonzero to stop: this call then fails with ECANCELED). section
// is "1.2", "HEADER", or "" for the whole message. At most max bytes are
// delivered. Returns 0 (all of it), 1 (cut at max), or -1.
int imap_fetch_part(imap_t *m, uint32_t uid, const char *section, size_t max,
                    int (*sink)(void *user, const char *buf, size_t n), void *user);

// UID STORE uid_set +FLAGS.SILENT / -FLAGS.SILENT (flags): "\\Seen", "\\Flagged \\Deleted".
int imap_store_flags(imap_t *m, const char *uid_set, const char *flags, bool add);

// Moves messages of the selected folder to another (raw name): UID MOVE when
// the server has MOVE, else UID COPY, +FLAGS \Deleted, and UID EXPUNGE (EXPUNGE
// without UIDPLUS).
int imap_move(imap_t *m, const char *uid_set, const char *raw_folder);

// Removes messages of the selected folder for good: +FLAGS \Deleted, then UID EXPUNGE
// (EXPUNGE without UIDPLUS, which also removes other messages already marked \Deleted).
int imap_delete(imap_t *m, const char *uid_set);

// APPEND msg[0..len) to a folder (raw name) with flags ("\\Draft \\Seen", or ""
// for none). *uid gets the new message's UID when the server answers with
// APPENDUID (UIDPLUS), else 0; uid may be NULL. Sent as a synchronizing
// literal: the command, then the bytes after the server's "+". Errors as the
// other calls (NO: ENOENT; a folder name or flags that cannot be quoted: EINVAL).
int imap_append(imap_t *m, const char *raw_folder, const char *flags,
                const char *msg, size_t len, uint32_t *uid);

int imap_noop(imap_t *m);

// The server's capability atoms (space separated), as of the last CAPABILITY.
const char *imap_caps(imap_t *m);

// LOGOUT and close. NULL is fine.
void imap_close(imap_t *m);

// The last failure: the command and the server's text, or the local reason.
const char *imap_error(imap_t *m);
