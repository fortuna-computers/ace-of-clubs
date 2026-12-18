// FTP URLs, SDK FTP library (17.2a1): parsing and formatting, no I/O. Host-tested.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define FTP_PORT 21

typedef struct {
    char host[256];   // a name, an IPv4 address, or an IPv6 one without its brackets
    int port;         // FTP_PORT when the URL has none
    char user[64];    // "" = anonymous; percent-decoded
    char pass[128];   // "" = none given; percent-decoded
    char path[512];   // percent-decoded, always starts with '/' ("/" for none)
    bool dir;         // the path is empty or ends in '/'
} ftp_url_t;

// "ftp://[user[:pass]@]host[:port][/path]", scheme case-insensitive; a ";type=X" suffix is
// refused. 0, or -1 with errno EINVAL (not ftp://, empty host, bad port, bad %XX, a decoded
// NUL, CR or LF) or ENAMETOOLONG (a field does not fit).
int ftp_url_parse(const char *text, ftp_url_t *u);

// Back to text, the password written when there is a user and a password, the port only when not 21, the path re-encoded
// (space, %, control bytes and non-ASCII as %XX). 0, or -1 (ENAMETOOLONG).
int ftp_url_format(const ftp_url_t *u, char *out, size_t size);
