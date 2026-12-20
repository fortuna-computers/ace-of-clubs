// SSH transport (RFC 4253) for the server engine: version exchange, the
// binary packet layer, the one key exchange (RFC 8731, strict KEX), events
// and the public calls.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "monocypher.h"
#include "sshd_int.h"

static const char kex_algs[] = "curve25519-sha256,kex-strict-s-v00@openssh.com";
static const char hostkey_algs[] = "ssh-ed25519";
static const char cipher_algs[] = "chacha20-poly1305@openssh.com";
// Required non-empty, never chosen with an AEAD cipher (the client offers the same).
static const char mac_algs[] = "hmac-sha2-256";
static const char comp_algs[] = "none";

struct sd_ev {
    sd_ev_t *next;
    sshd_event_t ev;
    size_t used, cap;
    bool secret;
    char buf[];
};

// ---- failure, events ----

void sd_sanitize(char *out, size_t cap, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n && i + 1 < cap; i++) {
        uint8_t c = p[i];
        out[i] = (c < 0x20 && c != '\r' && c != '\n' && c != '\t') || c == 0x7f ? '?' : (char)c;
    }
    out[i] = '\0';
}

static int send_disconnect(sshd_t *s, uint32_t code, const char *text)
{
    wire_writer_t w = sd_pay_begin(s, MSG_DISCONNECT);
    put_u32(&w, code);
    put_cstring(&w, text);
    put_cstring(&w, "");
    return sd_pay_send(s, &w);
}

int sshd_fail(sshd_t *s, uint32_t code, const char *fmt, ...)
{
    if (s->st == SD_DEAD)
        return -1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->error, sizeof s->error, fmt, ap);
    va_end(ap);
    bool tell = s->st != SD_VERSION && s->st != SD_CLOSED;
    s->st = SD_DEAD;   // first, so a failure while telling does not recurse
    if (tell)
        send_disconnect(s, code, s->error);
    return -1;
}

sd_ev_t *sd_ev_new(sshd_t *s, sshd_event_type_t type, size_t cap)
{
    sd_ev_t *it = calloc(1, sizeof *it + cap);
    if (!it) {
        sshd_fail(s, DISC_BY_APPLICATION, "out of memory");
        return NULL;
    }
    it->cap = cap;
    it->ev.type = type;
    if (s->ev_tail)
        s->ev_tail->next = it;
    else
        s->ev_head = it;
    s->ev_tail = it;
    return it;
}

sshd_event_t *sd_ev_of(sd_ev_t *it)
{
    return &it->ev;
}

void sd_ev_secret(sd_ev_t *it)
{
    it->secret = true;
}

static void *ev_room(sd_ev_t *it, size_t n)
{
    if (it->used + n > it->cap)
        return NULL;   // the caller sized the event wrong
    void *p = it->buf + it->used;
    it->used += n;
    return p;
}

const char *sd_ev_text(sd_ev_t *it, const uint8_t *p, size_t n)
{
    char *out = ev_room(it, n + 1);
    if (!out)
        return "";
    sd_sanitize(out, n + 1, p, n);
    return out;
}

const uint8_t *sd_ev_bytes(sd_ev_t *it, const uint8_t *p, size_t n)
{
    uint8_t *out = ev_room(it, n + 1);
    if (!out)
        return (const uint8_t *)"";
    memcpy(out, p, n);
    out[n] = 0;
    return out;
}

static void ev_free(sd_ev_t *it)
{
    if (it && it->secret)
        crypto_wipe(it->buf, it->cap);
    free(it);
}

static int queue_closed(sshd_t *s, const uint8_t *text, size_t n)
{
    sd_ev_t *it = sd_ev_new(s, SSHD_EV_CLOSED, n + 1);
    if (!it)
        return -1;
    it->ev.text = sd_ev_text(it, text, n);
    return 0;
}

