// Host test for the SSH engine (task 8.12b): ssh_proto.c and ssh_conn.c
// against a fake server built here from the same crypto (wire, cipher, kex,
// Monocypher's Ed25519 signing with a fixed host key), and known_hosts.c.
//
// Engine and server pass bytes in memory; the server's bytes reach the
// engine in chunks of `chunk` bytes (1, 7, 4096) to exercise reassembly.
// The expected fingerprint and base64 key were made with Python:
//   k = Ed25519PrivateKey.from_private_bytes(bytes(range(100,132))).public_key().public_bytes_raw()
//   ks = s(b'ssh-ed25519') + s(k)
//   'SHA256:' + base64(sha256(ks)) without '=', and base64(ks)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "b64.h"
#include "cipher.h"
#include "kex.h"
#include "known_hosts.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "ssh_proto.h"
#include "wire.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define CHECK_ERR(c, text) do { CHECK(strstr(ssh_error(c), text) != NULL); \
    if (!strstr(ssh_error(c), text)) printf("  error: \"%s\"\n", ssh_error(c)); } while (0)

#define HOST_FP  "SHA256:RKI8ezB47SejVaUUpS1KE+Cmq54mSNswqIs/o87z4Sc"
#define HOST_B64 "AAAAC3NzaC1lZDI1NTE5AAAAIAu8NGpXZnw4ASC9nH/X5R0sX9/qN80vW/QFssa/by14"

static size_t chunk = 4096;

// ---- the fake server ----

#define BUF (1 << 18)

typedef struct {
    // what to do (set before srv_start)
    const char *pre;        // lines before the version line
    const char *version;    // NULL: "SSH-2.0-Fake_1.0"
    const char *kex, *hostkeys, *ciphers;   // NULL: the usual lists
    bool ignore_first;      // an IGNORE before KEXINIT
    bool bad_sig;           // sign another hash
    // state
    uint8_t in[BUF], out[BUF];
    size_t in_len, out_len;
    bool version_read, strict, enc_in, enc_out;
    cipher_t c_in, c_out, next_in, next_out;
    uint32_t seq_in, seq_out;
    char v_c[256], v_s[256];
    uint8_t i_s[1024], i_c[1024];
    size_t i_s_len, i_c_len;
    uint8_t sk[64], pk[32];
    uint8_t pkt[BUF];       // the last payload from the client
    size_t pkt_len;
    uint32_t peer;          // the client's channel id
} srv_t;

static srv_t *sv;

static void srv_init(void)
{
    memset(sv, 0, sizeof *sv);
    uint8_t seed[32];
    for (int i = 0; i < 32; i++)
        seed[i] = (uint8_t)(100 + i);
    crypto_ed25519_key_pair(sv->sk, sv->pk, seed);
}

static void raw(const void *p, size_t n)
{
    memcpy(sv->out + sv->out_len, p, n);
    sv->out_len += n;
}

static void srv_send(const uint8_t *pay, size_t n)
{
    size_t base = (sv->enc_out ? 1 : 5) + n;
    size_t pad = 8 - base % 8;
    if (pad < 4)
        pad += 8;
    size_t len = 1 + n + pad;
    uint8_t *b = sv->out + sv->out_len;
    b[0] = (uint8_t)(len >> 24);
    b[1] = (uint8_t)(len >> 16);
    b[2] = (uint8_t)(len >> 8);
    b[3] = (uint8_t)len;
    b[4] = (uint8_t)pad;
    memcpy(b + 5, pay, n);
    memset(b + 5 + n, 0, pad);
    sv->out_len += 4 + len;
    if (sv->enc_out) {
        cipher_seal(&sv->c_out, sv->seq_out, b, len, b + 4 + len);
        sv->out_len += CIPHER_TAG_LEN;
    }
    sv->seq_out++;
}

static uint8_t wbuf[BUF];
static wire_writer_t msg(uint8_t m)
{
    wire_writer_t w;
    wire_writer_init(&w, wbuf, sizeof wbuf);
    put_u8(&w, m);
    return w;
}
static void send_w(wire_writer_t *w)
{
    srv_send(w->buf, w->len);
}

