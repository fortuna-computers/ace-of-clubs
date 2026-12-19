// SSH host-key fingerprints (task 8.12a). Pure C, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

// "SHA256:" and the unpadded base64 of SHA-256(blob), as ssh-keygen -l prints.
#define FINGERPRINT_LEN (7 + 43 + 1)
void fingerprint(const uint8_t *blob, size_t n, char out[FINGERPRINT_LEN]);
