// The SSH binary packet layer: see ssh_packet.h.
#include "ssh_packet.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "monocypher.h"

#define PACKET_MAX    35000   // largest packet_length we accept (RFC 4253 6.1)
#define VERSION_LINE  255     // longest line before the version, CR LF included
#define VERSION_JUNK  32      // most lines before it
#define BLOCK         8

static int grow(uint8_t **buf, size_t *cap, size_t need)
{
    if (need <= *cap)
        return 0;
    size_t n = *cap ? *cap : 1024;
    while (n < need)
        n *= 2;
    uint8_t *q = realloc(*buf, n);
    if (!q)
        return -1;
    *buf = q;
    *cap = n;
    return 0;
}

static int fail(ssh_packet_t *p, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int fail(ssh_packet_t *p, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->error, sizeof p->error, fmt, ap);
    va_end(ap);
    return -1;
}

void pkt_init(ssh_packet_t *p, const char *peer)
{
    memset(p, 0, sizeof *p);
    p->peer = peer;
}

void pkt_free(ssh_packet_t *p)
{
    cipher_wipe(&p->c_in);
    cipher_wipe(&p->c_out);
    cipher_wipe(&p->next_in);
    cipher_wipe(&p->next_out);
    free(p->in);
    free(p->out);
    p->in = p->out = NULL;
    p->in_len = p->out_len = p->in_cap = p->out_cap = p->in_pos = 0;
}

// Drops what was consumed.
static void compact(ssh_packet_t *p)
{
    if (p->in_pos == 0)
        return;
    memmove(p->in, p->in + p->in_pos, p->in_len - p->in_pos);
    p->in_len -= p->in_pos;
    p->in_pos = 0;
}

int pkt_feed(ssh_packet_t *p, const uint8_t *b, size_t n)
{
    compact(p);
    if (grow(&p->in, &p->in_cap, p->in_len + n) != 0)
        return fail(p, "out of memory");
    memcpy(p->in + p->in_len, b, n);
    p->in_len += n;
    return 0;
}

static void sanitize(char *out, size_t cap, const uint8_t *b, size_t n)
{
    size_t i;
    for (i = 0; i < n && i + 1 < cap; i++) {
        uint8_t c = b[i];
        out[i] = (c < 0x20 && c != '\r' && c != '\n' && c != '\t') || c == 0x7f ? '?' : (char)c;
    }
    if (cap)
        out[i] = '\0';
}

int pkt_version(ssh_packet_t *p, bool allow_junk)
{
    for (;;) {
        const uint8_t *b = p->in + p->in_pos;
        size_t avail = p->in_len - p->in_pos;
        const uint8_t *nl = avail ? memchr(b, '\n', avail < VERSION_LINE ? avail : VERSION_LINE) : NULL;
        if (!nl)
            return avail >= VERSION_LINE ? fail(p, "not an SSH %s (line too long)", p->peer) : 0;
        size_t n = (size_t)(nl - b);
        p->in_pos += n + 1;
        if (n > 0 && b[n - 1] == '\r')
            n--;
        if (n >= 4 && memcmp(b, "SSH-", 4) == 0) {
            if ((n >= 8 && memcmp(b, "SSH-2.0-", 8) == 0) || (n >= 9 && memcmp(b, "SSH-1.99-", 9) == 0)) {
                if (memchr(b, '\0', n))
                    return fail(p, "bad version line from %s", p->peer);
                memcpy(p->version, b, n);   // n < VERSION_LINE < sizeof version
                p->version[n] = '\0';
                compact(p);
                return 1;
            }
            char v[64];
            sanitize(v, sizeof v, b, n);
            return fail(p, "not an SSH-2 %s: %s", p->peer, v);
        }
        if (!allow_junk || ++p->junk_lines > VERSION_JUNK)
            return fail(p, "not an SSH %s", p->peer);
    }
}

static uint32_t be32(const uint8_t *b)
{
    return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

int pkt_next(ssh_packet_t *p, const uint8_t **pay, size_t *n, uint32_t *seq)
{
    uint8_t *b = p->in + p->in_pos;
    size_t avail = p->in_len - p->in_pos;
    if (avail < 4)
        return 0;
    uint32_t len = p->enc_in ? cipher_len(&p->c_in, p->seq_in, b) : be32(b);
    if (len < 5 || len > PACKET_MAX || (p->enc_in ? len : len + 4) % BLOCK != 0)
        return fail(p, "bad packet from %s (length %u)", p->peer, (unsigned)len);
    size_t need = 4 + (size_t)len + (p->enc_in ? CIPHER_TAG_LEN : 0);
    if (avail < need)
        return 0;
    if (p->enc_in && cipher_open(&p->c_in, p->seq_in, b, len, b + 4 + len) != 0)
        return fail(p, "bad packet from %s (MAC)", p->peer);
    uint8_t padlen = b[4];
    if (padlen < 4 || (size_t)padlen + 2 > len)
        return fail(p, "bad packet from %s (padding)", p->peer);
    p->in_pos += need;
    *seq = p->seq_in++;
    *pay = b + 5;
    *n = len - 1 - padlen;
    return 1;
}

int pkt_send(ssh_packet_t *p, const uint8_t *pay, size_t n)
{
    // Padding: at least 4 bytes, the packet a multiple of the block; the
    // length field counts with a plain packet, not with chacha20-poly1305.
    size_t base = (p->enc_out ? 1 : 5) + n;
    size_t pad = BLOCK - base % BLOCK;
    if (pad < 4)
        pad += BLOCK;
    size_t len = 1 + n + pad;
    size_t total = 4 + len + (p->enc_out ? CIPHER_TAG_LEN : 0);
    if (grow(&p->out, &p->out_cap, p->out_len + total) != 0)
        return fail(p, "out of memory");
    uint8_t *b = p->out + p->out_len;
    b[0] = (uint8_t)(len >> 24);
    b[1] = (uint8_t)(len >> 16);
    b[2] = (uint8_t)(len >> 8);
    b[3] = (uint8_t)len;
    b[4] = (uint8_t)pad;
    memcpy(b + 5, pay, n);
    if (getentropy(b + 5 + n, pad) != 0)
        return fail(p, "getentropy failed");
    if (p->enc_out)
        cipher_seal(&p->c_out, p->seq_out, b, len, b + 4 + len);
    p->out_len += total;
    p->seq_out++;
    return 0;
}

size_t pkt_output(const ssh_packet_t *p, const uint8_t **b)
{
    *b = p->out;
    return p->out_len;
}

void pkt_output_done(ssh_packet_t *p, size_t n)
{
    if (n > p->out_len)
        n = p->out_len;
    memmove(p->out, p->out + n, p->out_len - n);
    p->out_len -= n;
}

void pkt_set_keys(ssh_packet_t *p, const uint8_t out_key[CIPHER_KEY_LEN], const uint8_t in_key[CIPHER_KEY_LEN])
{
    cipher_init(&p->next_out, out_key);
    cipher_init(&p->next_in, in_key);
}

void pkt_newkeys_out(ssh_packet_t *p)
{
    p->c_out = p->next_out;
    cipher_wipe(&p->next_out);
    p->enc_out = true;
    if (p->strict)
        p->seq_out = 0;
}

void pkt_newkeys_in(ssh_packet_t *p)
{
    p->c_in = p->next_in;
    cipher_wipe(&p->next_in);
    p->enc_in = true;
    if (p->strict)
        p->seq_in = 0;
}
