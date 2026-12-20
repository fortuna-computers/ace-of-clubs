// Host test for the SSH server engine's transport (task 14.12b1) and the
// host key file format. Two kinds of peer:
//  - the client engine (programs/sh/ssh/ssh_proto.c, ssh_conn.c), pumped
//    against the server in memory in chunks of 1, 7 and 4096 bytes;
//  - a hand-built peer (peer_t) made from the packet layer and kex.c, to send
//    the packets a real client never would.
// The key fixtures were made on a PC:
//   ssh-keygen -t ed25519 -N '' -C test@fixture -f plain       (plain, plain.pub)
//   ssh-keygen -t ed25519 -N 'secret' -C enc@fixture -f enc    (encrypted: aes256-ctr)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "b64.h"
#include "fingerprint.h"
#include "hostkey_file.h"
#include "kex.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "ssh_packet.h"
#include "ssh_proto.h"
#include "sshd_int.h"
#include "wire.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define CHECK_ERR(s, text) do { CHECK(strstr(sshd_error(s), text) != NULL); \
    if (!strstr(sshd_error(s), text)) printf("  error: \"%s\"\n", sshd_error(s)); } while (0)

#define HOST_FP "SHA256:RKI8ezB47SejVaUUpS1KE+Cmq54mSNswqIs/o87z4Sc"   // same seed as test_ssh_proto.c

static const char plain_key[] =
    "-----BEGIN OPENSSH PRIVATE KEY-----\n"
    "b3BlbnNzaC1rZXktdjEAAAAABG5vbmUAAAAEbm9uZQAAAAAAAAABAAAAMwAAAAtzc2gtZW\n"
    "QyNTUxOQAAACCy+vuj7sn1kM2sezeWwmer/W6YEVrwUt8SYzUjtXCLfwAAAJAgRLuuIES7\n"
    "rgAAAAtzc2gtZWQyNTUxOQAAACCy+vuj7sn1kM2sezeWwmer/W6YEVrwUt8SYzUjtXCLfw\n"
    "AAAEDuQuCBmAu1dE+0/xCeeYAGgm+gMHW6pdxQDSH58LfOE7L6+6PuyfWQzax7N5bCZ6v9\n"
    "bpgRWvBS3xJjNSO1cIt/AAAADHRlc3RAZml4dHVyZQE=\n"
    "-----END OPENSSH PRIVATE KEY-----\n";
static const char plain_pub[] =
    "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAILL6+6PuyfWQzax7N5bCZ6v9bpgRWvBS3xJjNSO1cIt/ test@fixture\n";
static const char enc_key[] =
    "-----BEGIN OPENSSH PRIVATE KEY-----\n"
    "b3BlbnNzaC1rZXktdjEAAAAACmFlczI1Ni1jdHIAAAAGYmNyeXB0AAAAGAAAABBbkgo4G7\n"
    "0syXjhPmoejMgcAAAAGAAAAAEAAAAzAAAAC3NzaC1lZDI1NTE5AAAAIMEoW0n0NpYl3+2q\n"
    "WqrtGDe0g6xaznGoBxShrH6mOENVAAAAkN4YL8ifYI1l6SIfOQN3SkvUUlTja2sQ54M3HA\n"
    "6PclFKxcH+WDegorHuBFWSrpr9tioO4e8dkK3Ojjj0xhrgmDu7TMdX2/MMKjH1jU6eTD+v\n"
    "pbZx7ja7FgbWAH3Jqde9+YRpOlVgPJsffKiZdrUTbI7YE4b86loeIWMdK1O3z6y5DaPY6U\n"
    "FLO8o53XjGdN8Ggw==\n"
    "-----END OPENSSH PRIVATE KEY-----\n";

static uint8_t host_sk[64], host_pk[32];

static void make_host_key(void)
{
    uint8_t seed[32];
    for (int i = 0; i < 32; i++)
        seed[i] = (uint8_t)(100 + i);
    crypto_ed25519_key_pair(host_sk, host_pk, seed);
}

static sshd_t *new_server(void)
{
    sshd_opts_t o;
    memcpy(o.sk, host_sk, 64);
    memcpy(o.pk, host_pk, 32);
    o.max_tries = 3;
    sshd_t *s = sshd_new(&o);
    CHECK(s != NULL);
    return s;
}

// ---- the client engine against the server ----

static size_t chunk = 4096;

// Moves bytes both ways until nothing moves; the client's host key question
// is answered yes. Returns the host key fingerprint it was shown ("" if never).
static const char *pump(ssh_t *c, sshd_t *s)
{
    static char fp[FINGERPRINT_LEN];
    fp[0] = '\0';
    for (int rounds = 0; rounds < 100000; rounds++) {
        bool moved = false;
        const uint8_t *p;
        size_t n = ssh_output(c, &p);
        if (n) {
            if (n > chunk)
                n = chunk;
            sshd_feed(s, p, n);
            ssh_output_done(c, n);
            moved = true;
        }
        n = sshd_output(s, &p);
        if (n) {
            if (n > chunk)
                n = chunk;
            ssh_feed(c, p, n);
            sshd_output_done(s, n);
            moved = true;
        }
        ssh_event_t ev;
        while (ssh_next_event(c, &ev)) {
            moved = true;
            if (ev.type == SSH_EV_HOSTKEY) {
                snprintf(fp, sizeof fp, "%s", ev.fingerprint);
                ssh_hostkey_ok(c);
            }
        }
        if (!moved)
            break;
    }
    return fp;
}

static void test_client_engine(void)
{
    ssh_opts_t o = {.user = "andre", .host = "ace", .command = NULL, .pty = true, .term = "vt100", .cols = 80, .rows = 24};
    ssh_t *c = ssh_new(&o);
    sshd_t *s = new_server();
    CHECK(c && s);
    const char *fp = pump(c, s);
    CHECK(strcmp(fp, HOST_FP) == 0);
    // The client's "none" request got the list of methods; it waits for a password.
    CHECK(!ssh_done(c) && !sshd_done(s));
    CHECK(s->st == SD_AUTH);
    CHECK(strcmp(s->pkt.version, "SSH-2.0-AceOfClubs_1.0") == 0);
    ssh_disconnect(c, "bye");
    pump(c, s);
    sshd_event_t ev;
    CHECK(sshd_next_event(s, &ev) && ev.type == SSHD_EV_CLOSED && strcmp(ev.text, "bye") == 0);
    CHECK(sshd_done(s) && !sshd_next_event(s, &ev));
    ssh_free(c);
    sshd_free(s);
}

