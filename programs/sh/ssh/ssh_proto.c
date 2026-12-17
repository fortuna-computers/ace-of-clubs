// SSH transport (RFC 4253) for the client engine: version exchange, the
// binary packet layer, the one key exchange (RFC 8731, strict KEX), events
// and the public calls. Login and the channel are in ssh_conn.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "b64.h"
#include "fingerprint.h"
#include "monocypher.h"
#include "ssh_int.h"

#define PACKET_MAX     35000   // largest packet_length we accept (RFC 4253 6.1)
#define VERSION_LINE   255     // longest line before the version, CR LF included
#define VERSION_JUNK   32      // most lines before it
#define BLOCK          8

static const char kex_algs[] =
    "curve25519-sha256,curve25519-sha256@libssh.org,kex-strict-c-v00@openssh.com";
static const char hostkey_algs[] = "ssh-ed25519";
static const char cipher_algs[] = "chacha20-poly1305@openssh.com";
// Required non-empty, ignored with an AEAD cipher (as OpenSSH does).
static const char mac_algs[] = "hmac-sha2-256";
static const char comp_algs[] = "none";

struct ev_item {
    ev_item_t *next;
    ssh_event_t ev;
    size_t used, cap;
    uint8_t data[];
};

// ---- buffers, failure ----

static int grow(uint8_t **buf, size_t *cap, size_t need)
{
    if (need <= *cap)
        return 0;
    size_t n = *cap ? *cap : 1024;
    while (n < need)
        n *= 2;
    uint8_t *p = realloc(*buf, n);
    if (!p)
        return -1;
    *buf = p;
    *cap = n;
    return 0;
}

int ssh_fail(ssh_t *s, uint32_t code, const char *fmt, ...)
{
    if (s->st == ST_DEAD)
        return -1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->error, sizeof s->error, fmt, ap);
    va_end(ap);
    bool tell = s->enc_out && s->st != ST_CLOSED;
    s->st = ST_DEAD;   // first, so a failure while telling does not recurse
    if (tell)
        send_disconnect(s, code, s->error);
    return -1;
}

void ssh_sanitize(char *out, size_t cap, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n && i + 1 < cap; i++) {
        uint8_t c = p[i];
        out[i] = (c < 0x20 && c != '\r' && c != '\n' && c != '\t') || c == 0x7f ? '?' : (char)c;
    }
    if (cap)
        out[i] = '\0';
}

// ---- events ----

ev_item_t *ev_new(ssh_t *s, ssh_event_type_t type, size_t cap)
{
    ev_item_t *it = calloc(1, sizeof *it + cap);
    if (!it) {
        ssh_fail(s, DISC_BY_APPLICATION, "out of memory");
        return NULL;
    }
    it->ev.type = type;
    it->cap = cap;
    if (s->ev_tail)
        s->ev_tail->next = it;
    else
        s->ev_head = it;
    s->ev_tail = it;
    return it;
}

ssh_event_t *ev_of(ev_item_t *it)
{
    return &it->ev;
}

const char *ev_text(ev_item_t *it, const uint8_t *p, size_t n)
{
    char *dst = (char *)it->data + it->used;
    size_t room = it->cap - it->used;
    ssh_sanitize(dst, room, p, n);
    it->used += strlen(dst) + 1;
    return dst;
}

const uint8_t *ev_bytes(ev_item_t *it, const uint8_t *p, size_t n)
{
    uint8_t *dst = it->data + it->used;
    memcpy(dst, p, n);
    it->used += n;
    return dst;
}

bool ssh_next_event(ssh_t *s, ssh_event_t *ev)
{
    free(s->ev_given);
    s->ev_given = s->ev_head;
    if (!s->ev_given)
        return false;
    s->ev_head = s->ev_given->next;
    if (!s->ev_head)
        s->ev_tail = NULL;
    *ev = s->ev_given->ev;
    return true;
}

// ---- packets out ----

