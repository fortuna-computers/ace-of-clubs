// The SSH binary packet layer (RFC 4253 6), shared by the client engine and
// the server engine (tasks 8.12, 14.12a): the version line, packet framing,
// the chacha20-poly1305 cipher switch at NEWKEYS, sequence numbers and strict
// KEX resets. I/O-free: bytes go in with pkt_feed, framed bytes come out of
// pkt_output. Message meaning is the caller's.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cipher.h"

#define PKT_VERSION_MAX 256   // size of the peer's version line buffer, NUL included

typedef struct {
    const char *peer;         // "server" or "client": names the other side in errors
    char error[96];           // text of the last -1
    uint8_t *in, *out;
    size_t in_len, in_cap, in_pos, out_len, out_cap;
    char version[PKT_VERSION_MAX];   // the peer's version line, without CR LF
    int junk_lines;
    bool strict;              // strict KEX: sequence numbers restart at NEWKEYS (set by the caller)
    bool enc_in, enc_out;
    cipher_t c_in, c_out, next_in, next_out;
    uint32_t seq_in, seq_out;
} ssh_packet_t;

// pkt_free wipes the keys.
void pkt_init(ssh_packet_t *p, const char *peer);
void pkt_free(ssh_packet_t *p);

// Appends received bytes: 0, or -1 (out of memory).
int pkt_feed(ssh_packet_t *p, const uint8_t *b, size_t n);

// Reads the peer's version line (lines before it are allowed only with
// allow_junk, the client's case). 1: p->version is set; 0: need more bytes;
// -1: not SSH-2 (error says why).
int pkt_version(ssh_packet_t *p, bool allow_junk);

// The next packet's payload, decrypted: 1 (payload and its sequence number
// set; the pointer is good until the next pkt_ call), 0 (need more bytes),
// -1 (bad length, MAC or padding).
int pkt_next(ssh_packet_t *p, const uint8_t **pay, size_t *n, uint32_t *seq);

// Frames pay[0..n) (padded, sealed when encrypting) into the output: 0, or -1.
int pkt_send(ssh_packet_t *p, const uint8_t *pay, size_t n);

// Bytes waiting to be sent; pkt_output_done drops the first n of them.
size_t pkt_output(const ssh_packet_t *p, const uint8_t **b);
void pkt_output_done(ssh_packet_t *p, size_t n);

// Keys for the next NEWKEYS (64 bytes each, from kex_derive), and the switch
// itself: pkt_newkeys_out right after sending NEWKEYS, pkt_newkeys_in when
// the peer's arrives. Each also restarts its sequence number when strict.
void pkt_set_keys(ssh_packet_t *p, const uint8_t out_key[CIPHER_KEY_LEN], const uint8_t in_key[CIPHER_KEY_LEN]);
void pkt_newkeys_out(ssh_packet_t *p);
void pkt_newkeys_in(ssh_packet_t *p);
