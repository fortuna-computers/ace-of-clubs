# ace/tls.h

TLS clients. Connect a TCP socket as usual, then upgrade the descriptor to TLS **in place** with `ace_tls_start`: from then on `read`, `write`, `send`, `recv`, `poll` and `close` carry the decrypted stream. Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

The kernel runs the session (mbedTLS) and checks the server's certificate against a bundle of well-known CAs in flash (Mozilla's), the hostname and the dates included; the dates need the clock set. The session belongs to the descriptor: the last close sends `close_notify` and frees it, also when the process ends. TLS 1.2 and 1.3, client side only; at most 12 sessions in the whole system.

On a TLS descriptor: `send` and `recv` take only `MSG_DONTWAIT` and `MSG_NOSIGNAL` (others: `EOPNOTSUPP`); `sendto` and `recvfrom` with an address give `EISCONN`; `sendmsg` and `recvmsg` give `EOPNOTSUPP`; `shutdown(SHUT_WR)` sends `close_notify` first. A `close_notify` from the server, or a TCP close without one, reads as end of file. With `O_NONBLOCK`, a write that fails with `EAGAIN` must be retried with the same bytes; `poll` can say readable when only part of a record has come, so a read may still give `EAGAIN`. Lua has no binding of its own: the `ssl` module ([lua-ssl](../lua/lua-ssl.md)) uses this. See also [sys/socket.h](../posix/socket.md) and the [fetch](../../user/apps/shell/fetch.md) command.

## Functions

- [`ace_tls_start`](#ace_tls_start)
- [`ace_tls_info`](#ace_tls_info)

## ace_tls_start

### Synopsis

```c fragment
#define ACE_TLS_NO_VERIFY 0x1   // skip the certificate check (curl's -k)

typedef struct {
    const char *hostname;  // sent as SNI and checked; NULL only with NO_VERIFY
    const char *ca_file;   // PEM file of trusted CAs replacing the built-in bundle; NULL = the bundle
    unsigned flags;        // ACE_TLS_NO_VERIFY
} ace_tls_opts_t;

int ace_tls_start(int fd, const ace_tls_opts_t *opts, char *err, size_t errlen);
```

### Description

Upgrades the connected TCP socket `fd` to TLS. It blocks through the handshake, even with `O_NONBLOCK` (Ctrl-C and `kill` still reach it; the socket's `SO_RCVTIMEO` applies).

### Parameters

- `fd`: a connected TCP socket
- `opts`: the options above
- `err, errlen`: where to put a one-line reason on failure (`err` may be `NULL`), such as "certificate has expired"

### Return value

0, or -1 on failure, and `fd` is still a plain socket. `errno`: `EBADF` (not open), `ENOTSOCK`, `EINVAL` (`opts` NULL, hostname NULL without `NO_VERIFY`, or not TCP), `ENOTCONN`, `EALREADY` (already TLS), `ENFILE` (12 sessions are open), `ENOENT`/`EACCES`/`EIO` (`ca_file` cannot be read or holds no certificate), `ECONNABORTED` (the handshake or the certificate check failed; `err` says why), `ETIMEDOUT`, `ENOMEM`, `EINTR`.

### Notes

See [the TLS example](../examples/ex-tls.md).

## ace_tls_info

### Synopsis

```c fragment
typedef struct {
    char version[16];   // "TLSv1.3"
    char cipher[64];
    char subject[128];  // the peer certificate's subject
    char issuer[128];
    int64_t not_after;  // its expiry, as time_t (UTC)
    bool verified;      // false with ACE_TLS_NO_VERIFY
    uint8_t fingerprint[32]; // SHA-256 of the peer certificate
} ace_tls_info_t;

int ace_tls_info(int fd, ace_tls_info_t *info);
```

### Description

The session's details, for `-v` style output. `fingerprint` is the SHA-256 of
the certificate's DER bytes, as `openssl x509 -noout -fingerprint -sha256`
prints it (without the colons), for pinning self-signed servers; all zero when
the peer sent no certificate. A program built against the older, smaller struct
must be rebuilt.

### Return value

0, or -1 with `EBADF` or `EINVAL` (`info` is `NULL`, or `fd` is not a TLS socket).