bool sshd_next_event(sshd_t *s, sshd_event_t *ev)
{
    ev_free(s->ev_given);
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

wire_writer_t sd_pay_begin(sshd_t *s, uint8_t msg)
{
    wire_writer_t w;
    wire_writer_init(&w, s->pay, PAY_MAX);
    put_u8(&w, msg);
    return w;
}

int sd_pay_send(sshd_t *s, wire_writer_t *w)
{
    if (w->error)
        return sshd_fail(s, DISC_BY_APPLICATION, "message %u too long to send", s->pay[0]);
    if (pkt_send(&s->pkt, w->buf, w->len) != 0)
        return sshd_fail(s, DISC_BY_APPLICATION, "%s", s->pkt.error);
    return 0;
}

// ---- key exchange ----

static int send_kexinit(sshd_t *s)
{
    uint8_t cookie[16];
    if (getentropy(cookie, sizeof cookie) != 0)
        return -1;
    wire_writer_t w = sd_pay_begin(s, MSG_KEXINIT);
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
    s->i_s = malloc(w.len);
    if (!s->i_s)
        return -1;
    memcpy(s->i_s, w.buf, w.len);
    s->i_s_len = w.len;
    return sd_pay_send(s, &w);
}

// One name-list of the client's KEXINIT against ours; what names the failure.
// guess_ok (may be NULL) is cleared when the client's first name is not the one chosen.
static int choose(sshd_t *s, wire_reader_t *r, const char *ours, const char *what, bool check, bool *guess_ok)
{
    const uint8_t *list;
    size_t n;
    get_string(r, &list, &n);
    if (r->error || !check)
        return 0;
    char chosen[64];
    if (!namelist_first_common((const char *)list, n, ours, strlen(ours), chosen, sizeof chosen)) {
        char offer[160];
        sd_sanitize(offer, sizeof offer, list, n);
        return sshd_fail(s, DISC_KEY_EXCHANGE_FAILED, "no common %s: client offers %s", what, offer);
    }
    // RFC 4253 7: the guess is right when the client's first name is the one we'd pick.
    size_t first = 0;
    while (first < n && list[first] != ',')
        first++;
    if (guess_ok && !(first == strlen(chosen) && memcmp(list, chosen, first) == 0))
        *guess_ok = false;
    return 0;
}

static int got_kexinit(sshd_t *s, const uint8_t *pay, size_t n, wire_reader_t *r)
{
    r->pos += 16;   // cookie
    if (r->pos > r->len)
        r->error = true;
    const uint8_t *kex;
    size_t kex_n;
    size_t kex_pos = r->pos;
    get_string(r, &kex, &kex_n);
    r->pos = kex_pos;
    bool guess_ok = true;
    if (choose(s, r, "curve25519-sha256", "kex algorithm", true, &guess_ok) ||
        choose(s, r, hostkey_algs, "host key algorithm", true, &guess_ok) ||
        choose(s, r, cipher_algs, "cipher", true, NULL) || choose(s, r, cipher_algs, "cipher", true, NULL) ||
        choose(s, r, mac_algs, "MAC", false, NULL) || choose(s, r, mac_algs, "MAC", false, NULL) ||
        choose(s, r, comp_algs, "compression", true, NULL) || choose(s, r, comp_algs, "compression", true, NULL))
        return -1;
    const uint8_t *lang;
    size_t lang_n;
    get_string(r, &lang, &lang_n);   // languages, both ways
    get_string(r, &lang, &lang_n);
    bool follows = get_bool(r);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad KEXINIT from client");
    // Strict KEX (CVE-2023-48795): KEXINIT must have been the client's first packet.
    s->pkt.strict = namelist_has((const char *)kex, kex_n, "kex-strict-c-v00@openssh.com");
    if (s->pkt.strict && s->early_packet)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "strict key exchange: KEXINIT was not the client's first packet");
    s->i_c = malloc(n);
    if (!s->i_c)
        return sshd_fail(s, DISC_BY_APPLICATION, "out of memory");
    memcpy(s->i_c, pay, n);
    s->i_c_len = n;
    s->got_kexinit = true;
    // A wrong first_kex_packet_follows guess: the packet after it is dropped.
    s->skip_guess = follows && !guess_ok;
    return 0;
}

