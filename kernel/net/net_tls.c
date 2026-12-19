// TLS client sessions (task 8.11; net.h): ESP-IDF's mbedTLS on an lwIP
// socket. The socket is non-blocking (net_sock.c), so mbedTLS's I/O
// callbacks turn "not now" into MBEDTLS_ERR_SSL_WANT_READ/WRITE, and every
// call here returns -EAGAIN instead of waiting: the socket file kind
// (file_sock.c) does the waiting, kill-safe, as for plain sockets.
// mbedTLS allocates in PSRAM (CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC); PSA
// crypto is started by ESP-IDF at boot.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/lock.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"
#include "net.h"
#include "net_tls_err.h"

static const char *TAG = "net";

// net_tls_err.h restates mbedTLS's numbers so it builds on the host.
_Static_assert(NET_TLS_E_VERIFY_FAILED == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED
               && NET_TLS_E_FATAL_ALERT == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE
               && NET_TLS_E_CONN_EOF == MBEDTLS_ERR_SSL_CONN_EOF
               && NET_TLS_E_PEER_CLOSE == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY
               && NET_TLS_E_HANDSHAKE_FAILURE == MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE
               && NET_TLS_E_BAD_VERSION == MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION
               && NET_TLS_E_INVALID_RECORD == MBEDTLS_ERR_SSL_INVALID_RECORD
               && NET_TLS_E_DECODE_ERROR == MBEDTLS_ERR_SSL_DECODE_ERROR
               && NET_TLS_E_UNEXPECTED_MSG == MBEDTLS_ERR_SSL_UNEXPECTED_MESSAGE
               && NET_TLS_E_ALLOC_FAILED == MBEDTLS_ERR_SSL_ALLOC_FAILED
               && NET_TLS_E_X509_FATAL == MBEDTLS_ERR_X509_FATAL_ERROR,
               "net_tls_err.h codes");
_Static_assert(NET_TLS_BAD_EXPIRED == MBEDTLS_X509_BADCERT_EXPIRED
               && NET_TLS_BAD_CN_MISMATCH == MBEDTLS_X509_BADCERT_CN_MISMATCH
               && NET_TLS_BAD_NOT_TRUSTED == MBEDTLS_X509_BADCERT_NOT_TRUSTED
               && NET_TLS_BAD_MISSING == MBEDTLS_X509_BADCERT_MISSING
               && NET_TLS_BAD_FUTURE == MBEDTLS_X509_BADCERT_FUTURE,
               "net_tls_err.h flags");

#define HOST_LOG_MAX 63

struct net_tls {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt ca;         // the program's CAs (opts.ca_pem), if any
    SemaphoreHandle_t lock;      // one mbedTLS call at a time
    SemaphoreHandle_t wlock;     // one writer at a time, across a whole send (sealed)
    int s;                       // lwIP's socket
    int io_err;                  // errno of the socket's last failure; 0 none
    bool verify;
    bool eof;                    // the peer closed: reads give 0 from now on
    size_t sealed;               // bytes of a record a write left unsent (-EAGAIN)
    char host[HOST_LOG_MAX + 1]; // for the log
};

// Sessions open (at most NET_TLS_MAX), and the first bundle attach, which
// ESP-IDF does without a lock of its own.
static _lock_t count_lock;
static int count;

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    net_tls_t *t = ctx;
    ssize_t n = net_sock_sendto(t->s, buf, len, 0, NULL, 0);
    if (n >= 0)
        return (int)n;
    if (n == -EAGAIN)
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    t->io_err = (int)-n;
    return MBEDTLS_ERR_NET_SEND_FAILED;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    net_tls_t *t = ctx;
    ssize_t n = net_sock_recvfrom(t->s, buf, len, 0, NULL, NULL);
    if (n >= 0)
        return (int)n;   // 0: the TCP connection ended
    if (n == -EAGAIN)
        return MBEDTLS_ERR_SSL_WANT_READ;
    t->io_err = (int)-n;
    return MBEDTLS_ERR_NET_RECV_FAILED;
}

static void set_err(char *err, size_t errlen, const char *text)
{
    if (err != NULL && errlen > 0)
        snprintf(err, errlen, "%s", text);
}

