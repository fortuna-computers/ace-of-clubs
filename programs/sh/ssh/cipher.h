// The chacha20-poly1305@openssh.com packet cipher (OpenSSH's
// PROTOCOL.chacha20poly1305), on Monocypher (task 8.12a). Pure C, host-tested.
//
// A packet on the wire: 4 encrypted length bytes, the encrypted rest (padding
// length, payload, padding), a 16-byte Poly1305 tag over both. The nonce is
// the packet sequence number.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define CIPHER_KEY_LEN 64
#define CIPHER_TAG_LEN 16

typedef struct {
    uint8_t k_main[32];   // K_2: the packet and the Poly1305 key
    uint8_t k_len[32];    // K_1: the length field
} cipher_t;

// key: 64 bytes from the key derivation; K_2 = bytes 0-31, K_1 = 32-63.
void cipher_init(cipher_t *c, const uint8_t key[CIPHER_KEY_LEN]);
void cipher_wipe(cipher_t *c);

// The plain packet length from its 4 encrypted bytes (to know how much to
// read before cipher_open). Not authenticated yet: check it is sane.
uint32_t cipher_len(const cipher_t *c, uint32_t seq, const uint8_t enc[4]);

// buf: the 4 encrypted length bytes and len more encrypted bytes; tag: the
// 16 bytes after them. Checks the tag (constant time), then decrypts in place
// (the length bytes too). 0, or -1 when the tag is wrong (buf unchanged).
int cipher_open(const cipher_t *c, uint32_t seq, uint8_t *buf, size_t len,
                const uint8_t tag[CIPHER_TAG_LEN]);

// buf: the plain 4 length bytes and len more bytes; encrypts them in place
// and writes the tag.
void cipher_seal(const cipher_t *c, uint32_t seq, uint8_t *buf, size_t len,
                 uint8_t tag[CIPHER_TAG_LEN]);
