// Host unit tests for the TLS error texts (net_tls_err.c). Run with
// `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "net_tls_err.h"

#define BUILD ((time_t)1796515200)   // 2026-12-06
#define LATER (BUILD + 86400)

static char out[128];

static const char *text(int ret, uint32_t flags, int alert, int io_err, time_t now)
{
    memset(out, 'x', sizeof out);
    net_tls_err_text(ret, flags, alert, io_err, now, BUILD, out, sizeof out);
    return out;
}

static void test_codes(void)
{
    assert(strcmp(text(NET_TLS_E_CONN_EOF, 0, 0, 0, LATER),
                  "connection closed during handshake") == 0);
    assert(strcmp(text(NET_TLS_E_PEER_CLOSE, 0, 0, 0, LATER),
                  "connection closed during handshake") == 0);
    assert(strcmp(text(NET_TLS_E_HANDSHAKE_FAILURE, 0, 0, 0, LATER),
                  "no shared protocol or cipher") == 0);
    assert(strcmp(text(NET_TLS_E_BAD_VERSION, 0, 0, 0, LATER),
                  "no shared protocol or cipher") == 0);
    assert(strcmp(text(NET_TLS_E_INVALID_RECORD, 0, 0, 0, LATER),
                  "the server does not speak TLS") == 0);
    assert(strcmp(text(NET_TLS_E_DECODE_ERROR, 0, 0, 0, LATER),
                  "the server does not speak TLS") == 0);
    assert(strcmp(text(NET_TLS_E_UNEXPECTED_MSG, 0, 0, 0, LATER),
                  "the server does not speak TLS") == 0);
    assert(strcmp(text(NET_TLS_E_ALLOC_FAILED, 0, 0, 0, LATER), "out of memory") == 0);
    // The bundle's check fails an unknown root this way (no flags).
    assert(strcmp(text(NET_TLS_E_X509_FATAL, 0, 0, 0, LATER),
                  "unknown certificate authority") == 0);
    assert(strcmp(text(NET_TLS_E_FATAL_ALERT, 0, 40, 0, LATER),
                  "handshake failed: server sent alert 40") == 0);
    assert(strcmp(text(-0x1234, 0, 0, 0, LATER), "TLS error -0x1234") == 0);
    // A socket error wins over the code it caused.
    char want[128];
    snprintf(want, sizeof want, "network error: %s", strerror(ECONNRESET));
    assert(strcmp(text(-0x004C, 0, 0, ECONNRESET, LATER), want) == 0);
}

static void test_flags(void)
{
    const int v = NET_TLS_E_VERIFY_FAILED;
    assert(strcmp(text(v, NET_TLS_BAD_EXPIRED, 0, 0, LATER), "certificate has expired") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_FUTURE, 0, 0, LATER), "certificate not yet valid") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_CN_MISMATCH, 0, 0, LATER),
                  "certificate is for another host") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_NOT_TRUSTED, 0, 0, LATER),
                  "unknown certificate authority") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_MISSING, 0, 0, LATER),
                  "the server sent no certificate") == 0);
    assert(strcmp(text(v, 0x4000, 0, 0, LATER), "certificate rejected (flags 0x4000)") == 0);

    // Several at once: unknown CA, then another host, then the dates.
    uint32_t all = NET_TLS_BAD_EXPIRED | NET_TLS_BAD_CN_MISMATCH | NET_TLS_BAD_NOT_TRUSTED;
    assert(strcmp(text(v, all, 0, 0, LATER), "unknown certificate authority") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_EXPIRED | NET_TLS_BAD_CN_MISMATCH, 0, 0, LATER),
                  "certificate is for another host") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_EXPIRED | NET_TLS_BAD_FUTURE, 0, 0, LATER),
                  "certificate has expired") == 0);
    // mbedTLS may report the failed check as a fatal alert it sent.
    assert(strcmp(text(NET_TLS_E_FATAL_ALERT, NET_TLS_BAD_EXPIRED, 42, 0, LATER),
                  "certificate has expired") == 0);
}

static void test_clock_not_set(void)
{
    const int v = NET_TLS_E_VERIFY_FAILED;
    time_t y2000 = 946684800;   // 2000-01-01
    assert(strcmp(text(v, NET_TLS_BAD_FUTURE, 0, 0, y2000),
                  "system clock not set (date reads 2000-01-01)") == 0);
    assert(strcmp(text(v, NET_TLS_BAD_EXPIRED, 0, 0, y2000),
                  "system clock not set (date reads 2000-01-01)") == 0);
    // Other reasons are told as they are.
    assert(strcmp(text(v, NET_TLS_BAD_NOT_TRUSTED | NET_TLS_BAD_FUTURE, 0, 0, y2000),
                  "unknown certificate authority") == 0);
}

static void test_short_buffer(void)
{
    char small[8];
    net_tls_err_text(NET_TLS_E_CONN_EOF, 0, 0, 0, LATER, BUILD, small, sizeof small);
    assert(strcmp(small, "connect") == 0);
    net_tls_err_text(NET_TLS_E_CONN_EOF, 0, 0, 0, LATER, BUILD, small, 0);   // no write
}

int main(void)
{
    test_codes();
    test_flags();
    test_clock_not_set();
    test_short_buffer();
    printf("test_net_tls_err: all passed\n");
    return 0;
}
