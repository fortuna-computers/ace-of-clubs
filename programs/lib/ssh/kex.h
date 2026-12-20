// curve25519-sha256 key exchange math (RFC 8731) and ssh-ed25519 host-key
// checks (RFC 8709), on Monocypher and sha256.c (task 8.12a). The message
// flow is the protocol's (8.12b). Host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "sha256.h"

#define KEX_KEY_LEN 32

typedef struct {   // a byte string (no copy)
    const uint8_t *p;
    size_t n;
} kex_bytes_t;

// A fresh X25519 key pair: 32 bytes from getentropy. The only call here with
// a system call; -1 (errno set) when getentropy fails.
int kex_keypair(uint8_t priv[KEX_KEY_LEN], uint8_t pub[KEX_KEY_LEN]);
// The same from a given secret (tests; kex_keypair uses it).
void kex_keypair_from(const uint8_t seed[KEX_KEY_LEN], uint8_t priv[KEX_KEY_LEN],
                      uint8_t pub[KEX_KEY_LEN]);

// The shared secret K; -1 when it is all zeros (a low-order peer key:
// RFC 7748 6.1, RFC 8731 3).
int kex_shared(const uint8_t priv[KEX_KEY_LEN], const uint8_t peer_pub[KEX_KEY_LEN],
               uint8_t k[KEX_KEY_LEN]);

// The exchange hash H = SHA-256(string V_C, V_S, I_C, I_S, K_S, Q_C, Q_S,
// mpint K). V_*: version lines without CR LF; I_*: the whole KEXINIT
// payloads; K_S: the server's host key blob; K: read as an unsigned
// big-endian number (RFC 8731 3).
void kex_hash(kex_bytes_t v_c, kex_bytes_t v_s, kex_bytes_t i_c, kex_bytes_t i_s,
              kex_bytes_t k_s, const uint8_t q_c[KEX_KEY_LEN], const uint8_t q_s[KEX_KEY_LEN],
              const uint8_t k[KEX_KEY_LEN], uint8_t h[SHA256_LEN]);

// 64 bytes of key for letter ('C' client to server, 'D' server to client):
// HASH(mpint K || H || letter || session_id), extended with
// HASH(mpint K || H || K1) (RFC 4253 7.2).
void kex_derive(const uint8_t k[KEX_KEY_LEN], const uint8_t h[SHA256_LEN],
                const uint8_t session_id[SHA256_LEN], char letter, uint8_t out[64]);

// 0 when sig_blob is a valid ssh-ed25519 signature of h by the key in k_s;
// -1 when not, or either blob is malformed.
int hostkey_verify(kex_bytes_t k_s, kex_bytes_t sig_blob, const uint8_t h[SHA256_LEN]);
// The same over any data (the server checks a login signature with it, task 14.12b2).
int hostkey_verify_data(kex_bytes_t k_s, kex_bytes_t sig_blob, const uint8_t *data, size_t n);

// The server side (task 14.12b1). hostkey_blob writes K_S, the public key as
// string "ssh-ed25519" + string pk[32], into blob (cap bytes); hostkey_sign
// writes the signature blob (string "ssh-ed25519" + string sig[64]) of h by
// sk (seed || pk). Both return the length, or -1 when it does not fit.
int hostkey_blob(const uint8_t pk[32], uint8_t *blob, size_t cap);
int hostkey_sign(const uint8_t sk[64], const uint8_t h[SHA256_LEN], uint8_t *blob, size_t cap);
