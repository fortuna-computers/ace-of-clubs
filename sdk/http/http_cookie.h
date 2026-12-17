// Cookie jar, SDK HTTP library (task 14.3c): stores the Set-Cookie headers of responses and
// builds the Cookie header of requests (RFC 6265, simplified). Pure: no sockets, the caller
// passes the time. Host-tested.
//
// Kept: Domain, Path, Max-Age/Expires, Secure, HttpOnly (kept and saved, but there is no
// script to hide cookies from). Not done: SameSite, public-suffix list (a Domain with no dot
// inside is rejected instead), per-domain limits.
#pragma once
#include <stddef.h>
#include <time.h>

#define HTTP_JAR_MAX 300        // cookies kept; the oldest is dropped for a new one

typedef struct http_jar http_jar;

// An empty jar, or NULL when out of memory.
http_jar *http_jar_new(void);
void http_jar_free(http_jar *jar);

// Cookies held now (expired ones may still count until the next set or header call).
int http_jar_count(const http_jar *jar);

// Stores the value of a Set-Cookie header received from the response to url (as url_parse
// reads it). A cookie that is already expired (Max-Age <= 0, or Expires in the past) deletes
// the stored one of the same name, domain and path. 0 when stored or deleted, -1 when
// rejected (errno EINVAL: no "name=value", a bad URL, or a Domain that does not match the
// host or has no dot inside; ENOMEM).
int http_jar_set(http_jar *jar, const char *url, const char *set_cookie, time_t now);

// Writes the value of the Cookie header for a request to url ("a=1; b=2": the cookies whose
// domain and path match, Secure ones only over https, longer paths first). Returns its
// length, 0 when no cookie applies (out is then ""), or -1 when it does not fit in size.
int http_jar_header(http_jar *jar, const char *url, time_t now, char *out, size_t size);

// Netscape/curl cookies.txt: one cookie per line, tab separated; "#HttpOnly_" before the
// domain marks HttpOnly. Session cookies and expired ones are not saved. Both return the
// number of cookies written/read, or -1 with errno (the file could not be opened or written).
int http_jar_save(const http_jar *jar, const char *path, time_t now);
int http_jar_load(http_jar *jar, const char *path);
