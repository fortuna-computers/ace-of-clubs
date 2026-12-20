// authorized_keys lookup for sshd (task 14.12c). Pure C, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

// 1 when an `ssh-ed25519` line of the authorized_keys text holds the key blob (the
// line's comment, if any, is copied to comment, cut to cap - 1 bytes); 0 when not.
// Lines whose first word is not a key type (they start with options), other key
// types, bad base64 and `#` comments are skipped. *skipped_options, when not NULL,
// gets the number of option lines seen (the program logs it: not supported).
int ak_find(const char *text, size_t len, const uint8_t *blob, size_t blob_len,
            char *comment, size_t cap, int *skipped_options);