int net_tls_new(int s, const net_tls_opts_t *opts, net_tls_t **out, char *err, size_t errlen)
{
    if (opts == NULL || (opts->hostname == NULL && !opts->no_verify))
        return -EINVAL;
    _lock_acquire(&count_lock);
    bool full = count >= NET_TLS_MAX;
    if (!full)
        count++;
    _lock_release(&count_lock);
    if (full)
        return -ENFILE;

    net_tls_t *t = heap_caps_calloc(1, sizeof *t, MALLOC_CAP_SPIRAM);
    if (t == NULL || (t->lock = xSemaphoreCreateMutex()) == NULL
        || (t->wlock = xSemaphoreCreateMutex()) == NULL) {
        if (t != NULL && t->lock != NULL)
            vSemaphoreDelete(t->lock);
        free(t);
        _lock_acquire(&count_lock);
        count--;
        _lock_release(&count_lock);
        return -ENOMEM;
    }
    t->s = s;
    t->verify = !opts->no_verify;
    snprintf(t->host, sizeof t->host, "%s", opts->hostname != NULL ? opts->hostname : "?");
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_x509_crt_init(&t->ca);

    int ret = mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT,
                                          MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
    int result = 0;
    if (ret != 0) {
        result = -ENOMEM;
    } else if (!t->verify) {
        mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_NONE);
    } else if (opts->ca_pem != NULL) {
        ret = mbedtls_x509_crt_parse(&t->ca, (const unsigned char *)opts->ca_pem, opts->ca_len);
        // A positive result: some certificates parsed, some not; fine if
        // at least one did.
        if (ret < 0 || t->ca.version == 0) {
            set_err(err, errlen, "no usable certificate in it");
            result = -EIO;
        } else {
            mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
            mbedtls_ssl_conf_ca_chain(&t->conf, &t->ca, NULL);
        }
    } else {
        mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        _lock_acquire(&count_lock);
        esp_err_t e = esp_crt_bundle_attach(&t->conf);
        _lock_release(&count_lock);
        if (e != ESP_OK)
            result = -ENOMEM;
    }
    if (result == 0 && mbedtls_ssl_setup(&t->ssl, &t->conf) != 0)
        result = -ENOMEM;
    // SNI is sent whenever there is a name, checked or not.
    if (result == 0 && opts->hostname != NULL
        && mbedtls_ssl_set_hostname(&t->ssl, opts->hostname) != 0)
        result = -EINVAL;
    if (result != 0) {
        net_tls_free(t);
        return result;
    }
    mbedtls_ssl_set_bio(&t->ssl, t, bio_send, bio_recv, NULL);
    *out = t;
    return 0;
}

// The firmware's build date (UTC midnight), from __DATE__ ("Dec  6 2026"):
// a clock before it was never set.
static time_t build_time(void)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = { 0 };
    int day = 1, year = 1970;
    sscanf(__DATE__, "%3s %d %d", mon, &day, &year);
    const char *at = strstr(months, mon);
    struct tm tm = { .tm_year = year - 1900, .tm_mon = at != NULL ? (int)(at - months) / 3 : 0,
                     .tm_mday = day };
    return mktime(&tm);
}

int net_tls_handshake(net_tls_t *t, char *err, size_t errlen)
{
    xSemaphoreTake(t->lock, portMAX_DELAY);
    int ret = mbedtls_ssl_handshake(&t->ssl);
    if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
        xSemaphoreGive(t->lock);
        return -EAGAIN;
    }
    if (ret == 0) {
        ESP_LOGI(TAG, "tls: %s: %s, %s, %s", t->host, mbedtls_ssl_get_version(&t->ssl),
                 mbedtls_ssl_get_ciphersuite(&t->ssl), t->verify ? "verified" : "not verified");
        xSemaphoreGive(t->lock);
        return 0;
    }
    uint32_t flags = t->verify ? mbedtls_ssl_get_verify_result(&t->ssl) : 0;
    if (flags == UINT32_MAX)   // no certificate was checked
        flags = 0;
    int alert = ret == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE
                ? mbedtls_ssl_get_fatal_alert(&t->ssl) : 0;
    char text[128];
    net_tls_err_text(ret, flags, alert, t->io_err, time(NULL), build_time(), text, sizeof text);
    xSemaphoreGive(t->lock);
    ESP_LOGW(TAG, "tls: %s: handshake failed (-0x%04x): %s", t->host, (unsigned)-ret, text);
    set_err(err, errlen, text);
    return ret == MBEDTLS_ERR_SSL_ALLOC_FAILED ? -ENOMEM : -ECONNABORTED;
}

ssize_t net_tls_read(net_tls_t *t, void *buf, size_t len)
{
    // mbedtls_ssl_read with len 0 would consume a record and return 0,
    // which reads as end of stream.
    if (len == 0)
        return 0;
    xSemaphoreTake(t->lock, portMAX_DELAY);
    int ret = 0;
    if (!t->eof) {
        do
            ret = mbedtls_ssl_read(&t->ssl, buf, len);
        while (ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET);
    }
    ssize_t n;
    if (ret > 0)
        n = ret;
    else if (ret == 0 || ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY
             || ret == MBEDTLS_ERR_SSL_CONN_EOF) {
        t->eof = true;
        n = 0;
    } else if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
        n = -EAGAIN;
    else if (t->io_err != 0)
        n = -t->io_err;
    else if (ret == MBEDTLS_ERR_SSL_ALLOC_FAILED)
        n = -ENOMEM;
    else
        n = -EIO;
    xSemaphoreGive(t->lock);
    return n;
}

