// curve25519-sha256 (RFC 8731) and ssh-ed25519 (RFC 8709).
#include "kex.h"

#include <string.h>
#include <unistd.h>

#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "wire.h"

void kex_keypair_from(const uint8_t seed[KEX_KEY_LEN], uint8_t priv[KEX_KEY_LEN],
                      uint8_t pub[KEX_KEY_LEN])
{
    memcpy(priv, seed, KEX_KEY_LEN);   // X25519 clamps the scalar itself
    crypto_x25519_public_key(pub, priv);
}

int kex_keypair(uint8_t priv[KEX_KEY_LEN], uint8_t pub[KEX_KEY_LEN])
{
    uint8_t seed[KEX_KEY_LEN];
    if (getentropy(seed, sizeof seed) != 0)
        return -1;
    kex_keypair_from(seed, priv, pub);
    crypto_wipe(seed, sizeof seed);
    return 0;
}

int kex_shared(const uint8_t priv[KEX_KEY_LEN], const uint8_t peer_pub[KEX_KEY_LEN],
               uint8_t k[KEX_KEY_LEN])
{
    static const uint8_t zero[KEX_KEY_LEN];
    crypto_x25519(k, priv, peer_pub);
    if (crypto_verify32(k, zero) == 0) {
        crypto_wipe(k, KEX_KEY_LEN);
        return -1;
    }
    return 0;
}

// An SSH string into the hash, without building it in a buffer first (the
// KEXINIT payloads can be long).
static void hash_string(sha256_t *s, const uint8_t *p, size_t n)
{
    uint8_t len[4] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n};
    sha256_update(s, len, 4);
    sha256_update(s, p, n);
}

static void hash_mpint(sha256_t *s, const uint8_t k[KEX_KEY_LEN])
{
    uint8_t buf[4 + 1 + KEX_KEY_LEN];
    wire_writer_t w;
    wire_writer_init(&w, buf, sizeof buf);
    put_mpint_be(&w, k, KEX_KEY_LEN);
    sha256_update(s, buf, w.len);
    crypto_wipe(buf, sizeof buf);
}

void kex_hash(kex_bytes_t v_c, kex_bytes_t v_s, kex_bytes_t i_c, kex_bytes_t i_s,
              kex_bytes_t k_s, const uint8_t q_c[KEX_KEY_LEN], const uint8_t q_s[KEX_KEY_LEN],
              const uint8_t k[KEX_KEY_LEN], uint8_t h[SHA256_LEN])
{
    sha256_t s;
    sha256_init(&s);
    hash_string(&s, v_c.p, v_c.n);
    hash_string(&s, v_s.p, v_s.n);
    hash_string(&s, i_c.p, i_c.n);
    hash_string(&s, i_s.p, i_s.n);
    hash_string(&s, k_s.p, k_s.n);
    hash_string(&s, q_c, KEX_KEY_LEN);
    hash_string(&s, q_s, KEX_KEY_LEN);
    hash_mpint(&s, k);
    sha256_final(&s, h);
}

void kex_derive(const uint8_t k[KEX_KEY_LEN], const uint8_t h[SHA256_LEN],
                const uint8_t session_id[SHA256_LEN], char letter, uint8_t out[64])
{
    sha256_t s;
    sha256_init(&s);
    hash_mpint(&s, k);
    sha256_update(&s, h, SHA256_LEN);
    sha256_update(&s, &letter, 1);
    sha256_update(&s, session_id, SHA256_LEN);
    sha256_final(&s, out);              // K1

    sha256_init(&s);
    hash_mpint(&s, k);
    sha256_update(&s, h, SHA256_LEN);
    sha256_update(&s, out, SHA256_LEN);
    sha256_final(&s, out + SHA256_LEN); // K2 = HASH(K || H || K1)
}

// "ssh-ed25519" then one string of exactly n bytes, and nothing after.
static const uint8_t *ed25519_part(kex_bytes_t blob, size_t n)
{
    wire_reader_t r;
    wire_reader_init(&r, blob.p, blob.n);
    const uint8_t *name, *part;
    size_t name_n, part_n;
    get_string(&r, &name, &name_n);
    get_string(&r, &part, &part_n);
    if (r.error || r.pos != blob.n || name_n != 11 || memcmp(name, "ssh-ed25519", 11) != 0 || part_n != n)
        return NULL;
    return part;
}

int hostkey_verify_data(kex_bytes_t k_s, kex_bytes_t sig_blob, const uint8_t *data, size_t n)
{
    const uint8_t *pub = ed25519_part(k_s, 32);
    const uint8_t *sig = ed25519_part(sig_blob, 64);
    if (pub == NULL || sig == NULL)
        return -1;
    return crypto_ed25519_check(sig, pub, data, n) == 0 ? 0 : -1;
}

int hostkey_verify(kex_bytes_t k_s, kex_bytes_t sig_blob, const uint8_t h[SHA256_LEN])
{
    return hostkey_verify_data(k_s, sig_blob, h, SHA256_LEN);
}

int hostkey_blob(const uint8_t pk[32], uint8_t *blob, size_t cap)
{
    wire_writer_t w;
    wire_writer_init(&w, blob, cap);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, pk, 32);
    return w.error ? -1 : (int)w.len;
}

int hostkey_sign(const uint8_t sk[64], const uint8_t h[SHA256_LEN], uint8_t *blob, size_t cap)
{
    uint8_t sig[64];
    crypto_ed25519_sign(sig, sk, h, SHA256_LEN);
    wire_writer_t w;
    wire_writer_init(&w, blob, cap);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, sig, sizeof sig);
    return w.error ? -1 : (int)w.len;
}
