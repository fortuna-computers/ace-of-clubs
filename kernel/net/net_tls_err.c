// Why a TLS handshake failed (net_tls_err.h).
#define _POSIX_C_SOURCE 200809L   // gmtime_r on the host (-std=c11)
#include "net_tls_err.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    int ret;
    const char *text;
} code_text_t;

static const code_text_t codes[] = {
    { NET_TLS_E_CONN_EOF,          "connection closed during handshake" },
    { NET_TLS_E_PEER_CLOSE,        "connection closed during handshake" },
    { NET_TLS_E_HANDSHAKE_FAILURE, "no shared protocol or cipher" },
    { NET_TLS_E_BAD_VERSION,       "no shared protocol or cipher" },
    { NET_TLS_E_INVALID_RECORD,    "the server does not speak TLS" },
    { NET_TLS_E_DECODE_ERROR,      "the server does not speak TLS" },
    { NET_TLS_E_UNEXPECTED_MSG,    "the server does not speak TLS" },
    { NET_TLS_E_ALLOC_FAILED,      "out of memory" },
    { NET_TLS_E_X509_FATAL,        "unknown certificate authority" },
};

// Verify flags in the order they are told: the first one set wins.
static const struct {
    uint32_t flag;
    const char *text;
} flag_texts[] = {
    { NET_TLS_BAD_MISSING,     "the server sent no certificate" },
    { NET_TLS_BAD_NOT_TRUSTED, "unknown certificate authority" },
    { NET_TLS_BAD_CN_MISMATCH, "certificate is for another host" },
    { NET_TLS_BAD_EXPIRED,     "certificate has expired" },
    { NET_TLS_BAD_FUTURE,      "certificate not yet valid" },
};

static void verify_text(uint32_t flags, time_t now, time_t build, char *out, size_t size)
{
    for (size_t i = 0; i < sizeof flag_texts / sizeof flag_texts[0]; i++) {
        if (!(flags & flag_texts[i].flag))
            continue;
        bool dates = flag_texts[i].flag == NET_TLS_BAD_EXPIRED
                     || flag_texts[i].flag == NET_TLS_BAD_FUTURE;
        if (dates && now < build) {
            struct tm tm;
            gmtime_r(&now, &tm);
            snprintf(out, size, "system clock not set (date reads %04d-%02d-%02d)",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
            return;
        }
        snprintf(out, size, "%s", flag_texts[i].text);
        return;
    }
    snprintf(out, size, "certificate rejected (flags 0x%x)", (unsigned)flags);
}

void net_tls_err_text(int ret, uint32_t flags, int alert, int io_err,
                      time_t now, time_t build, char *out, size_t size)
{
    if (size == 0)
        return;
    if (io_err != 0) {
        snprintf(out, size, "network error: %s", strerror(io_err));
        return;
    }
    if (ret == NET_TLS_E_VERIFY_FAILED || (flags != 0 && ret == NET_TLS_E_FATAL_ALERT)) {
        verify_text(flags, now, build, out, size);
        return;
    }
    if (ret == NET_TLS_E_FATAL_ALERT) {
        snprintf(out, size, "handshake failed: server sent alert %d", alert);
        return;
    }
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        if (codes[i].ret == ret) {
            snprintf(out, size, "%s", codes[i].text);
            return;
        }
    }
    snprintf(out, size, "TLS error -0x%04X", (unsigned)-ret);
}
