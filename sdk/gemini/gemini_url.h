// gemini: URLs (gemini://host[:port]/path?query), pure.
#pragma once
#include <stddef.h>

#define GEMINI_PORT 1965

typedef struct {
    char host[256];     // lowercase
    int port;           // 1..65535, 1965 by default
    char path[1024];    // with its leading '/', percent-encoded as received
    char query[1024];   // without the '?', percent-encoded as received
} gemini_url_t;

// Parse an absolute gemini:// URL (a fragment is dropped). A missing path becomes "/".
// 0 on success; -1 with *err (may be NULL) set to a short reason: "not a gemini URL",
// "no host", "bad port", "userinfo not supported", "IPv6 not supported", "URL too long".
int gemini_url_parse(const char *text, gemini_url_t *u, const char **err);

// The gemini:// form ("?query" if there is one, ":1965" left out). Returns the length the
// full text needs, as snprintf does (truncated to size - 1).
size_t gemini_url_format(const gemini_url_t *u, char *buf, size_t size);

// Resolve ref against base (RFC 3986 section 5.2, dot segments removed, fragment dropped).
// A ref with another scheme is copied as it is. 0, or -1 when out is too small.
int gemini_url_resolve(const gemini_url_t *base, const char *ref, char *out, size_t size);

// The lowercase scheme of ref copied into buf, or NULL for a relative ref (or buf too small).
const char *gemini_url_scheme(const char *ref, char *buf, size_t size);

// Percent-encode in into out (size bytes): everything outside RFC 3986's unreserved set,
// spaces as %20. Truncates at size - 1 on a character boundary.
void gemini_query_encode(const char *in, char *out, size_t size);
