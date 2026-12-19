// SSH host-key fingerprints.
#include "fingerprint.h"

#include <string.h>

#include "b64.h"
#include "sha256.h"

void fingerprint(const uint8_t *blob, size_t n, char out[FINGERPRINT_LEN])
{
    uint8_t hash[SHA256_LEN];
    char b64[B64_LEN(SHA256_LEN) + 1];
    sha256(blob, n, hash);
    size_t len = b64_encode(hash, sizeof hash, b64);
    while (len > 0 && b64[len - 1] == '=')
        len--;
    memcpy(out, "SHA256:", 7);
    memcpy(out + 7, b64, len);
    out[7 + len] = '\0';
}
