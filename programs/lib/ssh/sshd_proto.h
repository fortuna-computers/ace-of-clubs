// SSH-2 server engine without I/O (tasks 14.12b1, b2), the client engine's
// mirror (programs/sh/ssh/ssh_proto.h): the program feeds it bytes from the
// network, sends what it hands back, and acts on its events. Host-tested
// against the client engine.
//
// b1: the version exchange, the packet layer, one key exchange
// (curve25519-sha256 with strict KEX, ssh-ed25519 host key,
// chacha20-poly1305@openssh.com), and the "ssh-userauth" service. No
// rekeying: a client's second KEXINIT ends the connection.
// b2: login (password, ssh-ed25519 public key; the program decides who gets
// in) and one session channel: pty, shell, exec, subsystem, data both ways
// with flow control, window changes, exit status.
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
    SSHD_EV_CLOSED,          // the connection ended normally; text: why
    SSHD_EV_AUTH_PASSWORD,   // user, data/len (the password): answer with sshd_auth_reply
    SSHD_EV_AUTH_KEY,        // user, data/len (the key blob), has_sig: answer with sshd_auth_reply
    SSHD_EV_AUTH_OK,         // logged in: user, text (the method, for the log)
    SSHD_EV_PTY,             // a pty was asked for: text (TERM), cols, rows
    SSHD_EV_SHELL,           // the client wants a shell
    SSHD_EV_EXEC,            // the client wants a command: text
    SSHD_EV_SUBSYSTEM,       // the client wants a subsystem: text; answer with sshd_request_reply
    SSHD_EV_WINDOW,          // the client's terminal changed size: cols, rows
    SSHD_EV_DATA,            // data, len: what the client typed or sent
    SSHD_EV_EOF,             // the client will send no more data
} sshd_event_type_t;

// What one event holds (only the fields named at its type are set). Pointers
// stay valid until the next sshd_next_event or sshd_free; the password's
// copy is wiped then. Client text (user, TERM, subsystem) is NUL-terminated,
// control characters other than CR, LF and TAB shown as '?'. The exec
// command and the password keep every byte (NUL-terminated as well).
typedef struct {
    sshd_event_type_t type;
    const char *text;
    const char *user;
    const uint8_t *data;
    size_t len;
    bool has_sig;   // AUTH_KEY: the client proved it holds the key (the engine checked the signature)
    int cols, rows;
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

// ---- login ----
// The engine holds the client's input from SSHD_EV_AUTH_PASSWORD or
// SSHD_EV_AUTH_KEY until the answer, so the program may take its time (the
// pause after a wrong password lives there). Answers return 0, or -1 when
// the connection failed (see sshd_feed); with nothing to answer they do
// nothing.
// A password: ok lets the client in; not ok counts a wrong try, and at
// max_tries the connection is dropped. A key (has_sig false: the client
// asks whether the key would do): ok sends the "go ahead", not ok a refusal,
// neither counts. A key (has_sig true, signature already checked): ok lets
// the client in, not ok counts a try.
int sshd_auth_reply(sshd_t *s, bool ok);

// ---- the session ----
// Answers a SSHD_EV_SUBSYSTEM; the client's input is held until then.
// (SSHD_EV_SHELL and SSHD_EV_EXEC are accepted by the engine.)
int sshd_request_reply(sshd_t *s, bool ok);
// Data for the client: stream 0 is stdout, 1 stderr. Returns how many bytes
// were taken: fewer than n when the client's window is full (it reopens
// later: try the rest after the next sshd_feed).
size_t sshd_send(sshd_t *s, int stream, const uint8_t *p, size_t n);
void sshd_send_eof(sshd_t *s);
// Tells the client the command ended (status 0-255).
void sshd_exit_status(sshd_t *s, int status);
// Closes the channel; the connection ends when the client's CLOSE comes
// (SSHD_EV_CLOSED).
void sshd_close_channel(sshd_t *s);