// ---- the hand-built peer ----

typedef struct {
    ssh_packet_t p;
    sshd_t *s;
    uint8_t i_c[512], i_s[512];
    size_t i_c_len, i_s_len;
    uint8_t session_id[SHA256_LEN];
} peer_t;

static const char peer_version[] = "SSH-2.0-TestPeer_1.0";

static void peer_open(peer_t *t)
{
    memset(t, 0, sizeof *t);
    pkt_init(&t->p, "server");
    t->s = new_server();
}

static void peer_close(peer_t *t)
{
    pkt_free(&t->p);
    sshd_free(t->s);
}

// Everything the peer has framed goes to the server.
static int peer_flush(peer_t *t)
{
    const uint8_t *b;
    size_t n = pkt_output(&t->p, &b);
    int rc = n ? sshd_feed(t->s, b, n) : 0;
    pkt_output_done(&t->p, n);
    return rc;
}

static int peer_send(peer_t *t, const uint8_t *pay, size_t n)
{
    CHECK(pkt_send(&t->p, pay, n) == 0);
    return peer_flush(t);
}

// The server's output into the peer's input.
static void peer_pull(peer_t *t)
{
    const uint8_t *b;
    size_t n = sshd_output(t->s, &b);
    CHECK(pkt_feed(&t->p, b, n) == 0);
    sshd_output_done(t->s, n);
}

static int peer_next(peer_t *t, const uint8_t **pay, size_t *n)
{
    uint32_t seq;
    return pkt_next(&t->p, pay, n, &seq);
}

static int send_version(peer_t *t, const char *line)
{
    return sshd_feed(t->s, (const uint8_t *)line, strlen(line));
}

// Builds the peer's KEXINIT (kex list given) into pay; returns its length.
static size_t kexinit_payload(uint8_t *pay, const char *kex)
{
    wire_writer_t w;
    wire_writer_init(&w, pay, 512);
    put_u8(&w, 20);
    uint8_t cookie[16] = {1, 2, 3};
    put_bytes(&w, cookie, 16);
    put_cstring(&w, kex);
    put_cstring(&w, "ssh-ed25519");
    put_cstring(&w, "chacha20-poly1305@openssh.com");
    put_cstring(&w, "chacha20-poly1305@openssh.com");
    put_cstring(&w, "hmac-sha2-256");
    put_cstring(&w, "hmac-sha2-256");
    put_cstring(&w, "none");
    put_cstring(&w, "none");
    put_cstring(&w, "");
    put_cstring(&w, "");
    put_bool(&w, false);
    put_u32(&w, 0);
    return w.len;
}

#define KEX_OK "curve25519-sha256,kex-strict-c-v00@openssh.com"
#define KEX_OK_NOSTRICT "curve25519-sha256"

// Version and KEXINIT; the server's KEXINIT is read into i_s.
static int peer_kexinit(peer_t *t, const char *kex)
{
    CHECK(send_version(t, "SSH-2.0-TestPeer_1.0\r\n") == 0);
    peer_pull(t);
    CHECK(pkt_version(&t->p, false) == 1);
    const uint8_t *pay;
    size_t n;
    CHECK(peer_next(t, &pay, &n) == 1 && pay[0] == 20);
    memcpy(t->i_s, pay, n);
    t->i_s_len = n;
    uint8_t mine[512];
    t->i_c_len = kexinit_payload(mine, kex);
    memcpy(t->i_c, mine, t->i_c_len);
    return peer_send(t, mine, t->i_c_len);
}

static int peer_ecdh_init(peer_t *t, const uint8_t q_c[32], size_t q_c_n)
{
    uint8_t pay[64];
    wire_writer_t w;
    wire_writer_init(&w, pay, sizeof pay);
    put_u8(&w, 30);
    put_string(&w, q_c, q_c_n);
    return peer_send(t, pay, w.len);
}

// A whole key exchange as a client: through both NEWKEYS. Checks the server's
// signature on the way. strict: the client's list held the strict marker.
static void peer_handshake(peer_t *t, bool strict)
{
    CHECK(peer_kexinit(t, strict ? KEX_OK : KEX_OK_NOSTRICT) == 0);
    uint8_t priv[32], q_c[32];
    CHECK(kex_keypair(priv, q_c) == 0);
    CHECK(peer_ecdh_init(t, q_c, 32) == 0);
    peer_pull(t);
    const uint8_t *pay;
    size_t n;
    CHECK(peer_next(t, &pay, &n) == 1 && pay[0] == 31);
    wire_reader_t r;
    wire_reader_init(&r, pay + 1, n - 1);
    const uint8_t *k_s, *q_s, *sig;
    size_t k_s_n, q_s_n, sig_n;
    get_string(&r, &k_s, &k_s_n);
    get_string(&r, &q_s, &q_s_n);
    get_string(&r, &sig, &sig_n);
    CHECK(!r.error && q_s_n == 32);
    uint8_t k[32], h[SHA256_LEN];
    CHECK(kex_shared(priv, q_s, k) == 0);
    kex_hash((kex_bytes_t){(const uint8_t *)peer_version, strlen(peer_version)},
             (kex_bytes_t){(const uint8_t *)t->p.version, strlen(t->p.version)}, (kex_bytes_t){t->i_c, t->i_c_len},
             (kex_bytes_t){t->i_s, t->i_s_len}, (kex_bytes_t){k_s, k_s_n}, q_c, q_s, k, h);
    CHECK(hostkey_verify((kex_bytes_t){k_s, k_s_n}, (kex_bytes_t){sig, sig_n}, h) == 0);
    uint8_t blob[64];
    CHECK(k_s_n == (size_t)hostkey_blob(host_pk, blob, sizeof blob) && memcmp(blob, k_s, k_s_n) == 0);
    memcpy(t->session_id, h, SHA256_LEN);
    uint8_t out[CIPHER_KEY_LEN], in[CIPHER_KEY_LEN];
    kex_derive(k, h, h, 'C', out);
    kex_derive(k, h, h, 'D', in);
    t->p.strict = strict;
    pkt_set_keys(&t->p, out, in);
    CHECK(peer_next(t, &pay, &n) == 1 && pay[0] == 21);
    pkt_newkeys_in(&t->p);
    uint8_t nk[1] = {21};
    CHECK(pkt_send(&t->p, nk, 1) == 0);
    pkt_newkeys_out(&t->p);
    CHECK(peer_flush(t) == 0);
}

