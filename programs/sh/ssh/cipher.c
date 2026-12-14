// chacha20-poly1305@openssh.com: ChaCha20 with the original 64-bit nonce
// (crypto_chacha20_djb) and Poly1305.
#include "cipher.h"

#include <string.h>

#include "monocypher.h"

static void nonce_of(uint32_t seq, uint8_t nonce[8])
{
    memset(nonce, 0, 4);   // the sequence number as a big-endian u64
    nonce[4] = (uint8_t)(seq >> 24);
    nonce[5] = (uint8_t)(seq >> 16);
    nonce[6] = (uint8_t)(seq >> 8);
    nonce[7] = (uint8_t)seq;
}

void cipher_init(cipher_t *c, const uint8_t key[CIPHER_KEY_LEN])
{
    memcpy(c->k_main, key, 32);
    memcpy(c->k_len, key + 32, 32);
}

void cipher_wipe(cipher_t *c)
{
    crypto_wipe(c, sizeof *c);
}

uint32_t cipher_len(const cipher_t *c, uint32_t seq, const uint8_t enc[4])
{
    uint8_t nonce[8], plain[4];
    nonce_of(seq, nonce);
    crypto_chacha20_djb(plain, enc, 4, c->k_len, nonce, 0);
    return (uint32_t)plain[0] << 24 | (uint32_t)plain[1] << 16 | (uint32_t)plain[2] << 8 | plain[3];
}

// The Poly1305 tag of the 4 + len encrypted bytes; its key is the first 32
// bytes of K_2's keystream at block 0.
static void make_tag(const cipher_t *c, const uint8_t nonce[8], const uint8_t *buf, size_t len,
                     uint8_t tag[CIPHER_TAG_LEN])
{
    uint8_t poly_key[32] = {0};
    crypto_chacha20_djb(poly_key, poly_key, 32, c->k_main, nonce, 0);
    crypto_poly1305(tag, buf, 4 + len, poly_key);
    crypto_wipe(poly_key, sizeof poly_key);
}

int cipher_open(const cipher_t *c, uint32_t seq, uint8_t *buf, size_t len,
                const uint8_t tag[CIPHER_TAG_LEN])
{
    uint8_t nonce[8], want[CIPHER_TAG_LEN];
    nonce_of(seq, nonce);
    make_tag(c, nonce, buf, len, want);
    if (crypto_verify16(want, tag) != 0)
        return -1;
    crypto_chacha20_djb(buf, buf, 4, c->k_len, nonce, 0);
    crypto_chacha20_djb(buf + 4, buf + 4, len, c->k_main, nonce, 1);
    return 0;
}

void cipher_seal(const cipher_t *c, uint32_t seq, uint8_t *buf, size_t len,
                 uint8_t tag[CIPHER_TAG_LEN])
{
    uint8_t nonce[8];
    nonce_of(seq, nonce);
    crypto_chacha20_djb(buf, buf, 4, c->k_len, nonce, 0);
    crypto_chacha20_djb(buf + 4, buf + 4, len, c->k_main, nonce, 1);
    make_tag(c, nonce, buf, len, tag);
}
