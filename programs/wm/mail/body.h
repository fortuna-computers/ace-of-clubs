// body: what the mail client shows of a message (8.18f): which MIME part to read, its text in
// UTF-8, and the header block, all as Markdown for the `ui_md` view (the text is escaped so it
// shows as it is). Pure functions: no UI, no network. Host-tested.
#ifndef MAIL_BODY_H
#define MAIL_BODY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "imap_parse.h"
#include "mime.h"

#define BODY_TEXT_MAX (256u * 1024)     // longer text is cut, with a note

// The text parts to show: the first text/plain and the first text/html that are not
// attachments (17.4c2). Either may be NULL; the caller picks by the user's preference.
void body_pick(const mime_part_t *root, const mime_part_t **plain, const mime_part_t **html);

// The part's bytes raw[0..len) as UTF-8 text: the transfer encoding undone and the charset
// converted (an unknown charset is read as ISO-8859-1). For a text/plain part.
// malloc'd, NUL-terminated; NULL with errno ENOMEM or EILSEQ (a broken base64 body).
char *body_decode(const mime_part_t *p, const char *raw, size_t len);

// Like body_decode, and an HTML part comes as plain text (tags dropped, `mime_strip_html`): the
// text a reply quotes. malloc'd; NULL with errno as body_decode.
char *body_text(const mime_part_t *p, const char *raw, size_t len);

// The part's bytes with the transfer encoding undone and nothing else (the charset is left
// to the HTML view, an image is decoded by the image library). malloc'd with a NUL after
// the *n bytes; NULL with errno ENOMEM or EILSEQ.
uint8_t *body_transfer_decode(const mime_part_t *p, const char *raw, size_t len, size_t *n);

// A part that is not the text shown: a file, an image, anything with a name or that is
// not text. The link target of attachment i in the header block is "mail:save:<i>".
#define BODY_ATT_MAX 16
typedef struct {
    char name[256];         // the file name, or "type/subtype" when it has none
    char type[64];          // "image/png"
    char section[24];
    char encoding[24];
    uint32_t size;          // bytes as sent (encoded)
} body_att_t;

// The attachments of the tree (leaves other than `shown`, which may be NULL), at most max,
// in order. Returns how many.
size_t body_attachments(const mime_part_t *root, const mime_part_t *shown, body_att_t *out, size_t max);

// The part whose Content-ID is the one a "cid:x@y" URL names (RFC 2392: no angle brackets
// in the URL, "<x@y>" in the header). NULL if none.
const mime_part_t *body_find_cid(const mime_part_t *root, const char *url);

// True when the HTML has an <img> whose src is an http: or https: URL.
bool body_has_remote_images(const char *html, size_t len);

// Markdown for the view: a block with From, To, Cc, Date and Subject read from the header
// text hdrs[0..hlen) (NULL: no block), a line of attachment links when natts > 0, a rule,
// then text (UTF-8) escaped so that no character has a Markdown meaning and every line
// break stays. Cut at BODY_TEXT_MAX with a note. malloc'd; NULL with ENOMEM.
char *body_render(const char *hdrs, size_t hlen, const body_att_t *atts, size_t natts, const char *text);

// The same block as an HTML fragment to put in front of a message's own HTML. It is pure
// ASCII (other characters as &#N;) so that it reads right whatever charset the page has.
// images_bar: a line with the link "mail:images" (the message asks for remote images).
// malloc'd; NULL with ENOMEM.
char *body_html_head(const char *hdrs, size_t hlen, const body_att_t *atts, size_t natts, bool images_bar);

// Saving an attachment: the part arrives in chunks of any size and is decoded as it goes.
typedef struct {
    int kind;                   // 0 as is, 1 base64, 2 quoted-printable
    mime_b64_t b64;
    char carry[4];              // quoted-printable: a cut `=XX` waiting for its end
    size_t ncarry;
} body_stream_t;

void body_stream_init(body_stream_t *st, const char *encoding);

// Decodes in[0..len) into out, which needs len + 4 bytes. Returns the bytes written, or -1
// with errno EILSEQ (a bad base64 character) or ENOMEM.
long body_stream_feed(body_stream_t *st, const char *in, size_t len, uint8_t *out);

#endif