// The next packet from the client into sv->pkt; false when none is whole.
static bool srv_next(void)
{
    if (!sv->version_read) {
        uint8_t *nl = memchr(sv->in, '\n', sv->in_len);
        if (!nl)
            return false;
        size_t n = (size_t)(nl - sv->in);
        memcpy(sv->v_c, sv->in, n - 1);
        sv->v_c[n - 1] = '\0';
        memmove(sv->in, nl + 1, sv->in_len - n - 1);
        sv->in_len -= n + 1;
        sv->version_read = true;
    }
    if (sv->in_len < 4)
        return false;
    uint32_t len = sv->enc_in ? cipher_len(&sv->c_in, sv->seq_in, sv->in)
                              : (uint32_t)sv->in[0] << 24 | sv->in[1] << 16 | sv->in[2] << 8 | sv->in[3];
    size_t need = 4 + len + (sv->enc_in ? CIPHER_TAG_LEN : 0);
    if (sv->in_len < need)
        return false;
    if (sv->enc_in && cipher_open(&sv->c_in, sv->seq_in, sv->in, len, sv->in + 4 + len) != 0) {
        printf("fake server: bad MAC from client\n");
        failed++;
        return false;
    }
    sv->pkt_len = len - 1 - sv->in[4];
    memcpy(sv->pkt, sv->in + 5, sv->pkt_len);
    memmove(sv->in, sv->in + need, sv->in_len - need);
    sv->in_len -= need;
    sv->seq_in++;
    if (sv->pkt[0] == 21) {   // NEWKEYS: the client's direction is encrypted now
        sv->c_in = sv->next_in;
        sv->enc_in = true;
        if (sv->strict)
            sv->seq_in = 0;
    }
    return true;
}

// The next client packet must be message m: a reader after its number.
static wire_reader_t expect_line(uint8_t m, int line)
{
    wire_reader_t r;
    bool got = srv_next();
    if (!got || sv->pkt[0] != m) {
        failed++;
        printf("FAIL line %d: expected message %u from the client, got %s %u\n", line, m,
               got ? "message" : "nothing", got ? sv->pkt[0] : 0);
        wire_reader_init(&r, "", 0);
        r.error = true;
        return r;
    }
    passed++;
    wire_reader_init(&r, sv->pkt + 1, sv->pkt_len - 1);
    return r;
}
#define expect(m) expect_line(m, __LINE__)

static bool r_str_is(wire_reader_t *r, const char *s)
{
    const uint8_t *p;
    size_t n;
    get_string(r, &p, &n);
    return !r->error && n == strlen(s) && memcmp(p, s, n) == 0;
}

// Moves bytes both ways until neither side has any; the engine's result.
static int pump(ssh_t *c)
{
    int rc = 0;
    for (;;) {
        const uint8_t *p;
        size_t n = ssh_output(c, &p);
        memcpy(sv->in + sv->in_len, p, n);
        sv->in_len += n;
        ssh_output_done(c, n);
        if (sv->out_len == 0)
            break;
        size_t len = sv->out_len;
        sv->out_len = 0;
        static uint8_t tmp[BUF];
        memcpy(tmp, sv->out, len);
        for (size_t i = 0; i < len; i += chunk) {
            size_t k = len - i < chunk ? len - i : chunk;
            if (ssh_feed(c, tmp + i, k) != 0)
                rc = -1;
        }
    }
    return rc;
}

static void srv_hello(void)
{
    if (sv->pre)
        raw(sv->pre, strlen(sv->pre));
    snprintf(sv->v_s, sizeof sv->v_s, "%s", sv->version ? sv->version : "SSH-2.0-Fake_1.0");
    raw(sv->v_s, strlen(sv->v_s));
    raw("\r\n", 2);
    if (sv->ignore_first) {
        wire_writer_t w = msg(2);
        put_cstring(&w, "x");
        send_w(&w);
    }
    const char *kex = sv->kex ? sv->kex : "curve25519-sha256,kex-strict-s-v00@openssh.com";
    sv->strict = strstr(kex, "kex-strict-s-v00@openssh.com") != NULL;
    wire_writer_t w = msg(20);
    for (int i = 0; i < 16; i++)
        put_u8(&w, (uint8_t)i);
    put_cstring(&w, kex);
    put_cstring(&w, sv->hostkeys ? sv->hostkeys : "rsa-sha2-512,ssh-ed25519");
    const char *ciphers = sv->ciphers ? sv->ciphers : "aes128-ctr,chacha20-poly1305@openssh.com";
    put_cstring(&w, ciphers);
    put_cstring(&w, ciphers);
    put_cstring(&w, "umac-64@openssh.com");
    put_cstring(&w, "umac-64@openssh.com");
    put_cstring(&w, "none,zlib@openssh.com");
    put_cstring(&w, "none,zlib@openssh.com");
    put_cstring(&w, "");
    put_cstring(&w, "");
    put_bool(&w, false);
    put_u32(&w, 0);
    memcpy(sv->i_s, w.buf, w.len);
    sv->i_s_len = w.len;
    send_w(&w);
}

