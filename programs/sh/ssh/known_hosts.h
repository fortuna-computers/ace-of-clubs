// known_hosts lines in OpenSSH's format (task 8.12b): matching a server's
// host key against the file's text and formatting a new line. Pure C, no
// I/O (the ssh program reads and appends the file), host-tested.
//
// A line is "names type base64 [comment]"; names is a comma list matched
// case-insensitively and exactly (no wildcards). Comments, blank lines,
// hashed names (|1|...), @cert-authority / @revoked lines and lines that do
// not parse are skipped, never an error.
#pragma once
#include <stddef.h>
#include <stdint.h>

// "host" for port 22, "[host]:port" for any other; the name the file uses.
#define KH_NAME_MAX 300
void kh_host_name(const char *host, int port, char out[KH_NAME_MAX]);

typedef enum {
    KH_OK,            // a line for this name has this key
    KH_UNKNOWN,       // no line for this name
    KH_CHANGED,       // a line for this name and type has another key
    KH_OTHER_TYPES,   // only lines of other key types for this name
} kh_result_t;

// text: the whole file, NUL-terminated. type: the key's type name
// ("ssh-ed25519"); blob, n: the key blob as the server sent it.
kh_result_t kh_check(const char *text, const char *host_name, const char *type,
                     const uint8_t *blob, size_t n);

// The line to append for an ssh-ed25519 key: "name ssh-ed25519 AAAA...\n".
// The length written (without the NUL), or 0 when it does not fit in cap.
size_t kh_line(const char *host_name, const uint8_t *blob, size_t n, char *out, size_t cap);
