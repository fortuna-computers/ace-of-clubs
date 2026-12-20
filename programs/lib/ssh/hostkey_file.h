// OpenSSH's unencrypted private-key file format for one Ed25519 key, and the
// public-key line (task 14.12b1). Pure, no file I/O: the caller reads and
// writes the text. sk is seed || pk (64 bytes), as Monocypher keeps it.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define HK_PRIVATE_MAX 512   // room for a formatted private key file
#define HK_PUBLIC_MAX  256   // room for a public key line (comment included)

// "-----BEGIN OPENSSH PRIVATE KEY-----", base64 at 70 columns, the END line.
// The length written (NUL-terminated), or -1 when cap is too small, comment
// is too long or getentropy fails.
int hk_format_private(const uint8_t sk[64], const uint8_t pk[32], const char *comment, char *out, size_t cap);

// The reverse. 0, or -1 for: wrong armor or magic, a cipher other than none,
// a check-int mismatch, a key type other than ssh-ed25519, bad lengths.
int hk_parse_private(const char *text, size_t len, uint8_t sk[64], uint8_t pk[32]);

// "ssh-ed25519 AAAA... comment\n" (no comment: no trailing space). The length
// written, or -1.
int hk_format_public(const uint8_t pk[32], const char *comment, char *out, size_t cap);