static int send_packet(ssh_t *s, const uint8_t *pay, size_t n)
{
    // Padding: at least 4 bytes, the packet a multiple of the block; the
    // length field counts with a plain packet, not with chacha20-poly1305.
    size_t base = (s->enc_out ? 1 : 5) + n;
    size_t pad = BLOCK - base % BLOCK;
    if (pad < 4)
        pad += BLOCK;
    size_t len = 1 + n + pad;
    size_t total = 4 + len + (s->enc_out ? CIPHER_TAG_LEN : 0);
    if (grow(&s->out, &s->out_cap, s->out_len + total) != 0)
        return ssh_fail(s, DISC_BY_APPLICATION, "out of memory");
    uint8_t *b = s->out + s->out_len;
    b[0] = (uint8_t)(len >> 24);
    b[1] = (uint8_t)(len >> 16);
    b[2] = (uint8_t)(len >> 8);
    b[3] = (uint8_t)len;
    b[4] = (uint8_t)pad;
    memcpy(b + 5, pay, n);
    if (getentropy(b + 5 + n, pad) != 0)
        return ssh_fail(s, DISC_BY_APPLICATION, "getentropy failed");
    if (s->enc_out)
        cipher_seal(&s->c_out, s->seq_out, b, len, b + 4 + len);
    s->out_len += total;
    s->seq_out++;
    return 0;
}

wire_writer_t pay_begin(ssh_t *s, uint8_t msg)
{
    wire_writer_t w;
    wire_writer_init(&w, s->pay, PAY_MAX);
    put_u8(&w, msg);
    return w;
}

int pay_send(ssh_t *s, wire_writer_t *w)
{
    if (w->error)
        return ssh_fail(s, DISC_BY_APPLICATION, "message %u too long to send", s->pay[0]);
    return send_packet(s, w->buf, w->len);
}

int send_disconnect(ssh_t *s, uint32_t code, const char *text)
{
    wire_writer_t w = pay_begin(s, MSG_DISCONNECT);
    put_u32(&w, code);
    put_cstring(&w, text);
    put_cstring(&w, "");
    return pay_send(s, &w);
}

// ---- key exchange ----

static int send_kexinit(ssh_t *s)
{
    uint8_t cookie[16];
    if (getentropy(cookie, sizeof cookie) != 0)
        return -1;
    wire_writer_t w = pay_begin(s, MSG_KEXINIT);
    put_bytes(&w, cookie, sizeof cookie);
    put_cstring(&w, kex_algs);
    put_cstring(&w, hostkey_algs);
    put_cstring(&w, cipher_algs);
    put_cstring(&w, cipher_algs);
    put_cstring(&w, mac_algs);
    put_cstring(&w, mac_algs);
    put_cstring(&w, comp_algs);
    put_cstring(&w, comp_algs);
    put_cstring(&w, "");
    put_cstring(&w, "");
    put_bool(&w, false);
    put_u32(&w, 0);
    s->i_c = malloc(w.len);
    if (!s->i_c)
        return -1;
    memcpy(s->i_c, w.buf, w.len);
    s->i_c_len = w.len;
    return pay_send(s, &w);
}

// One name-list of the server's KEXINIT against ours; what names the
// failure ("kex algorithm", "cipher", ...).
static int choose(ssh_t *s, wire_reader_t *r, const char *ours, const char *what, bool check)
{
    const uint8_t *list;
    size_t n;
    get_string(r, &list, &n);
    if (r->error || !check)
        return 0;
    char chosen[64];
    if (namelist_first_common(ours, strlen(ours), (const char *)list, n, chosen, sizeof chosen))
        return 0;
    char offer[160];
    ssh_sanitize(offer, sizeof offer, list, n);
    return ssh_fail(s, DISC_KEY_EXCHANGE_FAILED, "no common %s: server offers %s", what, offer);
}

static int got_kexinit(ssh_t *s, const uint8_t *pay, size_t n, wire_reader_t *r)
{
    r->pos += 16;   // cookie
    if (r->pos > r->len)
        r->error = true;
    const uint8_t *kex;
    size_t kex_n;
    size_t kex_pos = r->pos;
    get_string(r, &kex, &kex_n);
    r->pos = kex_pos;
    if (choose(s, r, kex_algs, "kex algorithm", true) || choose(s, r, hostkey_algs, "host key algorithm", true) ||
        choose(s, r, cipher_algs, "cipher", true) || choose(s, r, cipher_algs, "cipher", true) ||
        choose(s, r, mac_algs, "MAC", false) || choose(s, r, mac_algs, "MAC", false) ||
        choose(s, r, comp_algs, "compression", true) || choose(s, r, comp_algs, "compression", true))
        return -1;
    if (r->error)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad KEXINIT from server");
    // Strict KEX (CVE-2023-48795): KEXINIT must have been its first packet.
    s->strict = namelist_has((const char *)kex, kex_n, "kex-strict-s-v00@openssh.com");
    if (s->strict && s->early_packet)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "strict key exchange: KEXINIT was not the server's first packet");
    s->i_s = malloc(n);
    if (!s->i_s)
        return ssh_fail(s, DISC_BY_APPLICATION, "out of memory");
    memcpy(s->i_s, pay, n);
    s->i_s_len = n;
    s->got_kexinit = true;
    wire_writer_t w = pay_begin(s, MSG_KEX_ECDH_INIT);
    put_string(&w, s->q_c, KEX_KEY_LEN);
    return pay_send(s, &w);
}

