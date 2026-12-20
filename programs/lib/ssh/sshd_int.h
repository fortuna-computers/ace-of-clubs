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
    MSG_USERAUTH_REQUEST = 50,
    MSG_USERAUTH_FAILURE = 51,
    MSG_USERAUTH_SUCCESS = 52,
    MSG_USERAUTH_PK_OK = 60,
    MSG_GLOBAL_REQUEST = 80,
    MSG_REQUEST_FAILURE = 82,
    MSG_CHANNEL_OPEN = 90,
    MSG_CHANNEL_OPEN_CONFIRMATION = 91,
    MSG_CHANNEL_OPEN_FAILURE = 92,
    MSG_CHANNEL_WINDOW_ADJUST = 93,
    MSG_CHANNEL_DATA = 94,
    MSG_CHANNEL_EXTENDED_DATA = 95,
    MSG_CHANNEL_EOF = 96,
    MSG_CHANNEL_CLOSE = 97,
    MSG_CHANNEL_REQUEST = 98,
    MSG_CHANNEL_SUCCESS = 99,
    MSG_CHANNEL_FAILURE = 100,
};

enum {   // disconnect reason codes (RFC 4250 4.2.2)
    DISC_PROTOCOL_ERROR = 2,
    DISC_KEY_EXCHANGE_FAILED = 3,
    DISC_SERVICE_NOT_AVAILABLE = 7,
    DISC_BY_APPLICATION = 11,
    DISC_NO_MORE_AUTH_METHODS = 14,
};

enum { OPEN_ADMIN_PROHIBITED = 1 };   // CHANNEL_OPEN_FAILURE reason (RFC 4254 5.1)

typedef enum {
    SD_VERSION,   // reading the client's version line
    SD_KEX,       // the client's KEXINIT, then its ECDH_INIT
    SD_NEWKEYS,   // our NEWKEYS sent, waiting for the client's
    SD_SERVICE,   // keys are on: waiting for SERVICE_REQUEST
    SD_AUTH,      // ssh-userauth accepted: the login
    SD_CONNECTED, // logged in: the connection layer
    SD_CLOSED,    // ended normally
    SD_DEAD,      // failed (error says why)
} sshd_state_t;

#define PAY_MAX (32768 + 64)   // largest payload we build
#define DATA_MAX 32768          // data bytes per CHANNEL_DATA we send
#define LOCAL_WINDOW 65536
#define LOCAL_MAXPKT 32768
#define USER_MAX 128            // longest user name taken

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

    // the connection layer (sshd_conn.c)
    bool hold;   // input is held: the program owes an answer (pend, or a subsystem)
    enum { PEND_NONE, PEND_PASSWORD, PEND_KEY_QUERY, PEND_KEY_SIGNED } pend;
    bool hold_subsys;
    int fails;                  // wrong logins so far
    char user[USER_MAX + 2];    // the login's user name, sanitized
    uint8_t pend_blob[64];      // the key being tried, for PK_OK
    size_t pend_blob_n;
    bool ch_open, ch_started, ch_pty, ch_eof_sent, ch_close_sent;
    uint32_t peer_id, peer_window, peer_max, local_window;
};

// Fails the connection (once): error text, a DISCONNECT with code, then
// SD_DEAD. Returns -1.
int sshd_fail(sshd_t *s, uint32_t code, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

wire_writer_t sd_pay_begin(sshd_t *s, uint8_t msg);
int sd_pay_send(sshd_t *s, wire_writer_t *w);

// Handles what the packet layer holds, until it runs out, the connection
// ends or the program owes an answer (s->hold). 0, or -1 when it failed.
int sd_process(sshd_t *s);

// Events: sd_ev_new queues one with room for cap bytes of copied data (NULL:
// failed, the connection is dead); sd_ev_text copies client text in
// (sanitized, NUL-terminated), sd_ev_bytes raw (NUL-terminated); sd_ev_secret
// has the copy wiped when the event is dropped.
sd_ev_t *sd_ev_new(sshd_t *s, sshd_event_type_t type, size_t cap);
sshd_event_t *sd_ev_of(sd_ev_t *it);
const char *sd_ev_text(sd_ev_t *it, const uint8_t *p, size_t n);
const uint8_t *sd_ev_bytes(sd_ev_t *it, const uint8_t *p, size_t n);
void sd_ev_secret(sd_ev_t *it);

// Control characters other than CR, LF, TAB become '?'; out gets at most cap - 1 bytes and a NUL.
void sd_sanitize(char *out, size_t cap, const uint8_t *p, size_t n);

// The connection layer. sd_conn_packet takes every message the transport
// does not once the service is accepted: 0 handled, -1 failed, 1 not ours
// (the transport answers UNIMPLEMENTED).
int sd_conn_packet(sshd_t *s, uint8_t msg, wire_reader_t *r);
