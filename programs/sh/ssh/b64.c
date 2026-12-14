// Base64 (RFC 4648 section 4) and SHA256 fingerprints.
#include "b64.h"

#include <string.h>

#include "sha256.h"

static const char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t b64_encode(const uint8_t *p, size_t n, char *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16;
        if (i + 1 < n)
            v |= (uint32_t)p[i + 1] << 8;
        if (i + 2 < n)
            v |= p[i + 2];
        out[o++] = ALPHABET[v >> 18 & 63];
        out[o++] = ALPHABET[v >> 12 & 63];
        out[o++] = i + 1 < n ? ALPHABET[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? ALPHABET[v & 63] : '=';
    }
    out[o] = '\0';
    return o;
}

static int value_of(char c)
{
    const char *at = c != '\0' ? strchr(ALPHABET, c) : NULL;
    return at ? (int)(at - ALPHABET) : -1;
}

long b64_decode(const char *s, size_t n, uint8_t *out, size_t cap)
{
    if (n % 4 == 0 && n > 0 && s[n - 1] == '=') {   // "xxx=" or "xx=="
        n--;
        if (s[n - 1] == '=')
            n--;
    }
    if (n % 4 == 1)
        return -1;
    size_t o = 0;
    uint32_t v = 0;
    int bits = 0;
    for (size_t i = 0; i < n; i++) {
        int d = value_of(s[i]);
        if (d < 0)
            return -1;
        v = v << 6 | (uint32_t)d;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o == cap)
                return -1;
            out[o++] = (uint8_t)(v >> bits);
        }
    }
    return (long)o;
}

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