static int got_ecdh_reply(ssh_t *s, wire_reader_t *r)
{
    const uint8_t *k_s, *q_s, *sig;
    size_t k_s_n, q_s_n, sig_n;
    get_string(r, &k_s, &k_s_n);
    get_string(r, &q_s, &q_s_n);
    get_string(r, &sig, &sig_n);
    if (r->error || q_s_n != KEX_KEY_LEN)
        return ssh_fail(s, DISC_KEY_EXCHANGE_FAILED, "bad KEX_ECDH_REPLY from server");
    uint8_t k[KEX_KEY_LEN], h[SHA256_LEN];
    if (kex_shared(s->priv, q_s, k) != 0)
        return ssh_fail(s, DISC_KEY_EXCHANGE_FAILED, "bad key exchange value from server");
    crypto_wipe(s->priv, sizeof s->priv);
    kex_hash((kex_bytes_t){(const uint8_t *)SSH_VERSION, strlen(SSH_VERSION)},
             (kex_bytes_t){(const uint8_t *)s->v_s, strlen(s->v_s)}, (kex_bytes_t){s->i_c, s->i_c_len},
             (kex_bytes_t){s->i_s, s->i_s_len}, (kex_bytes_t){k_s, k_s_n}, s->q_c, q_s, k, h);
    if (hostkey_verify((kex_bytes_t){k_s, k_s_n}, (kex_bytes_t){sig, sig_n}, h) != 0) {
        crypto_wipe(k, sizeof k);
        return ssh_fail(s, DISC_KEY_EXCHANGE_FAILED, "host key signature is wrong");
    }
    memcpy(s->session_id, h, SHA256_LEN);
    uint8_t key[CIPHER_KEY_LEN];
    kex_derive(k, h, s->session_id, 'C', key);
    cipher_init(&s->next_out, key);
    kex_derive(k, h, s->session_id, 'D', key);
    cipher_init(&s->next_in, key);
    crypto_wipe(key, sizeof key);
    crypto_wipe(k, sizeof k);

    ev_item_t *it = ev_new(s, SSH_EV_HOSTKEY, k_s_n + sizeof hostkey_algs + FINGERPRINT_LEN);
    if (!it)
        return -1;
    ssh_event_t *ev = ev_of(it);
    ev->key = ev_bytes(it, k_s, k_s_n);
    ev->key_len = k_s_n;
    ev->key_type = ev_text(it, (const uint8_t *)hostkey_algs, strlen(hostkey_algs));
    char fp[FINGERPRINT_LEN];
    fingerprint(k_s, k_s_n, fp);
    ev->fingerprint = ev_text(it, (const uint8_t *)fp, strlen(fp));
    s->st = ST_HOSTKEY;
    return 0;
}

static int got_newkeys(ssh_t *s)
{
    s->c_in = s->next_in;
    cipher_wipe(&s->next_in);
    s->enc_in = true;
    if (s->strict)
        s->seq_in = 0;
    s->kex_done = true;
    free(s->i_c);
    free(s->i_s);
    s->i_c = s->i_s = NULL;
    return conn_start(s);
}

// A message during the first key exchange (before the server's NEWKEYS).
static int kex_packet(ssh_t *s, uint8_t msg, const uint8_t *pay, size_t n, wire_reader_t *r)
{
    if (msg == MSG_KEXINIT && !s->got_kexinit)
        return got_kexinit(s, pay, n, r);
    if (msg == MSG_KEX_ECDH_REPLY && s->st == ST_KEX && s->got_kexinit)
        return got_ecdh_reply(s, r);
    if (msg == MSG_NEWKEYS && s->st == ST_NEWKEYS)
        return got_newkeys(s);
    if (s->strict)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "strict key exchange: unexpected message %u", msg);
    if (!s->got_kexinit)
        s->early_packet = true;
    if (msg == MSG_IGNORE || msg == MSG_DEBUG || msg == MSG_UNIMPLEMENTED)
        return 0;
    return ssh_fail(s, DISC_PROTOCOL_ERROR, "unexpected message %u during key exchange", msg);
}

