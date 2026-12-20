// OpenSSH private key file format (PROTOCOL.key), Ed25519 and unencrypted.
#include "hostkey_file.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "b64.h"
#include "kex.h"
#include "monocypher.h"
#include "wire.h"

#define BEGIN "-----BEGIN OPENSSH PRIVATE KEY-----\n"
#define END   "-----END OPENSSH PRIVATE KEY-----\n"
#define MAGIC "openssh-key-v1"   // followed by a NUL byte
#define COLS  70
#define BIN_MAX 400

int hk_format_public(const uint8_t pk[32], const char *comment, char *out, size_t cap)
{
    uint8_t blob[64];
    int n = hostkey_blob(pk, blob, sizeof blob);
    char b64[B64_LEN(sizeof blob) + 1];
    b64_encode(blob, (size_t)n, b64);
    int len = snprintf(out, cap, "ssh-ed25519 %s%s%s\n", b64, comment[0] ? " " : "", comment);
    return len < 0 || (size_t)len >= cap ? -1 : len;
}

int hk_format_private(const uint8_t sk[64], const uint8_t pk[32], const char *comment, char *out, size_t cap)
{
    uint8_t pub[64], priv[256], bin[BIN_MAX];
    int pub_n = hostkey_blob(pk, pub, sizeof pub);
    uint32_t check;
    if (strlen(comment) > 80 || getentropy(&check, sizeof check) != 0)
        return -1;

    wire_writer_t p;
    wire_writer_init(&p, priv, sizeof priv);
    put_u32(&p, check);
    put_u32(&p, check);
    put_cstring(&p, "ssh-ed25519");
    put_string(&p, pk, 32);
    put_string(&p, sk, 64);
    put_cstring(&p, comment);
    for (uint8_t pad = 1; p.len % 8; pad++)
        put_u8(&p, pad);

    wire_writer_t w;
    wire_writer_init(&w, bin, sizeof bin);
    put_bytes(&w, MAGIC, sizeof MAGIC);   // with its NUL
    put_cstring(&w, "none");
    put_cstring(&w, "none");
    put_cstring(&w, "");
    put_u32(&w, 1);
    put_string(&w, pub, (size_t)pub_n);
    put_string(&w, priv, p.len);
    crypto_wipe(priv, sizeof priv);
    if (w.error || p.error)
        return -1;

    char b64[B64_LEN(BIN_MAX) + 1];
    size_t b64_n = b64_encode(bin, w.len, b64);
    crypto_wipe(bin, sizeof bin);
    size_t lines = (b64_n + COLS - 1) / COLS;
    if (sizeof BEGIN - 1 + b64_n + lines + sizeof END > cap)
        return -1;
    size_t pos = 0;
    memcpy(out, BEGIN, sizeof BEGIN - 1);
    pos += sizeof BEGIN - 1;
    for (size_t i = 0; i < b64_n; i += COLS) {
        size_t n = b64_n - i < COLS ? b64_n - i : COLS;
        memcpy(out + pos, b64 + i, n);
        out[pos + n] = '\n';
        pos += n + 1;
    }
    memcpy(out + pos, END, sizeof END);   // with its NUL
    return (int)(pos + sizeof END - 1);
}

int hk_parse_private(const char *text, size_t len, uint8_t sk[64], uint8_t pk[32])
{
    const char *b = text, *end = text + len;
    while (b < end && (*b == ' ' || *b == '\n' || *b == '\r'))
        b++;
    if ((size_t)(end - b) < sizeof BEGIN - 1 || memcmp(b, BEGIN, sizeof BEGIN - 1) != 0)
        return -1;
    b += sizeof BEGIN - 1;
    // Collect the base64 lines up to the END line.
    char b64[B64_LEN(BIN_MAX) + 4];
    size_t n = 0;
    bool done = false;
    while (b < end && !done) {
        if ((size_t)(end - b) >= sizeof END - 2 && memcmp(b, "-----END OPENSSH PRIVATE KEY-----", sizeof END - 2) == 0) {
            done = true;
            break;
        }
        if (*b != '\n' && *b != '\r') {
            if (n >= sizeof b64)
                return -1;
            b64[n++] = *b;
        }
        b++;
    }
    if (!done)
        return -1;
    uint8_t bin[BIN_MAX + 8];
    long bn = b64_decode(b64, n, bin, sizeof bin);
    if (bn < 0)
        return -1;

    wire_reader_t r;
    wire_reader_init(&r, bin, (size_t)bn);
    if (r.len < sizeof MAGIC || memcmp(bin, MAGIC, sizeof MAGIC) != 0)
        return -1;
    r.pos = sizeof MAGIC;
    const uint8_t *s;
    size_t sn;
    get_string(&r, &s, &sn);   // cipher
    if (r.error || sn != 4 || memcmp(s, "none", 4) != 0)
        return -1;
    get_string(&r, &s, &sn);   // kdf
    if (r.error || sn != 4 || memcmp(s, "none", 4) != 0)
        return -1;
    get_string(&r, &s, &sn);   // kdf options
    if (get_u32(&r) != 1)
        return -1;
    get_string(&r, &s, &sn);   // public key blob
    if (r.error)
        return -1;
    get_string(&r, &s, &sn);   // the private section
    if (r.error || sn % 8 != 0)
        return -1;
    wire_reader_t q;
    wire_reader_init(&q, s, sn);
    uint32_t c1 = get_u32(&q), c2 = get_u32(&q);
    if (q.error || c1 != c2)
        return -1;
    const uint8_t *type, *pub, *sec;
    size_t type_n, pub_n, sec_n;
    get_string(&q, &type, &type_n);
    get_string(&q, &pub, &pub_n);
    get_string(&q, &sec, &sec_n);
    if (q.error || type_n != 11 || memcmp(type, "ssh-ed25519", 11) != 0 || pub_n != 32 || sec_n != 64)
        return -1;
    if (memcmp(sec + 32, pub, 32) != 0)
        return -1;
    memcpy(pk, pub, 32);
    memcpy(sk, sec, 64);
    crypto_wipe(bin, sizeof bin);
    return 0;
}
