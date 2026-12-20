// mail_reply: what the Compose window starts with (17.4c4): the recipients, subject and
// threading headers of a reply, and the body text of a new message, a reply and a forward.
// Pure: no UI, no network. Host-tested.
#ifndef MAIL_REPLY_H
#define MAIL_REPLY_H

#include <stdbool.h>
#include <stddef.h>

#define REPLY_MAX_ADDRS 32      // what compose_build takes in To (and in Cc)

typedef struct {
    char to[2048];              // address list as the To field shows it
    char cc[2048];
    char subject[320];          // "Re: ..." (decoded)
    char in_reply_to[320];      // the original's Message-ID, "" when it has none
    char references[1280];      // its References plus the Message-ID
    char who[300];              // the original's sender ("Name" or the address), for the quote
    char date[96];              // its Date header
} reply_t;

// Reads the original's header block hdrs[0..hlen) (raw, as the server sent it) and fills *out.
// Reply: To is Reply-To, else From. Reply all adds the original To and Cc (To and Cc each
// stay a list of at most REPLY_MAX_ADDRS). `own` (the user's address) is dropped from a Reply
// all, case-blind, and an address appears once. 0, or -1 with errno (EINVAL: no sender to
// answer or an address that does not parse; E2BIG: too many recipients) and a sentence in why.
int reply_make(const char *hdrs, size_t hlen, const char *own, bool all, reply_t *out, char *why, size_t n);

// The original's subject with `prefix` ("Re: ", "Fwd: ") put in front unless it already
// starts with it ("Re:", case-blind; "Fwd:" and "Fw:" count for a forward). Decoded.
void reply_subject(const char *hdrs, size_t hlen, bool forward, char *out, size_t n);

// The text a new message starts with: nothing, or the signature after "-- " on its own line.
// The three below malloc'd (NULL with ENOMEM). sig may be NULL or "".
char *reply_new_text(const char *sig);
// A reply: an empty line for the cursor, the signature, then the quoted original.
char *reply_quote_text(const char *sig, const reply_t *r, const char *body);
// A forward: the signature, then the "Forwarded message" block (the original's headers
// are read from hdrs).
char *reply_forward_text(const char *sig, const char *hdrs, size_t hlen, const char *body);

#endif