// ---- packets in ----

static int got_disconnect(ssh_t *s, wire_reader_t *r)
{
    get_u32(r);
    const uint8_t *text;
    size_t n;
    get_string(r, &text, &n);
    if (n == 0) {
        text = (const uint8_t *)"disconnected by the server";
        n = strlen((const char *)text);
    }
    ev_item_t *it = ev_new(s, SSH_EV_CLOSED, n + 1);
    if (!it)
        return -1;
    ev_of(it)->text = ev_text(it, text, n);
    s->st = ST_CLOSED;
    return 0;
}

static int dispatch(ssh_t *s, const uint8_t *pay, size_t n, uint32_t seq)
{
    uint8_t msg = pay[0];
    wire_reader_t r;
    wire_reader_init(&r, pay + 1, n - 1);
    if (msg == MSG_DISCONNECT)
        return got_disconnect(s, &r);
    if (!s->kex_done)
        return kex_packet(s, msg, pay, n, &r);
    if (msg == MSG_IGNORE || msg == MSG_DEBUG || msg == MSG_UNIMPLEMENTED)
        return 0;
    if (msg == MSG_KEXINIT)
        return ssh_fail(s, DISC_KEY_EXCHANGE_FAILED, "server asked to rekey: not supported");
    int rc = conn_packet(s, msg, &r);
    if (rc != 1)
        return rc;
    wire_writer_t w = pay_begin(s, MSG_UNIMPLEMENTED);
    put_u32(&w, seq);
    return pay_send(s, &w);
}

