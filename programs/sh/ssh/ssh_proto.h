// SSH-2 client engine without I/O (task 8.12b), like telnet_proto.c: the
// program feeds it bytes from the network, sends what it hands back, and acts
// on its events. Host-tested against a fake server.
//
// It does the version exchange, the binary packet layer, one key exchange
// (curve25519-sha256 with strict KEX, ssh-ed25519 host keys,
// chacha20-poly1305@openssh.com), the host-key signature check (whether to
// trust the key is the program's question), login by password or
// keyboard-interactive, and one session channel (pty or not, shell or exec)
// with flow control, window changes, EOF and exit status. No rekeying: a
// server's second KEXINIT ends the connection.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SSH_VERSION      "SSH-2.0-AceOfClubs_1.0"
#define SSH_MAX_PROMPTS  8
#define SSH_AUTH_TRIES   3

typedef struct ssh ssh_t;

typedef struct {
    const char *user;
    const char *host;      // only for the password prompt's text
    const char *command;   // NULL: an interactive shell
    bool pty;              // ask for a pty
    const char *term;      // TERM for the pty request
    int cols, rows;
} ssh_opts_t;

typedef enum {
    SSH_EV_HOSTKEY,       // key, key_len, key_type, fingerprint: answer with ssh_hostkey_ok
    SSH_EV_BANNER,        // text (control characters shown as '?')
    SSH_EV_PROMPT,        // name, instruction, prompts/echo: answer with ssh_auth_answer
    SSH_EV_AUTH_FAILED,   // a login try failed; tries_left more
    SSH_EV_READY,         // session open, pty and shell/command accepted
    SSH_EV_DATA,          // data, len; stream 0 stdout, 1 stderr
    SSH_EV_EXIT,          // the remote command ended: status, or signal (non-NULL)
    SSH_EV_CLOSED,        // the connection ended normally; text: why
} ssh_event_type_t;

// What one event holds. Its pointers stay valid until the next
// ssh_next_event or ssh_free. Server text is NUL-terminated, with control
// characters other than CR, LF and TAB replaced by '?'.
typedef struct {
    ssh_event_type_t type;
    const char *text;
    const uint8_t *key;
    size_t key_len;
    const char *key_type;
    const char *fingerprint;
    const char *name, *instruction;
    int n_prompts;
    const char *prompts[SSH_MAX_PROMPTS];
    bool echo[SSH_MAX_PROMPTS];
    int tries_left;
    int stream;
    const uint8_t *data;
    size_t len;
    int status;
    const char *signal;
} ssh_event_t;

// A new connection; the version line and KEXINIT are already waiting in its
// output. NULL when out of memory or getentropy fails. o's strings are copied.
ssh_t *ssh_new(const ssh_opts_t *o);
void ssh_free(ssh_t *s);   // wipes the keys

// Bytes from the network. 0, or -1 when the connection failed (then and
// ever after; ssh_error says why, and the output may still hold a
// DISCONNECT worth sending).
int ssh_feed(ssh_t *s, const uint8_t *p, size_t n);
// The bytes waiting for the network (0 when none); after sending some, say
// how many with ssh_output_done.
size_t ssh_output(ssh_t *s, const uint8_t **p);
void ssh_output_done(ssh_t *s, size_t n);
// The next event, one at a time; false when none is waiting.
bool ssh_next_event(ssh_t *s, ssh_event_t *ev);
// What failed, for the user ("" while nothing has).
const char *ssh_error(const ssh_t *s);
// True once the connection is over (failed, closed or disconnected).
bool ssh_done(const ssh_t *s);

// Answers. Each returns 0, or -1 when the connection failed (see ssh_feed).
int ssh_hostkey_ok(ssh_t *s);   // the program trusts the key: go on
int ssh_auth_answer(ssh_t *s, const char *const *answers, int n);   // wiped once sent

// The session (after SSH_EV_READY; before it they do nothing).
// ssh_send: how many bytes were taken; fewer than n when the server's window
// is full (it reopens later: try the rest after the next ssh_feed).
size_t ssh_send(ssh_t *s, const uint8_t *p, size_t n);
void ssh_send_eof(ssh_t *s);
void ssh_window_change(ssh_t *s, int cols, int rows);
// Ends the connection: a DISCONNECT with why goes to the output.
void ssh_disconnect(ssh_t *s, const char *why);
