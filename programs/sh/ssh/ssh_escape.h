// OpenSSH's "~" escapes for the ssh program (task 8.12c): pure, host-tested.
// An escape is a "~" typed first on a line (right after CR or LF, or at the
// start of the session). Bytes may arrive in any chunks.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int state;   // 0: at the start of a line, 1: a "~" is held back, 2: inside a line
} ssh_esc_t;

#define SSH_ESC_HELP        1   // "~?" was typed: print the list
#define SSH_ESC_DISCONNECT  2   // "~." was typed: end the connection (the rest of the input is dropped)

void ssh_esc_init(ssh_esc_t *e);
// Filters n typed bytes into out (room for n + 1 bytes: a held "~" may come
// out too). Returns the bytes written; *action gets SSH_ESC_* flags.
size_t ssh_esc_filter(ssh_esc_t *e, const uint8_t *in, size_t n, uint8_t *out, int *action);