static int got_ecdh_init(sshd_t *s, wire_reader_t *r)
{
    const uint8_t *q_c;
    size_t q_c_n;
    get_string(r, &q_c, &q_c_n);
    if (r->error || q_c_n != KEX_KEY_LEN)
        return sshd_fail(s, DISC_KEY_EXCHANGE_FAILED, "bad KEX_ECDH_INIT from client");
    uint8_t priv[KEX_KEY_LEN], q_s[KEX_KEY_LEN], k[KEX_KEY_LEN], h[SHA256_LEN];
    if (kex_keypair(priv, q_s) != 0)
        return sshd_fail(s, DISC_BY_APPLICATION, "no random numbers");
    int bad = kex_shared(priv, q_c, k);
    crypto_wipe(priv, sizeof priv);
    if (bad)
        return sshd_fail(s, DISC_KEY_EXCHANGE_FAILED, "bad key exchange value from client");

    uint8_t k_s[64], sig[96];
    int k_s_n = hostkey_blob(s->opts.pk, k_s, sizeof k_s);
    kex_hash((kex_bytes_t){(const uint8_t *)s->pkt.version, strlen(s->pkt.version)},
             (kex_bytes_t){(const uint8_t *)SSHD_VERSION, strlen(SSHD_VERSION)}, (kex_bytes_t){s->i_c, s->i_c_len},
             (kex_bytes_t){s->i_s, s->i_s_len}, (kex_bytes_t){k_s, (size_t)k_s_n}, q_c, q_s, k, h);
    int sig_n = hostkey_sign(s->opts.sk, h, sig, sizeof sig);
    memcpy(s->session_id, h, SHA256_LEN);

    wire_writer_t w = sd_pay_begin(s, MSG_KEX_ECDH_REPLY);
    put_string(&w, k_s, (size_t)k_s_n);
    put_string(&w, q_s, KEX_KEY_LEN);
    put_string(&w, sig, (size_t)sig_n);
    int rc = sd_pay_send(s, &w);

    // The server receives with the client-to-server key ('C') and sends with 'D'.
    uint8_t key_in[CIPHER_KEY_LEN], key_out[CIPHER_KEY_LEN];
    kex_derive(k, h, s->session_id, 'C', key_in);
    kex_derive(k, h, s->session_id, 'D', key_out);
    pkt_set_keys(&s->pkt, key_out, key_in);
    crypto_wipe(key_in, sizeof key_in);
    crypto_wipe(key_out, sizeof key_out);
    crypto_wipe(k, sizeof k);
    if (rc != 0)
        return -1;

    w = sd_pay_begin(s, MSG_NEWKEYS);
    if (sd_pay_send(s, &w) != 0)
        return -1;
    pkt_newkeys_out(&s->pkt);
    s->st = SD_NEWKEYS;
    return 0;
}

static int got_newkeys(sshd_t *s)
{
    pkt_newkeys_in(&s->pkt);
    free(s->i_c);
    free(s->i_s);
    s->i_c = s->i_s = NULL;
    s->st = SD_SERVICE;
    return 0;
}

// A message during the first key exchange (before the client's NEWKEYS).
static int kex_packet(sshd_t *s, uint8_t msg, const uint8_t *pay, size_t n, wire_reader_t *r)
{
    if (s->skip_guess) {
        s->skip_guess = false;
        return 0;
    }
    if (msg == MSG_KEXINIT && !s->got_kexinit)
        return got_kexinit(s, pay, n, r);
    if (msg == MSG_KEX_ECDH_INIT && s->st == SD_KEX && s->got_kexinit)
        return got_ecdh_init(s, r);
    if (msg == MSG_NEWKEYS && s->st == SD_NEWKEYS)
        return got_newkeys(s);
    if (s->pkt.strict)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "strict key exchange: unexpected message %u", msg);
    if (!s->got_kexinit)
        s->early_packet = true;
    if (msg == MSG_IGNORE || msg == MSG_DEBUG || msg == MSG_UNIMPLEMENTED)
        return 0;
    return sshd_fail(s, DISC_PROTOCOL_ERROR, "unexpected message %u during key exchange", msg);
}

// ---- packets in ----

static int got_service_request(sshd_t *s, wire_reader_t *r)
{
    const uint8_t *name;
    size_t n;
    get_string(r, &name, &n);
    if (r->error)
        return sshd_fail(s, DISC_PROTOCOL_ERROR, "bad SERVICE_REQUEST from client");
    if (s->st != SD_SERVICE || n != 12 || memcmp(name, "ssh-userauth", 12) != 0) {
        char what[64];
        sd_sanitize(what, sizeof what, name, n);
        return sshd_fail(s, DISC_SERVICE_NOT_AVAILABLE, "service not available: %s", what);
    }
    wire_writer_t w = sd_pay_begin(s, MSG_SERVICE_ACCEPT);
    put_string(&w, name, n);
    s->st = SD_AUTH;
    return sd_pay_send(s, &w);
}

static int got_disconnect(sshd_t *s, wire_reader_t *r)
{
    get_u32(r);
    const uint8_t *text;
    size_t n;
    get_string(r, &text, &n);
    if (n == 0) {
        text = (const uint8_t *)"disconnected by the client";
        n = strlen((const char *)text);
    }
    if (queue_closed(s, text, n) != 0)
        return -1;
    s->st = SD_CLOSED;
    return 0;
}

