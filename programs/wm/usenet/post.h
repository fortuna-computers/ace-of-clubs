// post: what the follow-up window starts with (17.20b): the groups, subject and References of a
// follow-up, and the text of a new post and of a follow-up (quote, then the signature).
// Pure: no UI, no network. Host-tested.
#ifndef USENET_POST_H
#define USENET_POST_H

#include <stddef.h>

#define POST_REFS_MAX 980       // References value: a header line stays under 998 bytes

typedef struct {
    char groups[512];           // comma separated, no blanks
    char subject[400];          // "Re: ..." (decoded)
    char references[1100];      // the article's References plus its Message-ID
} followup_t;

// Reads the article's header block hdrs[0..hlen) and fills *out. The groups are Followup-To,
// else Newsgroups. 0, or -1 with a sentence in why and errno EPERM (Followup-To: poster: the
// author wants an e-mail, which this program does not send) or EINVAL (no group, or too many).
// When References would pass POST_REFS_MAX the ids in the middle are dropped (the first and the
// last stay).
int post_followup(const char *hdrs, size_t hlen, followup_t *out, char *why, size_t n);

// The text a follow-up starts with: the article's text quoted ("On <date>, <who> wrote:" and
// `> ` lines), a blank line to write in, then "-- " and the signature (when there is one).
// malloc'd; NULL with ENOMEM.
char *post_quote_text(const char *sig, const char *hdrs, size_t hlen, const char *body);

// The text a new post starts with: empty, or a blank line and the signature.
char *post_new_text(const char *sig);

#endif