// The code of the DISCONNECT the server left in its output (-1: none).
static int peer_disconnect_code(peer_t *t)
{
    peer_pull(t);
    const uint8_t *pay;
    size_t n;
    if (peer_next(t, &pay, &n) != 1 || pay[0] != 1)
        return -1;
    wire_reader_t r;
    wire_reader_init(&r, pay + 1, n - 1);
    return (int)get_u32(&r);
}

static void test_negative(void)
{
    peer_t t;

    // No curve25519: DISCONNECT 3 naming the list.
    peer_open(&t);
    CHECK(peer_kexinit(&t, "diffie-hellman-group14-sha256") == -1);
    CHECK_ERR(t.s, "no common kex algorithm");
    CHECK(sshd_done(t.s));
    CHECK(peer_disconnect_code(&t) == 3);
    peer_close(&t);

    // Not an SSH-2 version line; junk before it is not allowed either.
    peer_open(&t);
    CHECK(send_version(&t, "SSH-1.5-old\r\n") == -1);
    CHECK_ERR(t.s, "not an SSH-2 client");
    peer_close(&t);
    peer_open(&t);
    CHECK(send_version(&t, "hello\r\nSSH-2.0-x\r\n") == -1);
    peer_close(&t);

    // A wrong Q_C length.
    peer_open(&t);
    CHECK(peer_kexinit(&t, KEX_OK) == 0);
    uint8_t q[32] = {9};
    CHECK(peer_ecdh_init(&t, q, 31) == -1);
    CHECK_ERR(t.s, "bad KEX_ECDH_INIT");
    CHECK(peer_disconnect_code(&t) == 3);
    peer_close(&t);

    // A low-order Q_C (all zeros) gives K = 0.
    peer_open(&t);
    CHECK(peer_kexinit(&t, KEX_OK) == 0);
    uint8_t zero[32] = {0};
    CHECK(peer_ecdh_init(&t, zero, 32) == -1);
    CHECK_ERR(t.s, "bad key exchange value");
    peer_close(&t);

    // A second KEXINIT after the keys: no rekeying.
    peer_open(&t);
    peer_handshake(&t, true);
    CHECK(t.s->st == SD_SERVICE);
    uint8_t mine[512];
    size_t n = kexinit_payload(mine, KEX_OK);
    CHECK(peer_send(&t, mine, n) == -1);
    CHECK_ERR(t.s, "rekey");
    peer_close(&t);

    // A bad MAC after NEWKEYS.
    peer_open(&t);
    peer_handshake(&t, true);
    uint8_t ign[8] = {2, 0, 0, 0, 1, 'x'};
    CHECK(pkt_send(&t.p, ign, 6) == 0);
    t.p.out[t.p.out_len - 1] ^= 1;
    CHECK(peer_flush(&t) == -1);
    CHECK_ERR(t.s, "MAC");
    peer_close(&t);

    // Strict KEX: an IGNORE before the client's KEXINIT, and one between KEXINIT and NEWKEYS.
    peer_open(&t);
    CHECK(send_version(&t, "SSH-2.0-TestPeer_1.0\r\n") == 0);
    CHECK(peer_send(&t, ign, 6) == 0);   // fine until the strict marker shows
    mine[0] = 0;
    n = kexinit_payload(mine, KEX_OK);
    CHECK(peer_send(&t, mine, n) == -1);
    CHECK_ERR(t.s, "strict");
    peer_close(&t);
    peer_open(&t);
    CHECK(peer_kexinit(&t, KEX_OK) == 0);
    CHECK(peer_send(&t, ign, 6) == -1);
    CHECK_ERR(t.s, "strict");
    peer_close(&t);
    // Without the marker an IGNORE during the exchange is fine.
    peer_open(&t);
    CHECK(peer_kexinit(&t, KEX_OK_NOSTRICT) == 0);
    CHECK(peer_send(&t, ign, 6) == 0);
    peer_close(&t);

    // A service other than ssh-userauth: DISCONNECT 7.
    peer_open(&t);
    peer_handshake(&t, true);
    uint8_t svc[64];
    wire_writer_t w;
    wire_writer_init(&w, svc, sizeof svc);
    put_u8(&w, 5);
    put_cstring(&w, "ssh-connection");
    CHECK(peer_send(&t, svc, w.len) == -1);
    CHECK_ERR(t.s, "service not available");
    CHECK(peer_disconnect_code(&t) == 7);
    peer_close(&t);

    // The right service: SERVICE_ACCEPT, naming it.
    peer_open(&t);
    peer_handshake(&t, true);
    wire_writer_init(&w, svc, sizeof svc);
    put_u8(&w, 5);
    put_cstring(&w, "ssh-userauth");
    CHECK(peer_send(&t, svc, w.len) == 0);
    peer_pull(&t);
    const uint8_t *pay;
    CHECK(peer_next(&t, &pay, &n) == 1 && pay[0] == 6 && n == 1 + 4 + 12 && memcmp(pay + 5, "ssh-userauth", 12) == 0);
    // A message the engine does not know yet: UNIMPLEMENTED with its sequence number.
    uint8_t unk[2] = {200, 0};
    CHECK(peer_send(&t, unk, 2) == 0);
    peer_pull(&t);
    CHECK(peer_next(&t, &pay, &n) == 1 && pay[0] == 3 && n == 5);
    // The client's DISCONNECT closes the connection.
    wire_writer_init(&w, svc, sizeof svc);
    put_u8(&w, 1);
    put_u32(&w, 11);
    put_cstring(&w, "good\x01" "bye");
    put_cstring(&w, "");
    CHECK(peer_send(&t, svc, w.len) == 0);
    sshd_event_t ev;
    CHECK(sshd_done(t.s) && sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_CLOSED && strcmp(ev.text, "good?bye") == 0);
    peer_close(&t);
}

// ---- the host key file ----