static size_t ed_blob(const uint8_t *p, size_t n, uint8_t *out)
{
    wire_writer_t w;
    wire_writer_init(&w, out, 128);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, p, n);
    return w.len;
}

// Reads the client's KEXINIT and ECDH_INIT, answers with the reply and NEWKEYS.
static void srv_kex_reply(void)
{
    wire_reader_t r = expect(20);
    memcpy(sv->i_c, sv->pkt, sv->pkt_len);
    sv->i_c_len = sv->pkt_len;
    r = expect(30);
    const uint8_t *q_c;
    size_t q_c_n;
    get_string(&r, &q_c, &q_c_n);
    CHECK(!r.error && q_c_n == 32);
    uint8_t seed[32], priv[32], q_s[32], k[32], h[32], ks[128], sig[64], sigblob[128], key[64];
    for (int i = 0; i < 32; i++)
        seed[i] = (uint8_t)(7 * i + 1);
    kex_keypair_from(seed, priv, q_s);
    CHECK(kex_shared(priv, q_c, k) == 0);
    size_t ks_n = ed_blob(sv->pk, 32, ks);
    kex_hash((kex_bytes_t){(uint8_t *)sv->v_c, strlen(sv->v_c)}, (kex_bytes_t){(uint8_t *)sv->v_s, strlen(sv->v_s)},
             (kex_bytes_t){sv->i_c, sv->i_c_len}, (kex_bytes_t){sv->i_s, sv->i_s_len}, (kex_bytes_t){ks, ks_n}, q_c,
             q_s, k, h);
    uint8_t signed_h[32];
    memcpy(signed_h, h, 32);
    if (sv->bad_sig)
        signed_h[0] ^= 1;
    crypto_ed25519_sign(sig, sv->sk, signed_h, 32);
    size_t sig_n = ed_blob(sig, 64, sigblob);
    wire_writer_t w = msg(31);
    put_string(&w, ks, ks_n);
    put_string(&w, q_s, 32);
    put_string(&w, sigblob, sig_n);
    send_w(&w);
    kex_derive(k, h, h, 'C', key);
    cipher_init(&sv->next_in, key);
    kex_derive(k, h, h, 'D', key);
    cipher_init(&sv->next_out, key);
    w = msg(21);
    send_w(&w);
    sv->c_out = sv->next_out;
    sv->enc_out = true;
    if (sv->strict)
        sv->seq_out = 0;
}

static ssh_opts_t default_opts(void)
{
    return (ssh_opts_t){.user = "me", .host = "box", .command = NULL, .pty = true, .term = "xterm", .cols = 80,
                        .rows = 24};
}

static bool next_is(ssh_t *c, ssh_event_t *ev, ssh_event_type_t type)
{
    if (!ssh_next_event(c, ev)) {
        printf("  no event (wanted %d)\n", type);
        return false;
    }
    if (ev->type != type)
        printf("  event %d (wanted %d)\n", ev->type, type);
    return ev->type == type;
}

// A new engine and server through the key exchange and the userauth
// service: the engine has sent "none"; the server has read it.
static ssh_t *connect_to(const ssh_opts_t *o)
{
    ssh_t *c = ssh_new(o);
    CHECK(c != NULL);
    srv_hello();
    CHECK(pump(c) == 0);
    srv_kex_reply();
    CHECK(pump(c) == 0);
    ssh_event_t ev;
    CHECK(next_is(c, &ev, SSH_EV_HOSTKEY));
    CHECK(ev.key_len == 51 && ev.key_type && strcmp(ev.key_type, "ssh-ed25519") == 0);
    CHECK(ev.fingerprint && strcmp(ev.fingerprint, HOST_FP) == 0);
    CHECK(ssh_hostkey_ok(c) == 0);
    pump(c);
    expect(21);
    wire_reader_t r = expect(5);
    CHECK(r_str_is(&r, "ssh-userauth"));
    wire_writer_t w = msg(6);
    put_cstring(&w, "ssh-userauth");
    send_w(&w);
    CHECK(pump(c) == 0);
    r = expect(50);
    CHECK(r_str_is(&r, "me") && r_str_is(&r, "ssh-connection") && r_str_is(&r, "none"));
    return c;
}

