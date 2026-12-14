#pragma once
// Rules of the public IP lookup (task 9.18c), pure C and host-tested
// (test/test_wm_pubip.c): split a plain-HTTP URL, build the request, read the
// answer. wm_pubip.c does the network.
#include <stdbool.h>
#include <stddef.h>

#define PUBIP_HOST_MAX 64
#define PUBIP_PATH_MAX 96

typedef struct {
    char host[PUBIP_HOST_MAX];
    int port;
    char path[PUBIP_PATH_MAX];
} pubip_url;

// "http://host[:port][/path]" only; false for anything else (https, empty,
// no host, bad port, too long).
bool pubip_url_parse(const char *s, pubip_url *u);

// The GET request text; false if it does not fit in `size`.
bool pubip_request(const pubip_url *u, char *out, size_t size);

// The address in a response of `len` bytes: status 200 and a body that is a
// dotted quad (whitespace around it ignored). Writes it to out (>= 16 bytes).
bool pubip_response(const char *resp, size_t len, char out[16]);