// The plain key file with one byte of its binary form changed, as text.
static void tamper(const char *text, size_t at, char *out, size_t cap)
{
    const char *b = strchr(text, '\n') + 1;
    char b64[1024];
    size_t n = 0;
    for (; *b && *b != '-'; b++)
        if (*b != '\n')
            b64[n++] = *b;
    uint8_t bin[600];
    long bn = b64_decode(b64, n, bin, sizeof bin);
    bin[at] ^= 0x40;
    b64_encode(bin, (size_t)bn, b64);
    snprintf(out, cap, "-----BEGIN OPENSSH PRIVATE KEY-----\n%s\n-----END OPENSSH PRIVATE KEY-----\n", b64);
}

static void test_hostkey_file(void)
{
    uint8_t sk[64], pk[32];
    char text[HK_PRIVATE_MAX];

    // Round trip.
    int n = hk_format_private(host_sk, host_pk, "ace@board", text, sizeof text);
    CHECK(n > 0 && (size_t)n == strlen(text));
    CHECK(strncmp(text, "-----BEGIN OPENSSH PRIVATE KEY-----\n", 36) == 0);
    CHECK(strstr(text, "-----END OPENSSH PRIVATE KEY-----\n") != NULL);
    bool wrapped = true;
    for (const char *l = text; (l = strchr(l, '\n')) && l[1]; l++) {
        const char *e = strchr(l + 1, '\n');
        if (e && e - (l + 1) > 70)
            wrapped = false;
    }
    CHECK(wrapped);
    CHECK(hk_parse_private(text, strlen(text), sk, pk) == 0);
    CHECK(memcmp(sk, host_sk, 64) == 0 && memcmp(pk, host_pk, 32) == 0);
    CHECK(hk_format_private(host_sk, host_pk, "ace@board", text, 100) == -1);   // too small

    // A key from OpenSSH.
    CHECK(hk_parse_private(plain_key, strlen(plain_key), sk, pk) == 0);
    char line[HK_PUBLIC_MAX];
    CHECK(hk_format_public(pk, "test@fixture", line, sizeof line) > 0 && strcmp(line, plain_pub) == 0);
    uint8_t sig[64];
    crypto_ed25519_sign(sig, sk, (const uint8_t *)"x", 1);
    CHECK(crypto_ed25519_check(sig, pk, (const uint8_t *)"x", 1) == 0);
    CHECK(hk_format_public(pk, "", line, sizeof line) > 0 && line[strlen(line) - 2] != ' ');

    // Refusals.
    CHECK(hk_parse_private(enc_key, strlen(enc_key), sk, pk) == -1);   // aes256-ctr
    CHECK(hk_parse_private("", 0, sk, pk) == -1);
    CHECK(hk_parse_private("hello", 5, sk, pk) == -1);
    CHECK(hk_parse_private(plain_key, 60, sk, pk) == -1);   // cut short: no END line
    char bad[1024];
    tamper(plain_key, 15 + 4 + 4 + 4 + 4 + 4 + 4 + 4 + 51 + 4, bad, sizeof bad);   // inside the private section
    CHECK(hk_parse_private(bad, strlen(bad), sk, pk) == -1);   // check-int mismatch
    tamper(plain_key, 2, bad, sizeof bad);                      // the magic
    CHECK(hk_parse_private(bad, strlen(bad), sk, pk) == -1);
}

// ---- login and the session: the client engine against the server (14.12b2) ----

#define BIG (100 * 1024)

typedef struct {
    ssh_t *c;
    sshd_t *s;
    const char *typed_pw;   // what the client types when asked
    const char *good_pw;    // what the server accepts
    bool hold_auth;         // the server does not answer a password yet
    bool auth_pending;
    // the client's side
    int prompts, auth_failed, ready, exits, exit_status, closed;
    uint8_t *cdata[2];
    size_t clen[2];
    // the server's side
    int nev, evlog[64];
    char user[32], term[32], cmd[64], method[16], pw_seen[32];
    int cols, rows, wcols, wrows;
    uint8_t *sdata;
    size_t slen;
    bool eof, shell, closed_ev;
} sess_t;

static void sess_open(sess_t *x, const ssh_opts_t *o)
{
    memset(x, 0, sizeof *x);
    x->c = ssh_new(o);
    x->s = new_server();
    x->typed_pw = "secret";
    x->good_pw = "secret";
    x->cdata[0] = malloc(BIG + 16);
    x->cdata[1] = malloc(BIG + 16);
    x->sdata = malloc(BIG + 16);
    CHECK(x->c && x->s);
}

static void sess_close(sess_t *x)
{
    ssh_free(x->c);
    sshd_free(x->s);
    free(x->cdata[0]);
    free(x->cdata[1]);
    free(x->sdata);
}

static void append(uint8_t *dst, size_t *len, const uint8_t *p, size_t n)
{
    if (*len + n <= BIG) {
        memcpy(dst + *len, p, n);
        *len += n;
    }
}

static void server_event(sess_t *x, const sshd_event_t *ev)
{
    if (x->nev < 64)
        x->evlog[x->nev++] = ev->type;
    switch (ev->type) {
    case SSHD_EV_AUTH_PASSWORD:
        snprintf(x->user, sizeof x->user, "%s", ev->user);
        snprintf(x->pw_seen, sizeof x->pw_seen, "%s", (const char *)ev->data);
        CHECK(ev->len == strlen((const char *)ev->data));
        if (x->hold_auth)
            x->auth_pending = true;
        else
            sshd_auth_reply(x->s, strcmp((const char *)ev->data, x->good_pw) == 0);
        break;
    case SSHD_EV_AUTH_OK:
        snprintf(x->method, sizeof x->method, "%s", ev->text);
        break;
    case SSHD_EV_PTY:
        snprintf(x->term, sizeof x->term, "%s", ev->text);
        x->cols = ev->cols;
        x->rows = ev->rows;
        break;
    case SSHD_EV_SHELL:
        x->shell = true;
        break;
    case SSHD_EV_EXEC:
        snprintf(x->cmd, sizeof x->cmd, "%s", ev->text);
        break;
    case SSHD_EV_WINDOW:
        x->wcols = ev->cols;
        x->wrows = ev->rows;
        break;
    case SSHD_EV_DATA:
        append(x->sdata, &x->slen, ev->data, ev->len);
        break;
    case SSHD_EV_EOF:
        x->eof = true;
        break;
    case SSHD_EV_CLOSED:
        x->closed_ev = true;
        break;
    default:
        break;
    }
}