static void auth_failure(const char *methods)
{
    wire_writer_t w = msg(51);
    put_cstring(&w, methods);
    put_bool(&w, false);
    send_w(&w);
}

// From the "none" request to a granted session with id 5, window and max
// packet as given; READY is checked.
static void open_session(ssh_t *c, uint32_t window, uint32_t maxpkt)
{
    wire_writer_t w = msg(52);
    send_w(&w);
    CHECK(pump(c) == 0);
    wire_reader_t r = expect(90);
    CHECK(r_str_is(&r, "session"));
    sv->peer = get_u32(&r);
    CHECK(get_u32(&r) == 65536 && get_u32(&r) == 32768 && !r.error);
    w = msg(91);
    put_u32(&w, sv->peer);
    put_u32(&w, 5);
    put_u32(&w, window);
    put_u32(&w, maxpkt);
    send_w(&w);
    CHECK(pump(c) == 0);
}

static void reply(uint8_t m)   // CHANNEL_SUCCESS / FAILURE to our channel
{
    wire_writer_t w = msg(m);
    put_u32(&w, sv->peer);
    send_w(&w);
}

// A session without a pty running cmd, ready.
static ssh_t *session(const char *cmd, uint32_t window, uint32_t maxpkt)
{
    ssh_opts_t o = default_opts();
    o.pty = false;
    o.command = cmd;
    ssh_t *c = connect_to(&o);
    open_session(c, window, maxpkt);
    wire_reader_t r = expect(98);
    CHECK(get_u32(&r) == 5 && r_str_is(&r, "exec") && get_bool(&r) && r_str_is(&r, cmd));
    reply(99);
    CHECK(pump(c) == 0);
    ssh_event_t ev;
    CHECK(next_is(c, &ev, SSH_EV_READY));
    return c;
}

static void chan_data(uint8_t m, const char *text, size_t n)
{
    wire_writer_t w = msg(m);
    put_u32(&w, sv->peer);
    if (m == 95)
        put_u32(&w, 1);
    put_string(&w, text, n);
    send_w(&w);
}

// ---- the tests ----

static void test_happy(bool strict, const char *pre)
{
    srv_init();
    sv->pre = pre;
    if (!strict)
        sv->kex = "curve25519-sha256@libssh.org";
    ssh_opts_t o = default_opts();
    ssh_t *c = connect_to(&o);
    auth_failure("publickey,password");
    CHECK(pump(c) == 0);
    ssh_event_t ev;
    CHECK(next_is(c, &ev, SSH_EV_PROMPT));
    CHECK(ev.n_prompts == 1 && !ev.echo[0] && strcmp(ev.prompts[0], "me@box's password: ") == 0);
    const char *pw[] = {"secret"};
    CHECK(ssh_auth_answer(c, pw, 1) == 0);
    pump(c);
    wire_reader_t r = expect(50);
    CHECK(r_str_is(&r, "me") && r_str_is(&r, "ssh-connection") && r_str_is(&r, "password"));
    CHECK(!get_bool(&r) && r_str_is(&r, "secret"));

    open_session(c, 1000, 300);
    r = expect(98);
    CHECK(get_u32(&r) == 5 && r_str_is(&r, "pty-req") && get_bool(&r) && r_str_is(&r, "xterm"));
    CHECK(get_u32(&r) == 80 && get_u32(&r) == 24 && get_u32(&r) == 0 && get_u32(&r) == 0);
    const uint8_t *modes;
    size_t modes_n;
    get_string(&r, &modes, &modes_n);
    CHECK(!r.error && modes_n == 1 && modes[0] == 0 && r.pos == r.len);
    reply(99);
    CHECK(pump(c) == 0);
    r = expect(98);
    CHECK(get_u32(&r) == 5 && r_str_is(&r, "shell") && get_bool(&r));
    CHECK(!ssh_next_event(c, &ev));
    reply(99);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_READY));

    chan_data(94, "hello\r\n", 7);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_DATA) && ev.stream == 0 && ev.len == 7 && memcmp(ev.data, "hello\r\n", 7) == 0);
    CHECK(ssh_send(c, (const uint8_t *)"ls\r", 3) == 3);
    ssh_window_change(c, 100, 40);
    pump(c);
    r = expect(94);
    CHECK(get_u32(&r) == 5 && r_str_is(&r, "ls\r"));
    r = expect(98);
    CHECK(get_u32(&r) == 5 && r_str_is(&r, "window-change") && !get_bool(&r) && get_u32(&r) == 100 &&
          get_u32(&r) == 40);

    // A request name longer than the old 63-byte buffer still gets its FAILURE.
    wire_writer_t w = msg(98);
    put_u32(&w, sv->peer);
    put_cstring(&w, "an-unknown-request-name-that-is-far-longer-than-sixty-three-bytes-for-sure-yes-it-is");
    put_bool(&w, true);
    send_w(&w);
    CHECK(pump(c) == 0);
    r = expect(100);
    CHECK(get_u32(&r) == 5);

    w = msg(98);
    put_u32(&w, sv->peer);
    put_cstring(&w, "exit-status");
    put_bool(&w, false);
    put_u32(&w, 3);
    send_w(&w);
    w = msg(96);
    put_u32(&w, sv->peer);
    send_w(&w);
    w = msg(97);
    put_u32(&w, sv->peer);
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_EXIT) && ev.status == 3 && ev.signal == NULL);
    CHECK(next_is(c, &ev, SSH_EV_CLOSED));
    CHECK(ssh_done(c) && ssh_error(c)[0] == '\0');
    r = expect(97);
    CHECK(get_u32(&r) == 5);
    r = expect(1);
    CHECK(get_u32(&r) == 11);
    ssh_free(c);
}

