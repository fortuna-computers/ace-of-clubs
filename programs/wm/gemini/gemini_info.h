// gemini: what is known about the page's fetch, for Page > Info (task 17.19c2). Pure.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef enum {
    GI_FIRST_SEEN,         // the certificate was new to the store
    GI_KNOWN,              // the stored fingerprint matched
    GI_CHANGED_ACCEPTED,   // it differed and the user trusted the new one
    GI_REPLACED,           // it differed but the stored one had expired: taken without asking
    GI_CHANGED_REFUSED,    // it differed and the page was not loaded
} gi_trust;

typedef struct {
    int status;            // the header's status; 0: no fetch behind this (nothing to show)
    char meta[256];        // the header's meta, cut
    char version[16];      // TLS version and cipher, subject of the certificate
    char cipher[64];
    char subject[128];
    uint8_t fingerprint[32];
    gi_trust trust;
} gemini_pageinfo_t;

// The fingerprint as 16 groups of 4 hex digits ("ab12 cd34 ..."); out needs 80 bytes.
void gemini_fingerprint_hex(const uint8_t fp[32], char *out, size_t size);

// The Page Info text for url: lines "Label: value", the fingerprint on two lines. Returns the
// length that would be written (like snprintf).
size_t gemini_info_text(const gemini_pageinfo_t *i, const char *url, char *out, size_t size);
