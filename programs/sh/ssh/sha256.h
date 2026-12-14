// SHA-256 (FIPS 180-4), for the SSH client's exchange hash, key derivation
// and host-key fingerprints (task 8.12a). Pure C, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SHA256_LEN 32

typedef struct {
    uint32_t h[8];
    uint64_t bytes;      // message length so far
    uint8_t block[64];   // the partial block
    size_t used;         // bytes in block
} sha256_t;

void sha256_init(sha256_t *s);
void sha256_update(sha256_t *s, const void *data, size_t n);
void sha256_final(sha256_t *s, uint8_t out[SHA256_LEN]);   // also wipes s
void sha256(const void *data, size_t n, uint8_t out[SHA256_LEN]);
