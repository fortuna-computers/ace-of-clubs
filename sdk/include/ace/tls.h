// Ace of Clubs: TLS clients (task 8.11). Connect a TCP socket as usual,
// then upgrade the fd to TLS in place with ace_tls_start: from then on
// read, write, send, recv, poll and close carry the decrypted stream.
// Every call returns -1 and sets errno on failure.
//
// The kernel runs the session (mbedTLS) and checks the server's
// certificate against a bundle of well-known CAs in flash (Mozilla's),
// the hostname and the dates included; the dates need the clock set. The
// session belongs to the fd: the last close sends close_notify and frees
// it, also when the process ends. TLS 1.2 and 1.3, client side only; at
// most 8 sessions in the whole system.
//
// On a TLS fd: send and recv take only MSG_DONTWAIT and MSG_NOSIGNAL
// (others: EOPNOTSUPP); sendto/recvfrom with an address give EISCONN;
// sendmsg/recvmsg give EOPNOTSUPP; shutdown(SHUT_WR) sends close_notify
// first. A close_notify from the server, or a TCP close without one,
// reads as end of file. With O_NONBLOCK, a write that fails with EAGAIN
// must be retried with the same bytes; poll can say readable when only
// part of a record has come, so a read may still give EAGAIN.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACE_TLS_NO_VERIFY 0x1      // skip the certificate check (curl's -k)

typedef struct {
    const char *hostname;   // sent as SNI and checked against the
                            //   certificate; NULL only with NO_VERIFY
    const char *ca_file;    // PEM file of trusted CAs, which replaces the
                            //   built-in bundle; NULL = the bundle
    unsigned flags;         // ACE_TLS_NO_VERIFY
} ace_tls_opts_t;

// Upgrade connected TCP socket fd to TLS, in place: blocks through the
// handshake, even with O_NONBLOCK (Ctrl-C and kill still reach it; the
// socket's SO_RCVTIMEO applies). On failure fd is still a plain socket,
// and err (may be NULL) gets a one-line reason, e.g. "certificate has
// expired". Returns 0 or -1 with errno:
//   EBADF        fd is not open
//   ENOTSOCK     fd is not a socket
//   EINVAL       opts NULL, hostname NULL without NO_VERIFY, or not TCP
//   ENOTCONN     the socket is not connected
//   EALREADY     already TLS (or a handshake on it is going on)
//   ENFILE       8 sessions are open in the system
//   ENOENT, EACCES, EIO   ca_file can't be read, or holds no certificate
//                (err names the file)
//   ECONNABORTED the handshake or the certificate check failed (err says why)
//   ETIMEDOUT    SO_RCVTIMEO ran out during the handshake
//   ENOMEM, EINTR
int ace_tls_start(int fd, const ace_tls_opts_t *opts, char *err, size_t errlen);

typedef struct {
    char version[16];       // "TLSv1.3"
    char cipher[64];        // the suite's name
    char subject[128];      // the peer certificate's subject DN
    char issuer[128];       // and issuer DN
    int64_t not_after;      // its expiry, as time_t (UTC)
    bool verified;          // false with ACE_TLS_NO_VERIFY
    uint8_t fingerprint[32]; // SHA-256 of the peer certificate (DER); all zero without one
} ace_tls_info_t;

// The session's details, for -v style output. EBADF; EINVAL: info NULL,
// or fd is not a TLS socket.
int ace_tls_info(int fd, ace_tls_info_t *info);
