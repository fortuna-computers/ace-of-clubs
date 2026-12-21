// NNTP client for the mail library (task 17.20a): reads and posts Usenet
// articles (RFC 3977, AUTHINFO USER/PASS of RFC 4643), blocking, on mail_conn
// (TCP, TLS on port 563, timeout, cancel fd). One connection per nntp_t, used
// from one thread at a time.
//
// Every call returns 0, or -1 with errno and a one-line `why` naming the
// command and the server's text ("GROUP comp.lang.x: 411 No such group"):
// ENOENT (411, 423, 430), EACCES (480, 481, 482, 502), EPERM (440, or POST when
// the server does not allow posting), EIO (441, any other unexpected code, the
// server closed the connection), EMSGSIZE (an article over `max`, an overview
// line over 8 KB), EINVAL (an argument that cannot be sent), ENOMEM, and
// mail_conn's ETIMEDOUT, ECANCELED, EHOSTUNREACH, ECONNREFUSED, EPROTO (TLS).
// After ETIMEDOUT, ECANCELED, EIO or ENOMEM the stream may be out of step:
// close the connection and open a new one. The other errors leave it usable.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "mail_conn.h"

typedef struct {
    mconn_t c;
    bool can_post;          // greeting (or MODE READER) said 200
    mbuf_t line;            // last reply line, reused
} nntp_t;

typedef struct { long count, low, high; } nntp_group_t;

typedef struct {            // fields point into the line: valid during the callback only
    long num, bytes, lines;
    const char *subject, *from, *date, *msgid, *refs;   // raw (RFC 2047 not decoded); "" if empty
} nntp_over_t;

// Return non-zero to stop early (the rest of the reply is read and dropped).
typedef int (*nntp_over_cb)(const nntp_over_t *o, void *arg);
typedef int (*nntp_list_cb)(const char *name, long low, long high, char status, void *arg);

// Connects, reads the greeting (200: posting allowed, 201: not), sends MODE
// READER (its 200/201 wins; any other answer keeps the greeting's) and, when
// s->user is set, AUTHINFO USER and PASS. On failure the connection is closed.
int nntp_open(nntp_t *n, const mail_server_t *s, char *why, size_t whylen);

// GROUP: selects the group and gives its estimated count and article range.
int nntp_group(nntp_t *n, const char *group, nntp_group_t *out, char *why, size_t whylen);

// OVER lo-hi (XOVER when the server answers 500): cb once per overview line, in
// the server's order. An empty range (423) is success with no calls. A line
// that does not parse is skipped; a line over 8 KB makes the call fail with
// EMSGSIZE after the whole reply has been read.
int nntp_over(nntp_t *n, long lo, long hi, nntp_over_cb cb, void *arg, char *why, size_t whylen);

// LIST ACTIVE <wildmat> (all groups when wildmat is NULL or ""): cb once per
// group, at most max times (0: no limit); the rest of the list is read and dropped.
int nntp_list_active(nntp_t *n, const char *wildmat, size_t max, nntp_list_cb cb, void *arg,
                     char *why, size_t whylen);

// ARTICLE num: out is emptied, then gets the article (header, blank line, body)
// with the dot-stuffing removed and the line ends as the server sent them
// (CRLF). Over max bytes: EMSGSIZE, out empty, the connection still usable.
int nntp_article(nntp_t *n, long num, mbuf_t *out, size_t max, char *why, size_t whylen);

// POST: sends article[0..len) (a whole RFC 5322 message, see compose_build)
// with bare LF turned into CRLF, dot-stuffing, a final CRLF if missing and the
// closing ".". EPERM without sending when the server does not allow posting.
int nntp_post(nntp_t *n, const char *article, size_t len, char *why, size_t whylen);

// QUIT, then closes and frees. Safe twice, and after a failed nntp_open.
void nntp_close(nntp_t *n);

// Pure, exposed for tests: splits an overview line (CRLF allowed at its end) at
// its tabs, in place. 0, or -1 with EINVAL when it has fewer than 8 fields or
// the first is not a number. Fields past the 8th are ignored.
int nntp_over_parse(char *line, nntp_over_t *out);
