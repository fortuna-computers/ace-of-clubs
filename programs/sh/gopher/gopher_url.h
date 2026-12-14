// gopher: URLs (RFC 4266), pure.
#pragma once
#include <stddef.h>

#define GOPHER_HOST_MAX  255
#define GOPHER_SEL_MAX   1023
#define GOPHER_QUERY_MAX 255
#define GOPHER_URL_MAX   (GOPHER_HOST_MAX + 3 * (GOPHER_SEL_MAX + GOPHER_QUERY_MAX) + 32)

typedef struct {
    char host[GOPHER_HOST_MAX + 1];
    int port;                           // 1..65535
    char type;                          // item type; '1' for no path
    char selector[GOPHER_SEL_MAX + 1];
    int has_query;                      // a search query follows the selector
    char query[GOPHER_QUERY_MAX + 1];
} gopher_url_t;

// Parse "gopher://host[:port]/[T[selector]]", also without the scheme. 0 on
// success; -1 with *err set to a short reason ("not a gopher URL", "bad port",
// "no host", "too long").
int gopher_url_parse(const char *text, gopher_url_t *u, const char **err);

// The full gopher:// form, special characters percent-encoded. Returns the
// length (truncated to size - 1 like snprintf).
size_t gopher_url_format(const gopher_url_t *u, char *buf, size_t size);