static uint32_t be32(const uint8_t *b)
{
    return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

// One packet from s->in at *pos: 0 handled, 1 not all here yet, -1 failed.
static int read_packet(ssh_t *s, size_t *pos)
{
    uint8_t *b = s->in + *pos;
    size_t avail = s->in_len - *pos;
    if (avail < 4)
        return 1;
    uint32_t len = s->enc_in ? cipher_len(&s->c_in, s->seq_in, b) : be32(b);
    if (len < 5 || len > PACKET_MAX || (s->enc_in ? len : len + 4) % BLOCK != 0)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad packet from server (length %u)", (unsigned)len);
    size_t need = 4 + (size_t)len + (s->enc_in ? CIPHER_TAG_LEN : 0);
    if (avail < need)
        return 1;
    if (s->enc_in && cipher_open(&s->c_in, s->seq_in, b, len, b + 4 + len) != 0)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad packet from server (MAC)");
    uint8_t pad = b[4];
    if (pad < 4 || (size_t)pad + 2 > len)
        return ssh_fail(s, DISC_PROTOCOL_ERROR, "bad packet from server (padding)");
    *pos += need;
    uint32_t seq = s->seq_in++;
    return dispatch(s, b + 5, len - 1 - pad, seq);
}

// One line before or of the server's version: 0 read, 1 not all here, -1 failed.
static int read_version(ssh_t *s, size_t *pos)
{
    const uint8_t *b = s->in + *pos;
    size_t avail = s->in_len - *pos;
    const uint8_t *nl = memchr(b, '\n', avail < VERSION_LINE ? avail : VERSION_LINE);
    if (!nl)
        return avail >= VERSION_LINE ? ssh_fail(s, 0, "not an SSH server (line too long)") : 1;
    size_t n = (size_t)(nl - b);
    *pos += n + 1;
    if (n > 0 && b[n - 1] == '\r')
        n--;
    if (n >= 4 && memcmp(b, "SSH-", 4) == 0) {
        if ((n >= 8 && memcmp(b, "SSH-2.0-", 8) == 0) || (n >= 9 && memcmp(b, "SSH-1.99-", 9) == 0)) {
            if (memchr(b, '\0', n))
                return ssh_fail(s, 0, "bad version line from server");
            memcpy(s->v_s, b, n);   // n < VERSION_LINE <= sizeof v_s
            s->v_s[n] = '\0';
            s->st = ST_KEX;
            return 0;
        }
        char v[64];
        ssh_sanitize(v, sizeof v, b, n);
        return ssh_fail(s, 0, "not an SSH-2 server: %s", v);
    }
    if (++s->junk_lines > VERSION_JUNK)
        return ssh_fail(s, 0, "not an SSH server");
    return 0;
}

// Handles what s->in holds, until it runs out, the engine waits for the
// program (host key), or the connection ends.
static int process(ssh_t *s)
{
    size_t pos = 0;
    int rc = 0;
    while (rc == 0 && s->st != ST_HOSTKEY && s->st != ST_CLOSED && s->st != ST_DEAD)
        rc = s->st == ST_VERSION ? read_version(s, &pos) : read_packet(s, &pos);
    memmove(s->in, s->in + pos, s->in_len - pos);
    s->in_len -= pos;
    return rc < 0 || s->st == ST_DEAD ? -1 : 0;
}

// ---- the public calls ----

static char *copy(const char *str, bool *ok)
{
    if (!str)
        return NULL;
    char *p = strdup(str);
    if (!p)
        *ok = false;
    return p;
}

ssh_t *ssh_new(const ssh_opts_t *o)
{
    ssh_t *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    bool ok = true;
    s->user = copy(o->user ? o->user : "", &ok);
    s->host = copy(o->host ? o->host : "", &ok);
    s->command = copy(o->command, &ok);
    s->term = copy(o->term ? o->term : "vt100", &ok);
    s->pty = o->pty;
    s->cols = o->cols;
    s->rows = o->rows;
    s->pay = malloc(PAY_MAX);
    static const char line[] = SSH_VERSION "\r\n";
    if (!ok || !s->pay || grow(&s->out, &s->out_cap, sizeof line) != 0 || kex_keypair(s->priv, s->q_c) != 0) {
        ssh_free(s);
        return NULL;
    }
    memcpy(s->out, line, sizeof line - 1);
    s->out_len = sizeof line - 1;
    if (send_kexinit(s) != 0) {
        ssh_free(s);
        return NULL;
    }
    return s;
}

void ssh_free(ssh_t *s)
{
    if (!s)
        return;
    crypto_wipe(s->priv, sizeof s->priv);
    cipher_wipe(&s->c_in);
    cipher_wipe(&s->c_out);
    cipher_wipe(&s->next_in);
    cipher_wipe(&s->next_out);
    if (s->pay)
        crypto_wipe(s->pay, PAY_MAX);
    free(s->pay);
    free(s->in);
    free(s->out);
    free(s->i_c);
    free(s->i_s);
    free(s->user);
    free(s->host);
    free(s->command);
    free(s->term);
    while (s->ev_head) {
        ev_item_t *next = s->ev_head->next;
        free(s->ev_head);
        s->ev_head = next;
    }
    free(s->ev_given);
    free(s);
}

int ssh_feed(ssh_t *s, const uint8_t *p, size_t n)
{
    if (s->st == ST_DEAD)
        return -1;
    if (s->st == ST_CLOSED)
        return 0;
    if (grow(&s->in, &s->in_cap, s->in_len + n) != 0)
        return ssh_fail(s, DISC_BY_APPLICATION, "out of memory");
    memcpy(s->in + s->in_len, p, n);
    s->in_len += n;
    return process(s);
}

size_t ssh_output(ssh_t *s, const uint8_t **p)
{
    *p = s->out;
    return s->out_len;
}

void ssh_output_done(ssh_t *s, size_t n)
{
    if (n > s->out_len)
        n = s->out_len;
    memmove(s->out, s->out + n, s->out_len - n);
    s->out_len -= n;
}

const char *ssh_error(const ssh_t *s)
{
    return s->error;
}

bool ssh_done(const ssh_t *s)
{
    return s->st == ST_CLOSED || s->st == ST_DEAD;
}

int ssh_hostkey_ok(ssh_t *s)
{
    if (s->st != ST_HOSTKEY)
        return s->st == ST_DEAD ? -1 : 0;
    wire_writer_t w = pay_begin(s, MSG_NEWKEYS);
    if (pay_send(s, &w) != 0)
        return -1;
    s->c_out = s->next_out;
    cipher_wipe(&s->next_out);
    s->enc_out = true;
    if (s->strict)
        s->seq_out = 0;
    s->st = ST_NEWKEYS;
    return process(s);   // what came in while the program decided
}

void ssh_disconnect(ssh_t *s, const char *why)
{
    if (ssh_done(s))
        return;
    if (s->enc_out)
        send_disconnect(s, DISC_BY_APPLICATION, why);
    if (s->st != ST_DEAD)
        s->st = ST_CLOSED;
}
