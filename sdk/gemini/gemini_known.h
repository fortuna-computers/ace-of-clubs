// gemini: the trust-on-first-use store of server certificates (~/.gemini-known-hosts).
// One line per server: HOST:PORT <TAB> 64 hex (SHA-256 of the certificate) <TAB> not_after.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char hostport[262];     // always host:port, the port written even when 1965
    uint8_t sha[32];
    int64_t not_after;      // time_t of the certificate's expiry
} gemini_known_t;

typedef struct {
    gemini_known_t *v;
    size_t n, cap;
} gemini_known_list;

typedef enum {
    GK_NEW,                 // never seen
    GK_KNOWN,               // same fingerprint
    GK_CHANGED,             // another fingerprint, and the stored certificate had not expired
    GK_EXPIRED_REPLACED,    // another fingerprint, and the stored certificate had expired
} gk_verdict;

// Read path into an empty-or-not list. A missing file is an empty list; a bad line is skipped
// with "gemini: PATH:LINE: bad line" on stderr. 0, or -1 (errno) when the file can't be read
// or memory is short.
int gemini_known_load(gemini_known_list *l, const char *path);

// Write the list to PATH.tmp, then rename it over path. 0 or -1 (errno).
int gemini_known_save(const gemini_known_list *l, const char *path);

gk_verdict gemini_known_check(const gemini_known_list *l, const char *hostport, const uint8_t sha[32], int64_t now);

// Add hostport, or replace its entry in place. 0 or -1 (ENOMEM, EINVAL for a long hostport).
int gemini_known_set(gemini_known_list *l, const char *hostport, const uint8_t sha[32], int64_t not_after);

void gemini_known_free(gemini_known_list *l);
