// Base64 (RFC 4648, with padding) and SSH host-key fingerprints (task 8.12a).
// Pure C, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

// The encoded length of n bytes, without the NUL.
#define B64_LEN(n) (((n) + 2) / 3 * 4)

// Encodes n bytes into out (B64_LEN(n) + 1 bytes, NUL-terminated); returns
// the length written.
size_t b64_encode(const uint8_t *p, size_t n, char *out);

// Decodes the n characters of s into out (cap bytes). Padding is optional;
// any other character, a bad length or a full out fail. The decoded length,
// or -1.
long b64_decode(const char *s, size_t n, uint8_t *out, size_t cap);

// "SHA256:" and the unpadded base64 of SHA-256(blob), as ssh-keygen -l prints.
#define FINGERPRINT_LEN (7 + 43 + 1)
void fingerprint(const uint8_t *blob, size_t n, char out[FINGERPRINT_LEN]);