// Like pump(), but the client answers the password prompt, and both sides'
// events are recorded; the server answers a password right away unless
// hold_auth is set.
static void pump2(sess_t *x)
{
    for (int rounds = 0; rounds < 100000; rounds++) {
        bool moved = false;
        const uint8_t *p;
        size_t n = ssh_output(x->c, &p);
        if (n) {
            if (n > chunk)
                n = chunk;
            sshd_feed(x->s, p, n);
            ssh_output_done(x->c, n);
            moved = true;
        }
        n = sshd_output(x->s, &p);
        if (n) {
            if (n > chunk)
                n = chunk;
            ssh_feed(x->c, p, n);
            sshd_output_done(x->s, n);
            moved = true;
        }
        ssh_event_t cev;
        while (ssh_next_event(x->c, &cev)) {
            moved = true;
            switch (cev.type) {
            case SSH_EV_HOSTKEY:
                ssh_hostkey_ok(x->c);
                break;
            case SSH_EV_PROMPT: {
                const char *answers[1] = {x->typed_pw};
                x->prompts++;
                ssh_auth_answer(x->c, answers, 1);
                break;
            }
            case SSH_EV_AUTH_FAILED:
                x->auth_failed++;
                break;
            case SSH_EV_READY:
                x->ready++;
                break;
            case SSH_EV_DATA:
                append(x->cdata[cev.stream], &x->clen[cev.stream], cev.data, cev.len);
                break;
            case SSH_EV_EXIT:
                x->exits++;
                x->exit_status = cev.status;
                break;
            case SSH_EV_CLOSED:
                x->closed++;
                break;
            default:
                break;
            }
        }
        sshd_event_t sev;
        while (sshd_next_event(x->s, &sev)) {
            moved = true;
            server_event(x, &sev);
        }
        if (!moved)
            break;
    }
}

static bool has_ev(const sess_t *x, int type)
{
    for (int i = 0; i < x->nev; i++)
        if (x->evlog[i] == type)
            return true;
    return false;
}

static void test_sessions(void)
{
    // A shell on a pty: login, data both ways, window change, exit status.
    ssh_opts_t o = {.user = "andre", .host = "ace", .command = NULL, .pty = true, .term = "vt100", .cols = 80, .rows = 24};
    sess_t x;
    sess_open(&x, &o);
    pump2(&x);
    CHECK(x.prompts == 1 && x.auth_failed == 0 && x.ready == 1);
    CHECK(strcmp(x.user, "andre") == 0 && strcmp(x.pw_seen, "secret") == 0 && strcmp(x.method, "password") == 0);
    CHECK(strcmp(x.term, "vt100") == 0 && x.cols == 80 && x.rows == 24 && x.shell);
    // Order of events: login, then pty, then shell.
    CHECK(x.nev == 4 && x.evlog[0] == SSHD_EV_AUTH_PASSWORD && x.evlog[1] == SSHD_EV_AUTH_OK &&
          x.evlog[2] == SSHD_EV_PTY && x.evlog[3] == SSHD_EV_SHELL);

    CHECK(ssh_send(x.c, (const uint8_t *)"ls\n", 3) == 3);
    ssh_window_change(x.c, 100, 40);
    ssh_send_eof(x.c);
    pump2(&x);
    CHECK(x.slen == 3 && memcmp(x.sdata, "ls\n", 3) == 0);
    CHECK(x.wcols == 100 && x.wrows == 40 && x.eof);

    // 100 KB to the client: more than the window, so it takes adjusts.
    uint8_t *big = malloc(BIG);
    for (size_t i = 0; i < BIG; i++)
        big[i] = (uint8_t)(i % 251);
    size_t off = 0;
    for (int i = 0; i < 1000 && off < BIG; i++) {
        off += sshd_send(x.s, 0, big + off, BIG - off);
        pump2(&x);
    }
    CHECK(off == BIG && x.clen[0] == BIG && memcmp(x.cdata[0], big, BIG) == 0);
    free(big);

    sshd_exit_status(x.s, 3);
    sshd_send_eof(x.s);
    sshd_close_channel(x.s);
    pump2(&x);
    CHECK(x.exits == 1 && x.exit_status == 3);
    CHECK(x.closed == 1 && ssh_done(x.c));
    CHECK(x.closed_ev && sshd_done(x.s) && strcmp(sshd_error(x.s), "") == 0);
    sess_close(&x);

    // A command without a pty: stdout and stderr stay apart.
    ssh_opts_t o2 = {.user = "andre", .host = "ace", .command = "echo hi", .pty = false, .term = "", .cols = 0, .rows = 0};
    sess_open(&x, &o2);
    pump2(&x);
    CHECK(x.ready == 1 && strcmp(x.cmd, "echo hi") == 0 && !x.shell && !has_ev(&x, SSHD_EV_PTY));
    CHECK(sshd_send(x.s, 0, (const uint8_t *)"hi\n", 3) == 3);
    CHECK(sshd_send(x.s, 1, (const uint8_t *)"oops", 4) == 4);
    pump2(&x);
    CHECK(x.clen[0] == 3 && memcmp(x.cdata[0], "hi\n", 3) == 0);
    CHECK(x.clen[1] == 4 && memcmp(x.cdata[1], "oops", 4) == 0);
    sshd_exit_status(x.s, 0);
    sshd_close_channel(x.s);
    pump2(&x);
    CHECK(x.exits == 1 && x.exit_status == 0 && sshd_done(x.s) && ssh_done(x.c));
    sess_close(&x);

    // Three wrong passwords: two refusals reach the client, the third ends it.
    sess_open(&x, &o);
    x.typed_pw = "wrong";
    pump2(&x);
    CHECK(x.auth_failed == 2 && x.prompts == 3 && x.ready == 0);
    CHECK(ssh_done(x.c) && sshd_done(x.s));
    CHECK_ERR(x.s, "too many authentication failures");
    CHECK(!has_ev(&x, SSHD_EV_AUTH_OK));
    sess_close(&x);

    // The server takes its time over the password (the pause after a wrong
    // one): the client waits, nothing is lost, the answer opens the session.
    sess_open(&x, &o);
    x.hold_auth = true;
    pump2(&x);
    CHECK(x.auth_pending && x.ready == 0 && !sshd_done(x.s));
    x.hold_auth = false;
    CHECK(sshd_auth_reply(x.s, true) == 0);
    pump2(&x);
    CHECK(x.ready == 1 && strcmp(x.method, "password") == 0);
    CHECK(sshd_auth_reply(x.s, true) == 0);   // nothing to answer: ignored
    sess_close(&x);
}