// The engine fails before or during the key exchange with text in its error.
static void kex_fails(const char *text)
{
    ssh_t *c = ssh_new(&(ssh_opts_t){.user = "me"});
    srv_hello();
    int rc = pump(c);
    if (rc == 0 && sv->version_read == false)
        rc = pump(c);
    if (rc == 0) {
        srv_kex_reply();
        rc = pump(c);
    }
    CHECK(rc == -1 && ssh_done(c));
    CHECK_ERR(c, text);
    ssh_event_t ev;
    CHECK(!ssh_next_event(c, &ev));
    ssh_free(c);
}

static void test_version(void)
{
    srv_init();
    char junk[33 * 10 + 1] = "";
    for (int i = 0; i < 33; i++)
        strcat(junk, "junk line\n");
    sv->pre = junk;
    kex_fails("not an SSH server");

    srv_init();
    sv->version = "SSH-1.5-Old";
    kex_fails("not an SSH-2 server: SSH-1.5-Old");

    srv_init();
    char longline[300];
    memset(longline, 'x', 299);
    longline[299] = '\0';
    sv->pre = longline;
    kex_fails("line too long");
}

static void test_negotiation(void)
{
    srv_init();
    sv->hostkeys = "ssh-rsa,rsa-sha2-256";
    kex_fails("no common host key algorithm: server offers ssh-rsa,rsa-sha2-256");
    srv_init();
    sv->ciphers = "aes128-ctr,aes256-gcm@openssh.com";
    kex_fails("no common cipher: server offers aes128-ctr,aes256-gcm@openssh.com");
    srv_init();
    sv->kex = "diffie-hellman-group14-sha256";
    kex_fails("no common kex algorithm");
}

static void test_strict(void)
{
    srv_init();
    sv->ignore_first = true;
    kex_fails("strict key exchange");

    // Without strict KEX the early IGNORE is fine (and sequence numbers
    // are not reset: the connection works only if both sides agree).
    srv_init();
    sv->ignore_first = true;
    sv->kex = "curve25519-sha256";
    ssh_opts_t o = default_opts();
    ssh_t *c = connect_to(&o);
    CHECK(!ssh_done(c));
    ssh_free(c);
}

static void test_bad_packets(void)
{
    srv_init();
    sv->bad_sig = true;
    kex_fails("host key signature is wrong");

    // A packet longer than 35000 bytes, as the first packet.
    srv_init();
    ssh_t *c = ssh_new(&(ssh_opts_t){.user = "me"});
    raw("SSH-2.0-X\r\n\x00\x00\x9c\x48", 15);   // 40008
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "bad packet from server");
    ssh_free(c);

    // A tampered packet after NEWKEYS.
    srv_init();
    ssh_opts_t o = default_opts();
    c = connect_to(&o);
    auth_failure("password");
    sv->out[sv->out_len - 20] ^= 0x40;
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "bad packet from server (MAC)");
    ssh_free(c);
}

