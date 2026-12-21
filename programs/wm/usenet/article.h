// article: what the newsreader shows of an article (17.20b): its text in UTF-8 and the header
// block, as Markdown for `ui_view`. Text discussion only: yEnc and uuencode blocks and the parts
// of a MIME article other than the first text/plain are not shown. Pure: no UI, no network.
// Host-tested.
#ifndef USENET_ARTICLE_H
#define USENET_ARTICLE_H

#include <stddef.h>

#define ARTICLE_TEXT_MAX (256u * 1024)  // longer text is cut when rendered, with a note

// Splits raw[0..len) at the first empty line. *hlen is the length of the header block (the
// bytes before that line); the return value is the start of the body (raw + len when there is
// none).
const char *article_split(const char *raw, size_t len, size_t *hlen);

// The article's text as UTF-8, NUL-terminated, malloc'd (NULL with ENOMEM).
//   - multipart: the first text/plain part that is not an attachment, found in nested
//     multiparts too. *nattach counts the other parts, except the other alternatives of a
//     multipart/alternative.
//   - Content-Transfer-Encoding quoted-printable and base64 undone; the charset converted
//     (missing or unknown: UTF-8 when valid, else the bytes are read as Latin-1).
//   - each yEnc or uuencode block is replaced by one line "[binary data not shown]".
// nattach may be NULL.
char *article_text(const char *raw, size_t len, size_t *nattach);

// Markdown for the view: From, Date, Newsgroups and Subject (RFC 2047 decoded; the ones the
// article has), "[N attachments not shown]" when there are some, a rule, then the text with
// every Markdown character escaped, every line break kept, and leading `>` runs as
// blockquotes of that depth. malloc'd; NULL with ENOMEM.
char *article_render(const char *raw, size_t len);

#endif
