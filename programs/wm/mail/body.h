// body: what the mail client shows of a message (8.18f): which MIME part to read, its text in
// UTF-8, and the header block, all as Markdown for the `ui_md` view (the text is escaped so it
// shows as it is). Pure functions: no UI, no network. Host-tested.
#ifndef MAIL_BODY_H
#define MAIL_BODY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "imap_parse.h"

#define BODY_TEXT_MAX (256u * 1024)     // longer text is cut, with a note

// The part to show: the first text/plain that is not an attachment, else the first text/html.
// *html says which. NULL (and *html false) when the message has no text part.
const mime_part_t *body_pick(const mime_part_t *root, bool *html);

// The part's bytes raw[0..len) as UTF-8 text: the transfer encoding undone, the charset
// converted (an unknown charset is read as ISO-8859-1), and for html the tags removed.
// malloc'd, NUL-terminated; NULL with errno ENOMEM or EILSEQ (a broken base64 body).
char *body_decode(const mime_part_t *p, const char *raw, size_t len, bool html);

// Markdown for the view: a block with From, To, Cc, Date and Subject read from the header
// text hdrs[0..hlen) (NULL: no block), a rule, then text (UTF-8) escaped so that no character
// has a Markdown meaning and every line break stays. Cut at BODY_TEXT_MAX with a note.
// malloc'd; NULL with ENOMEM.
char *body_render(const char *hdrs, size_t hlen, const char *text);

// "17-Jul-1996 02:44:25 -0700" (IMAP INTERNALDATE) as seconds since the epoch; 0 if it
// doesn't parse.
int64_t body_parse_internaldate(const char *s);

#endif
