/* libgit2's TLS stream on the Ace (task 14.24c): libgit2 has no HTTPS
 * backend here (git2_features.h), so https:// goes through this stream,
 * registered as GIT_STREAM_TLS. It is libgit2's own socket stream (host
 * lookup, connect, timeouts, read and write) with the socket upgraded in
 * place by ace_tls_start after the connect: from then on the kernel
 * encrypts what the socket stream reads and writes.
 *
 * The certificate is always checked (the kernel's CA bundle, the host name,
 * the dates). A failed check fails the connect: the socket is still plain
 * then, so a certificate callback must not be able to accept it. No
 * `wrap`, so no HTTPS through an HTTP CONNECT proxy. */
#include <string.h>

#include <ace/tls.h>

#include "common.h"
#include "streams/socket.h"
#include "git2/sys/stream.h"

#include "ace_libgit2.h"

typedef struct {
    git_stream parent;
    git_stream *io;         /* the socket stream underneath */
    char *host;             /* for SNI, the check and error messages */
    git_cert cert;          /* GIT_CERT_NONE: we can't hand out the DER */
} ace_tls_stream;

static int tls_connect(git_stream *stream)
{
    ace_tls_stream *st = (ace_tls_stream *)stream;
    int error;

    /* The socket stream gets the timeouts libgit2 set on ours. */
    st->io->timeout = st->parent.timeout;
    st->io->connect_timeout = st->parent.connect_timeout;
    if ((error = git_stream_connect(st->io)) < 0)
        return error;

    ace_tls_opts_t opts = { .hostname = st->host };
    char why[128] = "";
    int fd = ((git_socket_stream *)st->io)->s;
    if (ace_tls_start(fd, &opts, why, sizeof why) < 0) {
        git_error_set(GIT_ERROR_SSL, "TLS with %s failed: %s", st->host,
                      why[0] ? why : strerror(errno));
        return -1;
    }
    return 0;
}

static int tls_certificate(git_cert **out, git_stream *stream)
{
    ace_tls_stream *st = (ace_tls_stream *)stream;
    ace_tls_info_t info;

    if (ace_tls_info(((git_socket_stream *)st->io)->s, &info) < 0 || !info.verified) {
        git_error_set(GIT_ERROR_SSL, "the certificate of %s is not verified", st->host);
        return -1;
    }
    st->cert.cert_type = GIT_CERT_NONE;
    *out = &st->cert;
    return 0;
}

static ssize_t tls_read(git_stream *stream, void *data, size_t len)
{
    return git_stream_read(((ace_tls_stream *)stream)->io, data, len);
}

static ssize_t tls_write(git_stream *stream, const char *data, size_t len, int flags)
{
    return git_stream_write(((ace_tls_stream *)stream)->io, data, len, flags);
}

/* Closing the socket ends the session (close_notify) too. */
static int tls_close(git_stream *stream)
{
    return git_stream_close(((ace_tls_stream *)stream)->io);
}

static void tls_free(git_stream *stream)
{
    ace_tls_stream *st = (ace_tls_stream *)stream;

    git_stream_free(st->io);
    git__free(st->host);
    git__free(st);
}

static int tls_stream_new(git_stream **out, const char *host, const char *port)
{
    ace_tls_stream *st;
    int error;

    st = git__calloc(1, sizeof(*st));
    GIT_ERROR_CHECK_ALLOC(st);
    if ((error = git_socket_stream_new(&st->io, host, port)) < 0) {
        git__free(st);
        return error;
    }
    st->host = git__strdup(host);
    if (!st->host) {
        git_stream_free(st->io);
        git__free(st);
        return -1;
    }

    st->parent.version = GIT_STREAM_VERSION;
    st->parent.encrypted = 1;
    st->parent.timeout = st->io->timeout;
    st->parent.connect_timeout = st->io->connect_timeout;
    st->parent.connect = tls_connect;
    st->parent.certificate = tls_certificate;
    st->parent.read = tls_read;
    st->parent.write = tls_write;
    st->parent.close = tls_close;
    st->parent.free = tls_free;

    *out = &st->parent;
    return 0;
}

int ace_libgit2_init(void)
{
    git_stream_registration reg = {
        .version = GIT_STREAM_VERSION,
        .init = tls_stream_new,
    };
    return git_stream_register(GIT_STREAM_TLS, &reg);
}