// ---- hand-built packets after the key exchange ----

static wire_writer_t pw(uint8_t *buf, size_t cap, uint8_t msg)
{
    wire_writer_t w;
    wire_writer_init(&w, buf, cap);
    put_u8(&w, msg);
    return w;
}

static int send_w(peer_t *t, wire_writer_t *w)
{
    CHECK(!w->error);
    return peer_send(t, w->buf, w->len);
}

// The message number of the server's next packet (0: none waiting).
static int peer_msg(peer_t *t, wire_reader_t *r)
{
    peer_pull(t);
    const uint8_t *pay;
    size_t n;
    if (peer_next(t, &pay, &n) != 1)
        return 0;
    if (r)
        wire_reader_init(r, pay + 1, n - 1);
    static uint8_t keep[512];   // r reads from here: pay is only good until the next call
    size_t m = n < sizeof keep ? n : sizeof keep;
    memcpy(keep, pay, m);
    if (r)
        wire_reader_init(r, keep + 1, m - 1);
    return keep[0];
}

static void peer_service(peer_t *t)
{
    uint8_t b[64];
    wire_writer_t w = pw(b, sizeof b, 5);
    put_cstring(&w, "ssh-userauth");
    CHECK(send_w(t, &w) == 0);
    CHECK(peer_msg(t, NULL) == 6);
}

static wire_writer_t auth_head(uint8_t *b, size_t cap, const char *user, const char *method)
{
    wire_writer_t w = pw(b, cap, 50);
    put_cstring(&w, user);
    put_cstring(&w, "ssh-connection");
    put_cstring(&w, method);
    return w;
}

static int peer_password(peer_t *t, const char *user, const char *pwd)
{
    uint8_t b[128];
    wire_writer_t w = auth_head(b, sizeof b, user, "password");
    put_bool(&w, false);
    put_cstring(&w, pwd);
    return send_w(t, &w);
}

static void peer_login(peer_t *t)
{
    peer_open(t);
    peer_handshake(t, true);
    peer_service(t);
    CHECK(peer_password(t, "andre", "secret") == 0);
    sshd_event_t ev;
    CHECK(sshd_next_event(t->s, &ev) && ev.type == SSHD_EV_AUTH_PASSWORD);
    CHECK(sshd_auth_reply(t->s, true) == 0);
    CHECK(peer_msg(t, NULL) == 52);
    CHECK(sshd_next_event(t->s, &ev) && ev.type == SSHD_EV_AUTH_OK);
}

static int peer_open_session(peer_t *t)
{
    uint8_t b[64];
    wire_writer_t w = pw(b, sizeof b, 90);
    put_cstring(&w, "session");
    put_u32(&w, 7);        // the peer's channel id
    put_u32(&w, 1 << 20);  // window
    put_u32(&w, 32768);
    CHECK(send_w(t, &w) == 0);
    wire_reader_t r;
    int msg = peer_msg(t, &r);
    CHECK(msg == 91 && get_u32(&r) == 7 && get_u32(&r) == 0 && get_u32(&r) == 65536 && get_u32(&r) == 32768);
    return msg;
}

static int chan_request(peer_t *t, const char *type, bool reply, const char *arg)
{
    uint8_t b[256];
    wire_writer_t w = pw(b, sizeof b, 98);
    put_u32(&w, 0);
    put_cstring(&w, type);
    put_bool(&w, reply);
    if (arg)
        put_cstring(&w, arg);
    return send_w(t, &w);
}