static void test_auth(void)
{
    ssh_event_t ev;
    // "none" is accepted at once: no prompt.
    srv_init();
    ssh_opts_t o = default_opts();
    ssh_t *c = connect_to(&o);
    wire_writer_t w = msg(52);
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(!ssh_next_event(c, &ev));
    expect(90);
    ssh_free(c);

    // The password refused three times.
    srv_init();
    c = connect_to(&o);
    const char *pw[] = {"wrong"};
    auth_failure("password");
    for (int i = 0; i < 3; i++) {
        CHECK(pump(c) == 0);
        if (i > 0)
            CHECK(next_is(c, &ev, SSH_EV_AUTH_FAILED) && ev.tries_left == 3 - i);
        CHECK(next_is(c, &ev, SSH_EV_PROMPT));
        CHECK(ssh_auth_answer(c, pw, 1) == 0);
        pump(c);
        expect(50);
        if (i < 2)
            auth_failure("password");
    }
    auth_failure("password");
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "Permission denied");
    expect(1);   // the engine said goodbye
    ssh_free(c);

    // Keyboard-interactive only; a banner with an ESC first; an empty
    // INFO_REQUEST answered at once.
    srv_init();
    c = connect_to(&o);
    w = msg(53);
    put_cstring(&w, "Welcome \x1b[2J\r\n");
    put_cstring(&w, "");
    send_w(&w);
    auth_failure("publickey,keyboard-interactive");
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_BANNER) && strcmp(ev.text, "Welcome ?[2J\r\n") == 0);
    wire_reader_t r = expect(50);
    CHECK(r_str_is(&r, "me") && r_str_is(&r, "ssh-connection") && r_str_is(&r, "keyboard-interactive") &&
          r_str_is(&r, "") && r_str_is(&r, ""));
    w = msg(60);
    put_cstring(&w, "");
    put_cstring(&w, "");
    put_cstring(&w, "");
    put_u32(&w, 0);
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(!ssh_next_event(c, &ev));
    r = expect(61);
    CHECK(get_u32(&r) == 0 && r.pos == r.len);
    w = msg(60);
    put_cstring(&w, "Login");
    put_cstring(&w, "Two questions");
    put_cstring(&w, "");
    put_u32(&w, 2);
    put_cstring(&w, "Password: ");
    put_bool(&w, false);
    put_cstring(&w, "Code: ");
    put_bool(&w, true);
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_PROMPT));
    CHECK(strcmp(ev.name, "Login") == 0 && strcmp(ev.instruction, "Two questions") == 0 && ev.n_prompts == 2);
    CHECK(strcmp(ev.prompts[0], "Password: ") == 0 && !ev.echo[0]);
    CHECK(strcmp(ev.prompts[1], "Code: ") == 0 && ev.echo[1]);
    const char *answers[] = {"pw", "123"};
    CHECK(ssh_auth_answer(c, answers, 2) == 0);
    pump(c);
    r = expect(61);
    CHECK(get_u32(&r) == 2 && r_str_is(&r, "pw") && r_str_is(&r, "123"));
    open_session(c, 1000, 1000);
    expect(98);
    ssh_free(c);

    // Only publickey.
    srv_init();
    c = connect_to(&o);
    auth_failure("publickey,hostbased");
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "server accepts none of our login methods: publickey,hostbased");
    ssh_free(c);

    // The server wants a new password.
    srv_init();
    c = connect_to(&o);
    auth_failure("password");
    pump(c);
    ssh_next_event(c, &ev);
    ssh_auth_answer(c, pw, 1);
    pump(c);
    expect(50);
    w = msg(60);
    put_cstring(&w, "Password expired");
    put_cstring(&w, "");
    send_w(&w);
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "the server wants a new password: not supported");
    ssh_free(c);
}

