// Why a TLS handshake failed, as one short line for people (net_tls.c,
// <ace/tls.h>'s err). Pure: no mbedTLS headers, so the host tests build it;
// net_tls.c checks the numbers below against mbedTLS's.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

// mbedTLS's return codes the table knows (mbedtls/ssl.h, x509.h).
#define NET_TLS_E_VERIFY_FAILED     (-0x2700)   // MBEDTLS_ERR_X509_CERT_VERIFY_FAILED
#define NET_TLS_E_FATAL_ALERT       (-0x7780)   // MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE
#define NET_TLS_E_CONN_EOF          (-0x7280)   // MBEDTLS_ERR_SSL_CONN_EOF
#define NET_TLS_E_PEER_CLOSE        (-0x7880)   // MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY
#define NET_TLS_E_HANDSHAKE_FAILURE (-0x6E00)   // MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE
#define NET_TLS_E_BAD_VERSION       (-0x6E80)   // MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION
#define NET_TLS_E_INVALID_RECORD    (-0x7200)   // MBEDTLS_ERR_SSL_INVALID_RECORD
#define NET_TLS_E_DECODE_ERROR      (-0x7300)   // MBEDTLS_ERR_SSL_DECODE_ERROR
#define NET_TLS_E_UNEXPECTED_MSG    (-0x7700)   // MBEDTLS_ERR_SSL_UNEXPECTED_MESSAGE
#define NET_TLS_E_ALLOC_FAILED      (-141)      // MBEDTLS_ERR_SSL_ALLOC_FAILED (PSA's)
// What a certificate check gives when its callback fails it: ESP-IDF's
// bundle does so for a certificate no root in it signed.
#define NET_TLS_E_X509_FATAL        (-0x3000)   // MBEDTLS_ERR_X509_FATAL_ERROR

// Certificate verify flags (MBEDTLS_X509_BADCERT_*).
#define NET_TLS_BAD_EXPIRED     0x01u
#define NET_TLS_BAD_CN_MISMATCH 0x04u
#define NET_TLS_BAD_NOT_TRUSTED 0x08u
#define NET_TLS_BAD_MISSING     0x40u
#define NET_TLS_BAD_FUTURE      0x0200u

// The text for a failed handshake, in out (always terminated, cut to size).
//   ret     the handshake's mbedTLS code
//   flags   the certificate's verify flags (0: none)
//   alert   the fatal alert the server sent (used with NET_TLS_E_FATAL_ALERT)
//   io_err  an errno from the socket (0: none), which wins over ret
//   now     the clock; build the firmware's build time: a date failure
//           with now before build means the clock was never set
// Among the verify flags, an unknown CA wins (nothing else about an
// untrusted certificate matters), then another host, then the dates.
void net_tls_err_text(int ret, uint32_t flags, int alert, int io_err,
                      time_t now, time_t build, char *out, size_t size);