static void test_hand_login(void)
{
    peer_t t;
    sshd_event_t ev;
    wire_reader_t r;

    // "none" asks for the list of methods; it is not a try. A password change is refused.
    peer_open(&t);
    peer_handshake(&t, true);
    peer_service(&t);
    uint8_t b[300];
    wire_writer_t w = auth_head(b, sizeof b, "andre", "none");
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, &r) == 51);
    const uint8_t *list;
    size_t list_n;
    get_string(&r, &list, &list_n);
    CHECK(list_n == 18 && memcmp(list, "publickey,password", 18) == 0 && !get_bool(&r));
    w = auth_head(b, sizeof b, "andre", "password");
    put_bool(&w, true);
    put_cstring(&w, "old");
    put_cstring(&w, "new");
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, NULL) == 51 && !sshd_next_event(t.s, &ev) && t.s->fails == 0);
    w = auth_head(b, sizeof b, "andre", "keyboard-interactive");
    put_cstring(&w, "");
    put_cstring(&w, "");
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, NULL) == 51);
    // Anything but ssh-connection after ssh-userauth: DISCONNECT 7.
    w = pw(b, sizeof b, 50);
    put_cstring(&w, "andre");
    put_cstring(&w, "ssh-other");
    put_cstring(&w, "none");
    CHECK(send_w(&t, &w) == -1);
    CHECK_ERR(t.s, "service not available: ssh-other");
    CHECK(peer_disconnect_code(&t) == 7);
    peer_close(&t);

    // Public key: the user's key pair, its blob, and a signature over what RFC 4252 7 names.
    uint8_t seed[32], user_sk[64], user_pk[32], blob[64];
    for (int i = 0; i < 32; i++)
        seed[i] = (uint8_t)(7 * i + 1);
    crypto_ed25519_key_pair(user_sk, user_pk, seed);
    int blob_n = hostkey_blob(user_pk, blob, sizeof blob);
    CHECK(blob_n == 51);

    // A query: the program says whether the key would do.
    peer_open(&t);
    peer_handshake(&t, true);
    peer_service(&t);
    w = auth_head(b, sizeof b, "andre", "publickey");
    put_bool(&w, false);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, blob, (size_t)blob_n);
    CHECK(send_w(&t, &w) == 0);
    CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_AUTH_KEY && !ev.has_sig);
    CHECK(strcmp(ev.user, "andre") == 0 && ev.len == (size_t)blob_n && memcmp(ev.data, blob, ev.len) == 0);
    CHECK(peer_msg(&t, NULL) == 0);   // the answer is the program's
    CHECK(sshd_auth_reply(t.s, true) == 0);
    CHECK(peer_msg(&t, &r) == 60);
    const uint8_t *alg, *echo;
    size_t alg_n, echo_n;
    get_string(&r, &alg, &alg_n);
    get_string(&r, &echo, &echo_n);
    CHECK(alg_n == 11 && memcmp(alg, "ssh-ed25519", 11) == 0 && echo_n == (size_t)blob_n && memcmp(echo, blob, echo_n) == 0);

    // The same key, signed: the engine checks the signature first.
    for (int bad = 0; bad < 2; bad++) {
        uint8_t data[400], sig[64], sig_blob[96];
        wire_writer_t d;
        wire_writer_init(&d, data, sizeof data);
        put_string(&d, t.session_id, SHA256_LEN);
        put_u8(&d, 50);
        put_cstring(&d, "andre");
        put_cstring(&d, "ssh-connection");
        put_cstring(&d, "publickey");
        put_bool(&d, true);
        put_cstring(&d, "ssh-ed25519");
        put_string(&d, blob, (size_t)blob_n);
        crypto_ed25519_sign(sig, user_sk, data, d.len);
        if (bad)
            sig[5] ^= 1;
        wire_writer_t sb;
        wire_writer_init(&sb, sig_blob, sizeof sig_blob);
        put_cstring(&sb, "ssh-ed25519");
        put_string(&sb, sig, 64);
        w = auth_head(b, sizeof b, "andre", "publickey");
        put_bool(&w, true);
        put_cstring(&w, "ssh-ed25519");
        put_string(&w, blob, (size_t)blob_n);
        put_string(&w, sig_blob, sb.len);
        CHECK(send_w(&t, &w) == 0);
        if (bad) {
            CHECK(peer_msg(&t, NULL) == 51 && !sshd_next_event(t.s, &ev) && t.s->fails == 1);
        } else {
            CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_AUTH_KEY && ev.has_sig);
            CHECK(sshd_auth_reply(t.s, true) == 0);
            CHECK(peer_msg(&t, NULL) == 52);
            CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_AUTH_OK && strcmp(ev.text, "publickey") == 0 &&
                  strcmp(ev.user, "andre") == 0);
            // Logged in: another login request is ignored.
            w = auth_head(b, sizeof b, "andre", "none");
            CHECK(send_w(&t, &w) == 0 && peer_msg(&t, NULL) == 0);
        }
        if (!bad) {   // order: the good one first, then the bad one needs a fresh server
            peer_close(&t);
            peer_open(&t);
            peer_handshake(&t, true);
            peer_service(&t);
            // the signature covers this connection's session id: rebuild next round
        }
    }
    peer_close(&t);

    // A key the program refuses after a good signature counts as a try; a query refused does not.
    peer_open(&t);
    peer_handshake(&t, true);
    peer_service(&t);
    w = auth_head(b, sizeof b, "andre", "publickey");
    put_bool(&w, false);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, blob, (size_t)blob_n);
    CHECK(send_w(&t, &w) == 0);
    CHECK(sshd_next_event(t.s, &ev) && sshd_auth_reply(t.s, false) == 0);
    CHECK(peer_msg(&t, NULL) == 51 && t.s->fails == 0);
    // Other key types: refused without a try and without bothering the program.
    w = auth_head(b, sizeof b, "andre", "publickey");
    put_bool(&w, false);
    put_cstring(&w, "ssh-rsa");
    put_string(&w, "xxxx", 4);
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, NULL) == 51 && !sshd_next_event(t.s, &ev) && t.s->fails == 0);
    // An ed25519 name over a blob that is not one.
    w = auth_head(b, sizeof b, "andre", "publickey");
    put_bool(&w, false);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, "xxxx", 4);
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, NULL) == 51 && !sshd_next_event(t.s, &ev) && t.s->fails == 0);
    // Wrong passwords count, at max_tries the connection ends with code 14.
    for (int i = 0; i < 3; i++) {
        CHECK(peer_password(&t, "andre", "nope") == 0);
        CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_AUTH_PASSWORD);
        CHECK(sshd_auth_reply(t.s, false) == (i < 2 ? 0 : -1));
        if (i < 2)
            CHECK(peer_msg(&t, NULL) == 51);
    }
    CHECK_ERR(t.s, "too many authentication failures");
    CHECK(peer_disconnect_code(&t) == 14);
    peer_close(&t);
}