static int dispatch(sshd_t *s, const uint8_t *pay, size_t n, uint32_t seq)
{
    uint8_t msg = pay[0];
    wire_reader_t r;
    wire_reader_init(&r, pay + 1, n - 1);
    if (msg == MSG_DISCONNECT)
        return got_disconnect(s, &r);
    if (s->st == SD_KEX || s->st == SD_NEWKEYS)
        return kex_packet(s, msg, pay, n, &r);
    if (msg == MSG_IGNORE || msg == MSG_DEBUG || msg == MSG_UNIMPLEMENTED)
        return 0;
    if (msg == MSG_KEXINIT)
        return sshd_fail(s, DISC_KEY_EXCHANGE_FAILED, "client asked to rekey: not supported");
    if (msg == MSG_SERVICE_REQUEST)
        return got_service_request(s, &r);
    if (s->st == SD_AUTH || s->st == SD_CONNECTED) {
        int rc = sd_conn_packet(s, msg, &r);
        if (rc <= 0)
            return rc;
    }
    wire_writer_t w = sd_pay_begin(s, MSG_UNIMPLEMENTED);
    put_u32(&w, seq);
    return sd_pay_send(s, &w);
}

int sd_process(sshd_t *s)
{
    while (s->st != SD_CLOSED && s->st != SD_DEAD && !s->hold) {
        if (s->st == SD_VERSION) {
            int rc = pkt_version(&s->pkt, false);
            if (rc < 0)
                return sshd_fail(s, 0, "%s", s->pkt.error);
            if (rc == 0)
                return 0;
            s->st = SD_KEX;
            continue;
        }
        const uint8_t *pay;
        size_t n;
        uint32_t seq;
        int rc = pkt_next(&s->pkt, &pay, &n, &seq);
        if (rc < 0)
            return sshd_fail(s, DISC_PROTOCOL_ERROR, "%s", s->pkt.error);
        if (rc == 0)
            return 0;
        if (dispatch(s, pay, n, seq) < 0)
            return -1;
    }
    return s->st == SD_DEAD ? -1 : 0;
}

// ---- the public calls ----

sshd_t *sshd_new(const sshd_opts_t *o)
{
    sshd_t *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->opts = *o;
    s->pay = malloc(PAY_MAX);
    static const char line[] = SSHD_VERSION "\r\n";
    pkt_init(&s->pkt, "client");
    if (!s->pay) {
        sshd_free(s);
        return NULL;
    }
    // The version line goes out before any packet: framed as bytes, not as a packet.
    s->pkt.out = malloc(sizeof line);
    if (!s->pkt.out) {
        sshd_free(s);
        return NULL;
    }
    memcpy(s->pkt.out, line, sizeof line - 1);
    s->pkt.out_len = sizeof line - 1;
    s->pkt.out_cap = sizeof line;
    s->st = SD_VERSION;
    if (send_kexinit(s) != 0) {
        sshd_free(s);
        return NULL;
    }
    return s;
}

void sshd_free(sshd_t *s)
{
    if (!s)
        return;
    crypto_wipe(s->opts.sk, sizeof s->opts.sk);
    pkt_free(&s->pkt);
    if (s->pay)
        crypto_wipe(s->pay, PAY_MAX);
    free(s->pay);
    free(s->i_c);
    free(s->i_s);
    while (s->ev_head) {
        sd_ev_t *next = s->ev_head->next;
        ev_free(s->ev_head);
        s->ev_head = next;
    }
    ev_free(s->ev_given);
    free(s);
}

int sshd_feed(sshd_t *s, const uint8_t *p, size_t n)
{
    if (s->st == SD_DEAD)
        return -1;
    if (s->st == SD_CLOSED)
        return 0;
    if (pkt_feed(&s->pkt, p, n) != 0)
        return sshd_fail(s, DISC_BY_APPLICATION, "%s", s->pkt.error);
    return sd_process(s);
}

size_t sshd_output(sshd_t *s, const uint8_t **p)
{
    return pkt_output(&s->pkt, p);
}

void sshd_output_done(sshd_t *s, size_t n)
{
    pkt_output_done(&s->pkt, n);
}

const char *sshd_error(const sshd_t *s)
{
    return s->error;
}

bool sshd_done(const sshd_t *s)
{
    return s->st == SD_CLOSED || s->st == SD_DEAD;
}

void sshd_disconnect(sshd_t *s, const char *why)
{
    if (sshd_done(s))
        return;
    if (s->st != SD_VERSION)
        send_disconnect(s, DISC_BY_APPLICATION, why);
    s->st = SD_CLOSED;
}
