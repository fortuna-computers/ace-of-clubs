// Inside the SSH server engine (task 14.12b1): what its parts share. Not for
// the program.
#pragma once
#include <stdarg.h>

#include "cipher.h"
#include "kex.h"
#include "ssh_packet.h"
#include "sshd_proto.h"
#include "wire.h"

enum {   // message numbers (RFC 4250 4.1)
    MSG_DISCONNECT = 1,
    MSG_IGNORE = 2,
    MSG_UNIMPLEMENTED = 3,
    MSG_DEBUG = 4,
    MSG_SERVICE_REQUEST = 5,
    MSG_SERVICE_ACCEPT = 6,
    MSG_KEXINIT = 20,
    MSG_NEWKEYS = 21,
    MSG_KEX_ECDH_INIT = 30,
    MSG_KEX_ECDH_REPLY = 31,
};

enum {   // disconnect reason codes (RFC 4250 4.2.2)
    DISC_PROTOCOL_ERROR = 2,
    DISC_KEY_EXCHANGE_FAILED = 3,
    DISC_SERVICE_NOT_AVAILABLE = 7,
    DISC_BY_APPLICATION = 11,
};

typedef enum {
    SD_VERSION,   // reading the client's version line
    SD_KEX,       // the client's KEXINIT, then its ECDH_INIT
    SD_NEWKEYS,   // our NEWKEYS sent, waiting for the client's
    SD_SERVICE,   // keys are on: waiting for SERVICE_REQUEST
    SD_AUTH,      // ssh-userauth accepted
    SD_CLOSED,    // ended normally
    SD_DEAD,      // failed (error says why)
} sshd_state_t;

#define PAY_MAX (32768 + 64)   // largest payload we build

typedef struct sd_ev sd_ev_t;

struct sshd {
    sshd_state_t st;
    char error[256];
    sshd_opts_t opts;

    ssh_packet_t pkt;   // the packet layer (shared with the client engine)
    uint8_t *pay;       // payload being built

    uint8_t *i_c, *i_s;   // the two KEXINIT payloads (for H)
    size_t i_c_len, i_s_len;
    uint8_t session_id[SHA256_LEN];
    bool got_kexinit, early_packet, skip_guess;

    sd_ev_t *ev_head, *ev_tail, *ev_given;
};

// Fails the connection (once): error text, a DISCONNECT with code, then
// SD_DEAD. Returns -1.
int sshd_fail(sshd_t *s, uint32_t code, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

wire_writer_t sd_pay_begin(sshd_t *s, uint8_t msg);
int sd_pay_send(sshd_t *s, wire_writer_t *w);