static void test_hand_channel(void)
{
    peer_t t;
    sshd_event_t ev;
    wire_reader_t r;
    uint8_t b[300];
    wire_writer_t w;

    // Channel and global requests before the login are not ours: UNIMPLEMENTED.
    peer_open(&t);
    peer_handshake(&t, true);
    peer_service(&t);
    w = pw(b, sizeof b, 90);
    put_cstring(&w, "session");
    put_u32(&w, 0);
    put_u32(&w, 1000);
    put_u32(&w, 1000);
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, NULL) == 3);
    peer_close(&t);

    // Pipelined behind a password: held until the answer, then handled in order.
    peer_open(&t);
    peer_handshake(&t, true);
    peer_service(&t);
    wire_writer_t w1 = auth_head(b, sizeof b, "andre", "password");
    put_bool(&w1, false);
    put_cstring(&w1, "secret");
    CHECK(pkt_send(&t.p, w1.buf, w1.len) == 0);
    uint8_t b2[64];
    w = pw(b2, sizeof b2, 90);
    put_cstring(&w, "session");
    put_u32(&w, 7);
    put_u32(&w, 1 << 20);
    put_u32(&w, 32768);
    CHECK(pkt_send(&t.p, w.buf, w.len) == 0);
    CHECK(peer_flush(&t) == 0);
    CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_AUTH_PASSWORD && !sshd_next_event(t.s, &ev));
    CHECK(peer_msg(&t, NULL) == 0);
    CHECK(sshd_auth_reply(t.s, true) == 0);
    CHECK(peer_msg(&t, NULL) == 52);
    CHECK(peer_msg(&t, NULL) == 91);
    peer_close(&t);

    // The session: refusals first.
    peer_login(&t);
    w = pw(b, sizeof b, 80);   // a global request wanting a reply
    put_cstring(&w, "tcpip-forward");
    put_bool(&w, true);
    put_cstring(&w, "0.0.0.0");
    put_u32(&w, 8080);
    CHECK(send_w(&t, &w) == 0 && peer_msg(&t, NULL) == 82);
    w = pw(b, sizeof b, 80);   // and one that does not
    put_cstring(&w, "keepalive@openssh.com");
    put_bool(&w, false);
    CHECK(send_w(&t, &w) == 0 && peer_msg(&t, NULL) == 0);
    w = pw(b, sizeof b, 90);   // another channel type
    put_cstring(&w, "direct-tcpip");
    put_u32(&w, 3);
    put_u32(&w, 1000);
    put_u32(&w, 1000);
    put_cstring(&w, "example.org");
    put_u32(&w, 80);
    put_cstring(&w, "127.0.0.1");
    put_u32(&w, 1234);
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, &r) == 92 && get_u32(&r) == 3 && get_u32(&r) == 1);
    peer_open_session(&t);
    w = pw(b, sizeof b, 90);   // a second session
    put_cstring(&w, "session");
    put_u32(&w, 8);
    put_u32(&w, 1000);
    put_u32(&w, 1000);
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, &r) == 92 && get_u32(&r) == 8 && get_u32(&r) == 1);
    // env, x11, agent forwarding, an unknown request: FAILURE when a reply is wanted.
    CHECK(chan_request(&t, "env", true, "LANG") == 0);
    r.error = false;
    CHECK(peer_msg(&t, &r) == 100 && get_u32(&r) == 7);
    CHECK(chan_request(&t, "x11-req", true, NULL) == 0 && peer_msg(&t, NULL) == 100);
    CHECK(chan_request(&t, "auth-agent-req@openssh.com", true, NULL) == 0 && peer_msg(&t, NULL) == 100);
    CHECK(chan_request(&t, "frobnicate", true, NULL) == 0 && peer_msg(&t, NULL) == 100);
    CHECK(chan_request(&t, "signal", false, "INT") == 0 && peer_msg(&t, NULL) == 0);
    // A window change without a pty is refused; the engine records nothing.
    w = pw(b, sizeof b, 98);
    put_u32(&w, 0);
    put_cstring(&w, "window-change");
    put_bool(&w, true);
    put_u32(&w, 90);
    put_u32(&w, 30);
    put_u32(&w, 0);
    put_u32(&w, 0);
    CHECK(send_w(&t, &w) == 0 && peer_msg(&t, NULL) == 100 && !sshd_next_event(t.s, &ev));

    // A subsystem: the program answers; what the client sent meanwhile waits.
    CHECK(chan_request(&t, "subsystem", true, "sftp") == 0);
    CHECK(chan_request(&t, "shell", true, NULL) == 0);   // behind it
    CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_SUBSYSTEM && strcmp(ev.text, "sftp") == 0);
    CHECK(!sshd_next_event(t.s, &ev) && peer_msg(&t, NULL) == 0);
    CHECK(sshd_request_reply(t.s, true) == 0);
    CHECK(peer_msg(&t, &r) == 99 && get_u32(&r) == 7);
    CHECK(peer_msg(&t, NULL) == 100);   // one program per session
    CHECK(!sshd_next_event(t.s, &ev));

    // Data after EOF and a close from the client: the engine answers CLOSE and ends.
    w = pw(b, sizeof b, 94);
    put_u32(&w, 0);
    put_string(&w, "abc", 3);
    CHECK(send_w(&t, &w) == 0);
    CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_DATA && ev.len == 3 && memcmp(ev.data, "abc", 3) == 0);
    w = pw(b, sizeof b, 96);
    put_u32(&w, 0);
    CHECK(send_w(&t, &w) == 0 && sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_EOF);
    w = pw(b, sizeof b, 97);
    put_u32(&w, 0);
    CHECK(send_w(&t, &w) == 0);
    CHECK(peer_msg(&t, &r) == 97 && get_u32(&r) == 7);
    CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_CLOSED && sshd_done(t.s));
    peer_close(&t);

    // A refused subsystem answers FAILURE and the session can still start a shell.
    peer_login(&t);
    peer_open_session(&t);
    CHECK(chan_request(&t, "subsystem", true, "nope") == 0 && sshd_next_event(t.s, &ev));
    CHECK(sshd_request_reply(t.s, false) == 0 && peer_msg(&t, NULL) == 100);
    CHECK(chan_request(&t, "shell", true, NULL) == 0 && peer_msg(&t, NULL) == 99);
    CHECK(sshd_next_event(t.s, &ev) && ev.type == SSHD_EV_SHELL);
    // Data is counted against the window, and the engine reopens it once half is used.
    w = pw(b, sizeof b, 94);
    put_u32(&w, 0);
    uint8_t chunkbuf[200];
    memset(chunkbuf, 'x', sizeof chunkbuf);
    put_string(&w, chunkbuf, sizeof chunkbuf);
    int adjusts = 0;
    size_t seen = 0;
    for (int i = 0; i < 400; i++) {
        CHECK(send_w(&t, &w) == 0);
        while (sshd_next_event(t.s, &ev))
            seen += ev.type == SSHD_EV_DATA ? ev.len : 0;
        wire_reader_t ar;
        int msg;
        while ((msg = peer_msg(&t, &ar)) != 0)
            adjusts += msg == 93 && get_u32(&ar) == 7 && get_u32(&ar) > 0;
    }
    CHECK(!sshd_done(t.s) && seen == 400 * sizeof chunkbuf && adjusts >= 1);
    peer_close(&t);

    // A message for a channel that does not exist.
    peer_login(&t);
    w = pw(b, sizeof b, 94);
    put_u32(&w, 0);
    put_string(&w, "abc", 3);
    CHECK(send_w(&t, &w) == -1);
    CHECK_ERR(t.s, "unknown channel");
    peer_close(&t);

    // The program's calls before there is a session do nothing.
    peer_login(&t);
    CHECK(sshd_send(t.s, 0, (const uint8_t *)"x", 1) == 0);
    sshd_send_eof(t.s);
    sshd_exit_status(t.s, 1);
    sshd_close_channel(t.s);
    CHECK(peer_msg(&t, NULL) == 0);
    peer_close(&t);
}

int main(void)
{
    make_host_key();
    size_t sizes[] = {1, 7, 4096};
    for (size_t i = 0; i < 3; i++) {
        chunk = sizes[i];
        test_client_engine();
        test_sessions();
    }
    test_hand_login();
    test_hand_channel();
    test_negative();
    test_hostkey_file();
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