static void test_channel_refused(void)
{
    ssh_opts_t o = default_opts();
    // Open failure.
    srv_init();
    ssh_t *c = connect_to(&o);
    wire_writer_t w = msg(52);
    send_w(&w);
    pump(c);
    expect(90);
    w = msg(92);
    put_u32(&w, 0);
    put_u32(&w, 1);
    put_cstring(&w, "no sessions today");
    put_cstring(&w, "");
    send_w(&w);
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "the server refused the session: no sessions today");
    ssh_free(c);

    // pty refused.
    srv_init();
    c = connect_to(&o);
    open_session(c, 100, 100);
    expect(98);
    reply(100);
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "the server refused a pty");
    ssh_free(c);

    // exec refused.
    srv_init();
    o.pty = false;
    o.command = "uptime";
    c = connect_to(&o);
    open_session(c, 100, 100);
    expect(98);
    reply(100);
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "the server refused the command");
    ssh_free(c);
}

static void test_session(void)
{
    ssh_event_t ev;
    srv_init();
    ssh_t *c = session("cat", 100, 40);

    // Our sending stops at the server's window, split by its max packet.
    static uint8_t big[40000];
    for (size_t i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)i;
    CHECK(ssh_send(c, big, 250) == 100);
    CHECK(ssh_send(c, big + 100, 150) == 0);
    pump(c);
    size_t lens[3] = {40, 40, 20};
    for (int i = 0; i < 3; i++) {
        wire_reader_t r = expect(94);
        const uint8_t *p;
        size_t n;
        get_u32(&r);
        get_string(&r, &p, &n);
        CHECK(n == lens[i] && memcmp(p, big + 40 * i, n) == 0);
    }
    wire_writer_t w = msg(93);
    put_u32(&w, sv->peer);
    put_u32(&w, 1000);
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(ssh_send(c, big + 100, 150) == 150);
    pump(c);
    for (int i = 0; i < 4; i++)
        expect(94);

    // Our own window: an adjust once 32 KB came in.
    chan_data(94, (const char *)big, 20000);
    CHECK(pump(c) == 0);
    CHECK(!srv_next());
    chan_data(95, (const char *)big, 12768);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_DATA) && ev.stream == 0 && ev.len == 20000);
    CHECK(next_is(c, &ev, SSH_EV_DATA) && ev.stream == 1 && ev.len == 12768 && memcmp(ev.data, big, 12768) == 0);
    wire_reader_t r = expect(93);
    CHECK(get_u32(&r) == 5 && get_u32(&r) == 32768);

    // keepalive with want-reply, a global request, an unknown message.
    w = msg(98);
    put_u32(&w, sv->peer);
    put_cstring(&w, "keepalive@openssh.com");
    put_bool(&w, true);
    send_w(&w);
    w = msg(80);
    put_cstring(&w, "hostkeys-00@openssh.com");
    put_bool(&w, true);
    send_w(&w);
    uint32_t seq = sv->seq_out;
    w = msg(200);
    send_w(&w);
    CHECK(pump(c) == 0);
    r = expect(100);
    CHECK(get_u32(&r) == 5);
    expect(82);
    r = expect(3);
    CHECK(get_u32(&r) == seq);

    // EOF from us, then exit-signal.
    ssh_send_eof(c);
    CHECK(ssh_send(c, big, 1) == 0);
    pump(c);
    expect(96);
    w = msg(98);
    put_u32(&w, sv->peer);
    put_cstring(&w, "exit-signal");
    put_bool(&w, false);
    put_cstring(&w, "KILL");
    put_bool(&w, false);
    put_cstring(&w, "");
    put_cstring(&w, "");
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_EXIT) && ev.signal && strcmp(ev.signal, "KILL") == 0);

    // The server says goodbye.
    w = msg(1);
    put_u32(&w, 11);
    put_cstring(&w, "bye\x1b");
    put_cstring(&w, "");
    send_w(&w);
    CHECK(pump(c) == 0);
    CHECK(next_is(c, &ev, SSH_EV_CLOSED) && strcmp(ev.text, "bye?") == 0);
    CHECK(ssh_done(c));
    ssh_free(c);

    // Data beyond our window: 32000 leaves 33536 (no adjust yet), then 34000.
    srv_init();
    c = session("cat", 100, 100);
    chan_data(94, (const char *)big, 32000);
    CHECK(pump(c) == 0);
    CHECK(!srv_next());
    chan_data(94, (const char *)big, 34000);
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "more than the window");
    ssh_free(c);
}

