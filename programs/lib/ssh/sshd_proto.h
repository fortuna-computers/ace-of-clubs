// SSH-2 server engine without I/O (tasks 14.12b1, b2), the client engine's
// mirror (programs/sh/ssh/ssh_proto.h): the program feeds it bytes from the
// network, sends what it hands back, and acts on its events. Host-tested
// against the client engine.
//
// b1 (this part): the version exchange, the packet layer, one key exchange
// (curve25519-sha256 with strict KEX, ssh-ed25519 host key,
// chacha20-poly1305@openssh.com), and the "ssh-userauth" service. No
// rekeying: a client's second KEXINIT ends the connection.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SSHD_VERSION "SSH-2.0-AceOfClubs_1.0"

typedef struct sshd sshd_t;

typedef struct {
    uint8_t sk[64];   // the host key, seed || pk
    uint8_t pk[32];
    int max_tries;    // wrong logins before the connection is dropped (3)
} sshd_opts_t;

typedef enum {
    SSHD_EV_CLOSED,   // the connection ended normally; text: why
} sshd_event_type_t;

// Pointers stay valid until the next sshd_next_event or sshd_free. Client
// text is NUL-terminated, control characters other than CR, LF and TAB shown
// as '?'.
typedef struct {
    sshd_event_type_t type;
    const char *text;
} sshd_event_t;

// A new connection; the version line and KEXINIT are already waiting in its
// output. NULL when out of memory or getentropy fails. o is copied.
sshd_t *sshd_new(const sshd_opts_t *o);
void sshd_free(sshd_t *s);   // wipes the keys

// Bytes from the network: 0, or -1 when the connection failed (then and ever
// after; sshd_error says why, and the output may still hold a DISCONNECT
// worth sending).
int sshd_feed(sshd_t *s, const uint8_t *p, size_t n);
// The bytes waiting for the network (0 when none); after sending some, say
// how many with sshd_output_done.
size_t sshd_output(sshd_t *s, const uint8_t **p);
void sshd_output_done(sshd_t *s, size_t n);
// The next event, one at a time; false when none is waiting.
bool sshd_next_event(sshd_t *s, sshd_event_t *ev);
// What failed ("" while nothing has).
const char *sshd_error(const sshd_t *s);
// True once the connection is over (failed, closed or disconnected).
bool sshd_done(const sshd_t *s);
// Ends the connection: a DISCONNECT with why goes to the output.
void sshd_disconnect(sshd_t *s, const char *why);
