// Connection layer shared by the IMAP, SMTP and NNTP clients (tasks 8.18c-d, 17.20a): a TCP
// connection with optional TLS (implicit, or STARTTLS later), a buffered
// reader with an inactivity timeout and a cancel descriptor, and a growing
// buffer. Blocking; one connection per mconn_t, one thread at a time.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// Where and how to connect. Port 993 (IMAP), 465 (SMTP) and 563 (NNTP) are implicit TLS;
// any other port starts in plain text and must upgrade with STARTTLS.
typedef struct {
    const char *host;
    int port;
    const char *user, *pass;
    int timeout_ms;     // longest wait for the server (connect, or between bytes); <= 0: none
    int cancel_fd;      // a descriptor that becomes readable to abort a wait (ECANCELED); -1: none
} mail_server_t;

// A growing byte buffer, always NUL-terminated after an append.
typedef struct {
    char *p;
    size_t len, cap;
} mbuf_t;

// Appends n bytes: 0, or -1 with errno = ENOMEM.
int mbuf_append(mbuf_t *b, const char *data, size_t n);
void mbuf_free(mbuf_t *b);

typedef struct {
    int fd;
    int timeout_ms, cancel_fd;
    bool tls;                   // the descriptor has been upgraded
    char in[2048];              // read-ahead
    size_t in_pos, in_len;
} mconn_t;

// Connects to s->host:s->port (and runs the TLS handshake when the port is an
// implicit TLS one). 0, or -1 with errno (ECONNREFUSED, ETIMEDOUT, ECANCELED,
// EHOSTUNREACH for a name that does not resolve, EPROTO for TLS) and a one-line
// reason in why.
int mconn_open(mconn_t *c, const mail_server_t *s, char *why, size_t whylen);

// True if the port of s starts with TLS.
bool mconn_implicit_tls(const mail_server_t *s);

// Upgrades an open plain connection (after the server said "go ahead"). Bytes
// already read ahead are an error: EPROTO. Same errors as mconn_open.
int mconn_starttls(mconn_t *c, const mail_server_t *s, char *why, size_t whylen);

// Appends the next line, CRLF included, to b. Fails with EMSGSIZE if b would
// pass max bytes. 0, or -1 with errno: ETIMEDOUT, ECANCELED, EIO (the server
// closed the connection).
int mconn_getline(mconn_t *c, mbuf_t *b, size_t max);

// Reads n bytes: appended to b (b may be NULL: they are dropped). Same errors.
int mconn_read(mconn_t *c, mbuf_t *b, size_t n);

// Like mconn_read into a plain buffer.
int mconn_read_raw(mconn_t *c, char *out, size_t n);

// Sends all n bytes: 0, or -1 with errno (EIO when the peer is gone).
int mconn_send(mconn_t *c, const char *data, size_t n);

// Closes the descriptor (also the TLS session). Safe twice.
void mconn_close(mconn_t *c);