bool net_tls_write_lock(net_tls_t *t, unsigned ms)
{
    return xSemaphoreTake(t->wlock, pdMS_TO_TICKS(ms)) == pdTRUE;
}

void net_tls_write_unlock(net_tls_t *t)
{
    xSemaphoreGive(t->wlock);
}

ssize_t net_tls_write(net_tls_t *t, const void *buf, size_t len)
{
    if (len == 0)
        return 0;
    xSemaphoreTake(t->lock, portMAX_DELAY);
    // A record sealed by an earlier try goes first (mbedTLS sends it and
    // reports its length; the bytes given now are not looked at).
    size_t want = t->sealed != 0 ? t->sealed : len;
    int ret = mbedtls_ssl_write(&t->ssl, buf, want);
    ssize_t n;
    if (ret >= 0) {
        t->sealed = 0;
        // A retry with fewer bytes than the sealed record must not report
        // more than it was given.
        n = (size_t)ret > len ? (ssize_t)len : ret;
    } else if (ret == MBEDTLS_ERR_SSL_WANT_WRITE || ret == MBEDTLS_ERR_SSL_WANT_READ) {
        if (t->sealed == 0) {
            int max = mbedtls_ssl_get_max_out_record_payload(&t->ssl);
            t->sealed = max > 0 && (size_t)max < len ? (size_t)max : len;
        }
        n = -EAGAIN;
    } else if (t->io_err != 0)
        n = -t->io_err;
    else if (ret == MBEDTLS_ERR_SSL_ALLOC_FAILED)
        n = -ENOMEM;
    else
        n = -EIO;
    xSemaphoreGive(t->lock);
    return n;
}

size_t net_tls_pending(net_tls_t *t)
{
    xSemaphoreTake(t->lock, portMAX_DELAY);
    size_t n = mbedtls_ssl_get_bytes_avail(&t->ssl);
    xSemaphoreGive(t->lock);
    return n;
}

void net_tls_close_notify(net_tls_t *t)
{
    xSemaphoreTake(t->lock, portMAX_DELAY);
    mbedtls_ssl_close_notify(&t->ssl);   // WANT_WRITE: given up, no waiting
    xSemaphoreGive(t->lock);
}

void net_tls_free(net_tls_t *t)
{
    if (t == NULL)
        return;
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->ca);
    if (t->lock != NULL)
        vSemaphoreDelete(t->lock);
    if (t->wlock != NULL)
        vSemaphoreDelete(t->wlock);
    free(t);
    _lock_acquire(&count_lock);
    count--;
    _lock_release(&count_lock);
}

// Days from 1970-01-01 to y-m-d (proleptic Gregorian; H. Hinnant's
// days_from_civil).
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void net_tls_info(net_tls_t *t, net_tls_info_t *info)
{
    memset(info, 0, sizeof *info);
    xSemaphoreTake(t->lock, portMAX_DELAY);
    snprintf(info->version, sizeof info->version, "%s", mbedtls_ssl_get_version(&t->ssl));
    const char *cipher = mbedtls_ssl_get_ciphersuite(&t->ssl);
    snprintf(info->cipher, sizeof info->cipher, "%s", cipher != NULL ? cipher : "");
    const mbedtls_x509_crt *peer = mbedtls_ssl_get_peer_cert(&t->ssl);
    if (peer != NULL) {
        if (mbedtls_x509_dn_gets(info->subject, sizeof info->subject, &peer->subject) < 0)
            info->subject[0] = '\0';
        if (mbedtls_x509_dn_gets(info->issuer, sizeof info->issuer, &peer->issuer) < 0)
            info->issuer[0] = '\0';
        const mbedtls_x509_time *to = &peer->valid_to;
        info->not_after = days_from_civil(to->year, to->mon, to->day) * 86400
                          + to->hour * 3600 + to->min * 60 + to->sec;
        size_t n = 0;
        psa_status_t st = psa_hash_compute(PSA_ALG_SHA_256, peer->raw.p, peer->raw.len,
                                           info->fingerprint, sizeof info->fingerprint, &n);
        if (st == PSA_ERROR_BAD_STATE && psa_crypto_init() == PSA_SUCCESS)
            st = psa_hash_compute(PSA_ALG_SHA_256, peer->raw.p, peer->raw.len,
                                  info->fingerprint, sizeof info->fingerprint, &n);
        if (st != PSA_SUCCESS || n != sizeof info->fingerprint) {
            memset(info->fingerprint, 0, sizeof info->fingerprint);
            ESP_LOGW(TAG, "certificate fingerprint failed (%d)", (int)st);
        }
    }
    info->verified = t->verify;
    xSemaphoreGive(t->lock);
}
