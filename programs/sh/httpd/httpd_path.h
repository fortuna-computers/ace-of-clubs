// httpd's paths (task 8.6b2), without I/O: decoding and checking a request's path,
// percent-encoding for links, the MIME type by extension. Host-tested.
#pragma once
#include <stddef.h>

#define HTTPD_PATH_MAX 256   // a decoded path this long or longer is refused

// raw: the request target's path (no query), n bytes. Percent-decodes it into out
// (HTTPD_PATH_MAX bytes), folding "//" into "/" and keeping a trailing "/".
// Returns NULL, or what is wrong: no leading '/', a bad or %00 or %2F escape, a "." or
// ".." segment, too long (the caller answers 400).
const char *httpd_path_check(const char *raw, size_t n, char *out);

// value: a MOVE's Destination header, a path ("/sd/new") or an absolute URL
// ("http://host[:port]/sd/new"). Takes its path part (dropping a query) and checks it
// as httpd_path_check does into out (size bytes, at least HTTPD_PATH_MAX). Returns NULL,
// or what is wrong (the caller answers 400).
const char *httpd_dest_path(const char *value, char *out, size_t size);

// Percent-encodes s for a link: unreserved characters and '/' are kept. Writes at most
// size bytes with the NUL; returns the length, or -1 if it does not fit.
int httpd_path_encode(const char *s, char *out, size_t size);

// "text/html; charset=utf-8" and so on, by the extension (any case); else
// "application/octet-stream".
const char *httpd_mime(const char *path);
