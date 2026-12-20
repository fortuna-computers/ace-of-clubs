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
    // In b1 the client's "none" login request gets UNIMPLEMENTED (b2 replaces this).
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

int main(void)
{
    make_host_key();
    size_t sizes[] = {1, 7, 4096};
    for (size_t i = 0; i < 3; i++) {
        chunk = sizes[i];
        test_client_engine();
    }
    test_negative();
    test_hostkey_file();
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
