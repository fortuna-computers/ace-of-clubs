// Message composer for the mail library (task 8.18d): builds an RFC 5322 / MIME
// message from a struct, parses address lists, and prepares reply and forward
// text. No network; it reads the attachment files. Host-tested.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "mail_conn.h"      // mbuf_t

// An attachment already in memory (a forwarded original's, or a reopened draft's).
typedef struct {
    const char *name;           // file name shown, UTF-8
    const char *type;           // "image/png"; NULL: compose_mime_type(name)
    const void *data;
    size_t len;
} compose_part_t;

typedef struct {
    const char *from_name;      // display name, UTF-8 (may be NULL or "")
    const char *from_addr;      // "me@example.com"
    const char *to;             // address list as typed: `a@b, "Name, X" <c@d>`; may be empty with newsgroups
    const char *newsgroups;     // a Usenet article (17.20d): "comp.lang.c,comp.test", written as a Newsgroups
                                // header after From; NULL or "": a mail message
    const char *cc;             // same; NULL or ""
    const char *subject;        // UTF-8
    const char *in_reply_to;    // "<id@host>" of the message answered; NULL for a new message
    const char *references;     // the References header value for a reply; NULL: in_reply_to alone
    const char *body;           // UTF-8, any line ends
    const char *const *attach;  // file paths
    size_t nattach;
    const compose_part_t *parts;    // sent after the files; both count toward COMPOSE_MAX_ATTACH
    size_t nparts;
    bool draft;                 // a draft: To and Cc may be empty (a bad address is still EINVAL)
    const char *message_id;     // "<id@host>" used as is; NULL: a new one (a draft saved again keeps its own)
    time_t now;                 // the Date; 0: the current time (a field for tests)
} compose_t;

// One mailbox of an address list.
typedef struct {
    char name[128];             // display name, quotes removed; "" if none
    char addr[256];             // "user@host"
} compose_addr_t;

// Parses `a@b, "Name, X" <c@d>; Other <e@f>` (comma or semicolon separated;
// quoted names, a bare address and name-plus-<address> forms; (comments) are
// dropped). Fills out[0..max) and returns the count (0 for an empty list), or
// -1 with errno EINVAL (an entry with no usable address) or E2BIG (more than max).
int compose_parse_addrs(const char *list, compose_addr_t *out, size_t max);

// Largest total size of attachments before encoding (the device has little RAM).
#define COMPOSE_MAX_ATTACH (6u * 1024 * 1024)

// Builds the whole message (CRLF line ends, ready for smtp_send) into *out,
// which the caller frees with mbuf_free. Headers: Date, Message-ID, From, To,
// Cc, Subject, In-Reply-To, References, MIME-Version, Content-Type... Names and
// the subject are RFC 2047 encoded when not ASCII; the body is 7bit or
// quoted-printable; attachments make a multipart/mixed with base64 parts.
// Returns 0, or -1 with errno (EINVAL: no sender, no recipient or a bad address;
// a draft may have no recipient;
// ENOENT/EACCES/...: an attachment file that cannot be read; EFBIG: attachments over
// COMPOSE_MAX_ATTACH; ENOMEM) and a sentence in err naming the input.
int compose_build(const compose_t *c, mbuf_t *out, char *err, size_t errlen);

// A text/plain body quoted for a reply: "On <date>, <who> wrote:\n> line\n...".
// Returns a malloc'd string, NULL on ENOMEM.
char *compose_reply_quote(const char *date, const char *who, const char *body);

// A forwarded body: a "---------- Forwarded message ----------" block with the
// original From, Date, Subject and To, a blank line and the original text.
char *compose_forward(const char *from, const char *date, const char *subject, const char *to,
                      const char *body);

// A file's content type from its extension (".png" -> "image/png"); anything
// unknown is "application/octet-stream". Never NULL.
const char *compose_mime_type(const char *filename);