static void test_rekey(void)
{
    srv_init();
    ssh_t *c = session("cat", 100, 100);
    srv_hello();   // a second KEXINIT (after the version line: skip it)
    // Drop the version line and its CR LF from the output: only the KEXINIT.
    size_t vlen = strlen(sv->v_s) + 2;
    memmove(sv->out, sv->out + vlen, sv->out_len - vlen);
    sv->out_len -= vlen;
    CHECK(pump(c) == -1);
    CHECK_ERR(c, "server asked to rekey: not supported");
    wire_reader_t r = expect(1);
    CHECK(get_u32(&r) == 3 && r_str_is(&r, "server asked to rekey: not supported"));
    ssh_free(c);
}

static void test_known_hosts(void)
{
    char name[KH_NAME_MAX];
    kh_host_name("pi.local", 22, name);
    CHECK(strcmp(name, "pi.local") == 0);
    kh_host_name("pi.local", 2222, name);
    CHECK(strcmp(name, "[pi.local]:2222") == 0);

    uint8_t blob[64], other[64];
    long n = b64_decode(HOST_B64, strlen(HOST_B64), blob, sizeof blob);
    CHECK(n == 51);
    memcpy(other, blob, 51);
    other[50] ^= 1;
    char other_b64[B64_LEN(51) + 1];
    b64_encode(other, 51, other_b64);

    const char *file =
        "# comment\n"
        "\n"
        "|1|abc=|def= ssh-ed25519 " HOST_B64 "\n"
        "@cert-authority *.lan ssh-ed25519 " HOST_B64 "\n"
        "garbage\n"
        "bad.host ssh-ed25519 !!!notbase64\n"
        "alpha,Pi.Local,beta ssh-ed25519 " HOST_B64 " me@laptop\n"
        "[pi.local]:2222 ssh-rsa AAAAB3NzaC1yc2E=\n"
        "rsaonly ssh-rsa AAAAB3NzaC1yc2E=\n"
        "changed\tssh-ed25519\t%s\r\n";
    char text[1024];
    snprintf(text, sizeof text, file, other_b64);
    CHECK(kh_check(text, "pi.local", "ssh-ed25519", blob, 51) == KH_OK);
    CHECK(kh_check(text, "beta", "ssh-ed25519", blob, 51) == KH_OK);
    CHECK(kh_check(text, "pi", "ssh-ed25519", blob, 51) == KH_UNKNOWN);
    CHECK(kh_check(text, "[pi.local]:2222", "ssh-ed25519", blob, 51) == KH_OTHER_TYPES);
    CHECK(kh_check(text, "rsaonly", "ssh-ed25519", blob, 51) == KH_OTHER_TYPES);
    CHECK(kh_check(text, "changed", "ssh-ed25519", blob, 51) == KH_CHANGED);
    CHECK(kh_check(text, "changed", "ssh-ed25519", other, 51) == KH_OK);
    CHECK(kh_check(text, "bad.host", "ssh-ed25519", blob, 51) == KH_UNKNOWN);
    CHECK(kh_check(text, "*.lan", "ssh-ed25519", blob, 51) == KH_UNKNOWN);
    CHECK(kh_check(text, "garbage", "ssh-ed25519", blob, 51) == KH_UNKNOWN);
    CHECK(kh_check("", "x", "ssh-ed25519", blob, 51) == KH_UNKNOWN);
    CHECK(kh_check("x ssh-ed25519 " HOST_B64, "x", "ssh-ed25519", blob, 51) == KH_OK);   // no final newline

    char line[256];
    size_t len = kh_line("[h]:2222", blob, 51, line, sizeof line);
    CHECK(len > 0 && strcmp(line, "[h]:2222 ssh-ed25519 " HOST_B64 "\n") == 0);
    CHECK(kh_check(line, "[h]:2222", "ssh-ed25519", blob, 51) == KH_OK);
    CHECK(kh_check(line, "h", "ssh-ed25519", blob, 51) == KH_UNKNOWN);
    CHECK(kh_line("h", blob, 51, line, 20) == 0);
}

int main(void)
{
    sv = calloc(1, sizeof *sv);
    size_t chunks[] = {1, 7, 4096};
    for (int i = 0; i < 3; i++) {
        chunk = chunks[i];
        test_happy(true, NULL);
        test_happy(false, "Hello, this is a banner line\r\nand another\n");
    }
    test_version();
    test_negotiation();
    test_strict();
    test_bad_packets();
    test_auth();
    test_channel_refused();
    chunk = 7;
    test_session();
    test_rekey();
    test_known_hosts();
    free(sv);
    printf("test_ssh_proto: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
