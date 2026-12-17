// URLs, SDK HTTP library (task 14.3a, from fetch 8.5): parsing and redirect resolution, no I/O.
// Host-tested.
#pragma once
#include <stddef.h>

#define URL_HOST_MAX   256
#define URL_TARGET_MAX 1024

typedef struct {
    char scheme[16];            // lower case, "http" or "https"
    char host[URL_HOST_MAX];    // brackets of an IPv6 literal stripped
    int port;                   // 1..65535
    char target[URL_TARGET_MAX];// path and query as given, "/" if empty; no fragment
} url_t;

enum {
    URL_OK = 0,
    URL_BAD = -1,       // empty host, bad port or brackets, control characters, too long
    URL_SCHEME = -3,    // any other scheme (u->scheme is set)
    URL_CREDS = -4,     // user:pass@host
};

// "[http[s]://]host[:port][/path][?query][#fragment]"; the port defaults
// to the scheme's (80, 443).
int url_parse(const char *text, url_t *u);

// The scheme's port: 443 for https, 80 for http.
int url_default_port(const url_t *u);

// Resolves a redirect's Location against base (RFC 3986 section 5.2).
int url_resolve(const url_t *base, const char *location, url_t *out);

// The last path segment (query dropped) for -O: 0, or -1 when there is none
// ("", "." and ".." count as none) or it does not fit.
int url_filename(const url_t *u, char *out, size_t size);

// "host" or "host:port" for the Host header (brackets for IPv6, port omitted
// when it is the scheme's default). 0, or -1 if it does not fit.
int url_host_header(const url_t *u, char *out, size_t size);

// The whole URL as text, for messages. 0, or -1 if it does not fit.
int url_format(const url_t *u, char *out, size_t size);
