// MIME helpers for the mail library (task 8.18a): header lookup and RFC 2047
// words, Content-Type parameters (RFC 2231 too), quoted-printable and base64
// bodies, charsets to UTF-8, and HTML to plain text. Pure C, host-tested.
//
// Every function that writes to `out` takes its size, writes at most
// size - 1 bytes plus a NUL (text) and cuts text at a character boundary.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The unfolded value of header `name` (case-blind) in the header block
// hdrs[0..len): leading and trailing blanks dropped, a fold (line break plus
// blanks) replaced by one space. Stops at the first empty line. Returns the
// length of the value (truncated to size - 1), or -1 if there is no such header.
long mime_header_get(const char *hdrs, size_t len, const char *name, char *out, size_t size);

// Decodes the RFC 2047 words (`=?charset?B|Q?text?=`) in a header value to UTF-8.
// White space between two adjacent encoded words is dropped. A word with an
// unknown charset or bad encoding is copied as it is. Returns the length written.
size_t mime_decode_words(const char *in, char *out, size_t size);

// The parameter `name` (case-blind) of a header value such as
// `text/plain; charset="utf-8"`: bare or quoted, `name*=UTF-8''%C3%A9` and
// `name*0=`/`name*1=` continuations (RFC 2231). Encoded words in the value
// (a common mistake in `filename`) are decoded. Returns the length of the
// result, or -1 if the parameter is absent.
long mime_param(const char *value, const char *name, char *out, size_t size);

// Quoted-printable (RFC 2045). Decodes in[0..len) into out; soft line breaks
// vanish, a bad `=` stays. Output is never longer than the input, so
// size >= len always fits. Stops early when out is full or when the input ends
// in the middle of an `=XX` or `=CRLF` (*used says how much was consumed; the
// caller keeps the rest for the next chunk). Returns the bytes written (no NUL).
size_t mime_qp_decode(const char *in, size_t len, uint8_t *out, size_t size, size_t *used);

// Base64 body, fed in chunks (CR, LF and spaces are skipped; any other
// character outside the alphabet is an error). After the padding the rest is ignored.
typedef struct {
    char group[4];
    int n;
    bool done;
} mime_b64_t;

void mime_b64_init(mime_b64_t *st);
// Decodes a chunk. out needs at most len * 3 / 4 + 3 bytes. Returns the bytes
// written, or -1 on a bad character or a full out.
long mime_b64_feed(mime_b64_t *st, const char *in, size_t len, uint8_t *out, size_t size);
// The whole text at once; same errors, and -1 for a truncated group.
long mime_b64_decode(const char *in, size_t len, uint8_t *out, size_t size);

// Converts text in a charset to UTF-8 (NUL-terminated). Known: utf-8, us-ascii,
// iso-8859-1, iso-8859-15, windows-1252 (and their usual aliases). Invalid UTF-8
// bytes become '?'. Returns the length written, or -1 for an unknown charset.
long mime_to_utf8(const char *charset, const char *in, size_t len, char *out, size_t size);

// Plain text of an HTML body (UTF-8 in and out), for reading until the HTML
// widget is used: tags dropped, <script>/<style>/comments skipped, block tags
// (br, p, div, li, tr, h1-h6, ...) become line breaks (never more than one
// blank line), blanks collapsed, the common entities decoded. Returns the length written.
size_t mime_strip_html(const char *in, size_t len, char *out, size_t size);
