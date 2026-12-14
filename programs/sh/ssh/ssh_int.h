// Inside the SSH engine (task 8.12b): what the transport (ssh_proto.c:
// version, packets, key exchange, events) and the connection layer
// (ssh_conn.c: login and the session channel) share. Not for the program.
#pragma once
#include <stdarg.h>

#include "cipher.h"
#include "kex.h"
#include "ssh_proto.h"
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
    MSG_USERAUTH_BANNER = 53,
    MSG_USERAUTH_INFO_REQUEST = 60,   // also PASSWD_CHANGEREQ during a password try
    MSG_USERAUTH_INFO_RESPONSE = 61,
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
    DISC_NO_MORE_AUTH_METHODS = 14,
    DISC_BY_APPLICATION = 11,
};

typedef enum {
    ST_VERSION,       // reading the server's version line
    ST_KEX,           // KEXINIT and ECDH_REPLY
    ST_HOSTKEY,       // waiting for ssh_hostkey_ok (input is held)
    ST_NEWKEYS,       // our NEWKEYS sent, waiting for the server's
    ST_SERVICE,       // SERVICE_REQUEST sent
    ST_AUTH_NONE,     // the "none" request, to learn the methods
    ST_AUTH_ANSWER,   // waiting for ssh_auth_answer
    ST_AUTH_PASSWORD, // a password try sent
    ST_AUTH_KI,       // keyboard-interactive in progress
    ST_CH_OPEN,       // CHANNEL_OPEN sent
    ST_CH_PTY,        // pty-req sent
    ST_CH_EXEC,       // shell or exec sent
    ST_SESSION,       // ready: data both ways
    ST_CLOSED,        // ended normally
    ST_DEAD,          // failed (error says why)
} ssh_state_t;

typedef enum { AUTH_PASSWORD, AUTH_KI } auth_method_t;

#define PAY_MAX      (32768 + 64)   // largest payload we build
#define DATA_MAX     32768          // data bytes per CHANNEL_DATA we send
#define LOCAL_WINDOW 65536
#define LOCAL_MAXPKT 32768

typedef struct ev_item ev_item_t;

struct ssh {
    ssh_state_t st;
    char error[256];
    char *user, *host, *command, *term;
    bool pty;
    int cols, rows;

    uint8_t *in, *out, *pay;   // received bytes, bytes to send, payload being built
    size_t in_len, in_cap, out_len, out_cap;

    // transport
    int junk_lines;                      // lines before the server's version
    char v_s[256];                       // its version line, without CR LF
    uint8_t *i_c, *i_s;                  // the two KEXINIT payloads (for H)
    size_t i_c_len, i_s_len;
    uint8_t priv[KEX_KEY_LEN], q_c[KEX_KEY_LEN];
    uint8_t session_id[SHA256_LEN];
    bool got_kexinit, strict, early_packet, kex_done;
    bool enc_in, enc_out;
    cipher_t c_in, c_out, next_in, next_out;
    uint32_t seq_in, seq_out;

    ev_item_t *ev_head, *ev_tail, *ev_given;

    // connection
    auth_method_t method;
    int tries_left;
    int ki_n;                            // prompts the server asked for
    uint32_t peer_id, peer_window, peer_max, local_window;
    bool sent_eof;
};

// Fails the connection (once): error text, a DISCONNECT with code when
// packets are encrypted, then ST_DEAD. Returns -1.
int ssh_fail(ssh_t *s, uint32_t code, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

// Building and sending packets: pay_begin starts s->pay with the message
// number; pay_send sends it (-1: failed).
wire_writer_t pay_begin(ssh_t *s, uint8_t msg);
int pay_send(ssh_t *s, wire_writer_t *w);
int send_disconnect(ssh_t *s, uint32_t code, const char *text);

// Events: ev_new queues one with room for cap more bytes (NULL: failed);
// ev_text copies server text in (sanitized, NUL-terminated), ev_bytes raw.
ev_item_t *ev_new(ssh_t *s, ssh_event_type_t type, size_t cap);
ssh_event_t *ev_of(ev_item_t *it);
const char *ev_text(ev_item_t *it, const uint8_t *p, size_t n);
const uint8_t *ev_bytes(ev_item_t *it, const uint8_t *p, size_t n);

// Control characters other than CR, LF, TAB become '?' (terminal escape
// injection); out gets at most cap - 1 bytes and a NUL.
void ssh_sanitize(char *out, size_t cap, const uint8_t *p, size_t n);

// The connection layer (ssh_conn.c). conn_start runs once both NEWKEYS are
// through; conn_packet takes every later message the transport does not:
// 0 handled, -1 failed, 1 not ours (the transport answers UNIMPLEMENTED).
int conn_start(ssh_t *s);
int conn_packet(ssh_t *s, uint8_t msg, wire_reader_t *r);
