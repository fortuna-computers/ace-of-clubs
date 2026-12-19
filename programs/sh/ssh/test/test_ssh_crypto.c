// Host test for the SSH client's crypto (task 8.12a): sha256.c, wire.c,
// cipher.c, kex.c, b64.c and the Monocypher calls they use.
//
// The cipher, kex_hash, kex_derive and host-key signature vectors were made
// once with Python's cryptography package (43.0.0) and hashlib, with this
// script (ChaCha20's 16-byte IV there is a 64-bit little-endian counter then
// the 64-bit nonce, the layout of the original ChaCha20 that OpenSSH uses):
//
//   import hashlib, struct
//   from cryptography.hazmat.primitives.ciphers import Cipher, algorithms
//   from cryptography.hazmat.primitives.poly1305 import Poly1305
//   from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
//   from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
//   def chacha(key, seq, ctr, data):
//       iv = struct.pack('<Q', ctr) + struct.pack('>Q', seq)   # 64-bit counter, 64-bit nonce
//       return Cipher(algorithms.ChaCha20(key, iv), None).encryptor().update(data)
//   def c(b): return ', '.join('0x%02x' % x for x in b)
//   def s(b): return struct.pack('>I', len(b)) + b
//   def mpint(b):
//       b = b.lstrip(b'\0')
//       if b and b[0] & 0x80: b = b'\0' + b
//       return s(b)
//   # cipher: key = bytes 0..63, seq 7, packet length 28
//   key = bytes(range(64)); k2, k1 = key[:32], key[32:]
//   seq = 7
//   plain = struct.pack('>I', 28) + bytes([6]) + b'hello, ssh world!!!!!' + bytes(6)
//   assert len(plain) == 32
//   enc = chacha(k1, seq, 0, plain[:4]) + chacha(k2, seq, 1, plain[4:])
//   pk = chacha(k2, seq, 0, bytes(32))
//   tag = Poly1305.generate_tag(pk, enc)
//   print('cipher plain', c(plain)); print('cipher enc', c(enc)); print('cipher tag', c(tag))
//   # kex: RFC 7748 6.1 keys
//   a = bytes.fromhex('77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a')
//   b = bytes.fromhex('5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb')
//   A = X25519PrivateKey.from_private_bytes(a); B = X25519PrivateKey.from_private_bytes(b)
//   qc = A.public_key().public_bytes_raw(); qs = B.public_key().public_bytes_raw()
//   k = A.exchange(B.public_key())
//   hk = Ed25519PrivateKey.from_private_bytes(bytes(range(100,132)))
//   hpub = hk.public_key().public_bytes_raw()
//   ks = s(b'ssh-ed25519') + s(hpub)
//   vc = b'SSH-2.0-AceSSH_0.1'; vs = b'SSH-2.0-OpenSSH_9.6'
//   ic = bytes([20]) + bytes(range(16)) + b'client kexinit'
//   is_ = bytes([20]) + bytes(range(16, 32)) + b'server kexinit, longer'
//   h = hashlib.sha256(s(vc)+s(vs)+s(ic)+s(is_)+s(ks)+s(qc)+s(qs)+mpint(k)).digest()
//   k1_ = hashlib.sha256(mpint(k)+h+b'C'+h).digest()
//   k2_ = hashlib.sha256(mpint(k)+h+k1_).digest()
//   sig = hk.sign(h)
//   print('hostpub', c(hpub)); print('H', c(h)); print('derive C', c(k1_+k2_)); print('sig', c(sig))
//   print('ks len', len(ks))
//
// The fingerprint vector: a key made with `ssh-keygen -t ed25519` and the
// output of `ssh-keygen -lf` on it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "b64.h"
#include "fingerprint.h"
#include "cipher.h"
#include "kex.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "sha256.h"
#include "wire.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// Hex text to bytes; returns the byte count.
static size_t unhex(const char *hex, uint8_t *out)
{
    size_t n = 0;
    for (; hex[0] && hex[1]; hex += 2) {
        unsigned v;
        sscanf(hex, "%2x", &v);
        out[n++] = (uint8_t)v;
    }
    return n;
}

static int hash_is(const void *data, size_t n, const char *hex)
{
    uint8_t got[SHA256_LEN], want[SHA256_LEN];
    sha256(data, n, got);
    unhex(hex, want);
    return memcmp(got, want, SHA256_LEN) == 0;
}

static void test_sha256(void)
{
    CHECK(hash_is("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK(hash_is("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    const char *m448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(hash_is(m448, strlen(m448), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));

    // One million 'a', fed in odd-sized pieces (1, 2, ... 127 bytes, again).
    static uint8_t a[127];
    memset(a, 'a', sizeof a);
    sha256_t s;
    sha256_init(&s);
    size_t left = 1000000;
    for (size_t piece = 1; left > 0; piece = piece % 127 + 1) {
        size_t n = piece < left ? piece : left;
        sha256_update(&s, a, n);
        left -= n;
    }
    uint8_t got[SHA256_LEN], want[SHA256_LEN];
    sha256_final(&s, got);
    unhex("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", want);
    CHECK(memcmp(got, want, SHA256_LEN) == 0);
}

static void test_x25519(void)
{
    uint8_t a_seed[32], b_seed[32], a_priv[32], a_pub[32], b_priv[32], b_pub[32];
    uint8_t want[32], k1[32], k2[32];
    unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a_seed);
    unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b_seed);
    kex_keypair_from(a_seed, a_priv, a_pub);
    kex_keypair_from(b_seed, b_priv, b_pub);
    unhex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", want);
    CHECK(memcmp(a_pub, want, 32) == 0);
    unhex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f", want);
    CHECK(memcmp(b_pub, want, 32) == 0);
    unhex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", want);
    CHECK(kex_shared(a_priv, b_pub, k1) == 0 && memcmp(k1, want, 32) == 0);
    CHECK(kex_shared(b_priv, a_pub, k2) == 0 && memcmp(k2, want, 32) == 0);
    uint8_t zero[32] = {0};
    CHECK(kex_shared(a_priv, zero, k1) == -1);

    // kex_keypair draws from getentropy: two pairs differ.
    uint8_t p1[32], q1[32], p2[32], q2[32];
    CHECK(kex_keypair(p1, q1) == 0 && kex_keypair(p2, q2) == 0 && memcmp(q1, q2, 32) != 0);
}

static void test_ed25519(void)
{
    uint8_t pub[32], sig[64], msg = 0x72;
    // RFC 8032 7.1, test 1 (empty message) and test 2 (one byte).
    unhex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", pub);
    unhex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555f"
          "b8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b", sig);
    CHECK(crypto_ed25519_check(sig, pub, NULL, 0) == 0);
    unhex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", pub);
    unhex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da08"
          "5ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00", sig);
    CHECK(crypto_ed25519_check(sig, pub, &msg, 1) == 0);
    sig[10] ^= 0x04;
    CHECK(crypto_ed25519_check(sig, pub, &msg, 1) != 0);
}

static const char CIPHER_PLAIN[] = "0000001c0668656c6c6f2c2073736820776f726c642121212121000000000000";
static const char CIPHER_ENC[] = "a39afcb62e2e702f22ec067e1f1ed3d0a0e0a140509311175fc23d83406a1bdf";
static const char CIPHER_TAG[] = "13c58dff923d2948b395751d1177116a";

static void test_cipher(void)
{
    uint8_t key[64], plain[32], enc[32], tag[16], buf[32], got_tag[16];
    for (int i = 0; i < 64; i++)
        key[i] = (uint8_t)i;
    CHECK(unhex(CIPHER_PLAIN, plain) == 32);
    unhex(CIPHER_ENC, enc);
    unhex(CIPHER_TAG, tag);
    cipher_t c;
    cipher_init(&c, key);

    // Known answer, both ways (packet: 4 length bytes + 28).
    memcpy(buf, plain, 32);
    cipher_seal(&c, 7, buf, 28, got_tag);
    CHECK(memcmp(buf, enc, 32) == 0 && memcmp(got_tag, tag, 16) == 0);
    CHECK(cipher_len(&c, 7, enc) == 28);
    CHECK(cipher_open(&c, 7, buf, 28, tag) == 0 && memcmp(buf, plain, 32) == 0);

    // A flipped bit in the length, the payload or the tag fails, and leaves
    // the buffer as it was; so does the wrong sequence number.
    int bad[] = {0, 2, 3, 4, 20, 31};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memcpy(buf, enc, 32);
        buf[bad[i]] ^= 0x01;
        CHECK(cipher_open(&c, 7, buf, 28, tag) == -1 && buf[bad[i]] == (enc[bad[i]] ^ 0x01));
    }
    memcpy(buf, enc, 32);
    memcpy(got_tag, tag, 16);
    got_tag[15] ^= 0x80;
    CHECK(cipher_open(&c, 7, buf, 28, got_tag) == -1);
    CHECK(cipher_open(&c, 8, buf, 28, tag) == -1 && memcmp(buf, enc, 32) == 0);

    // seq 0 and 1 encrypt the same packet differently; each round trips.
    uint8_t b0[32], b1[32], t0[16], t1[16];
    memcpy(b0, plain, 32);
    memcpy(b1, plain, 32);
    cipher_seal(&c, 0, b0, 28, t0);
    cipher_seal(&c, 1, b1, 28, t1);
    CHECK(memcmp(b0, b1, 32) != 0 && memcmp(t0, t1, 16) != 0);
    CHECK(cipher_open(&c, 1, b1, 28, t1) == 0 && memcmp(b1, plain, 32) == 0);

    // A zero-length payload (only the length field).
    uint8_t z[4] = {0, 0, 0, 0}, zt[16];
    cipher_seal(&c, 3, z, 0, zt);
    CHECK(cipher_len(&c, 3, z) == 0 && cipher_open(&c, 3, z, 0, zt) == 0 && z[3] == 0);

    cipher_wipe(&c);
    uint8_t zero[sizeof c] = {0};
    CHECK(memcmp(&c, zero, sizeof c) == 0);
}

static int mpint_is(const char *in_hex, const char *want_hex)
{
    uint8_t in[16], want[24], buf[24];
    size_t n = unhex(in_hex, in), want_n = unhex(want_hex, want);
    wire_writer_t w;
    wire_writer_init(&w, buf, sizeof buf);
    put_mpint_be(&w, in, n);
    return !w.error && w.len == want_n && memcmp(buf, want, want_n) == 0;
}

static void test_wire(void)
{
    // mpint (RFC 4251 section 5 examples, plus leading zeros).
    CHECK(mpint_is("", "00000000"));
    CHECK(mpint_is("0000", "00000000"));
    CHECK(mpint_is("7f", "000000017f"));
    CHECK(mpint_is("80", "000000020080"));
    CHECK(mpint_is("00000980", "000000020980"));
    CHECK(mpint_is("09a378f9b2e332a7", "0000000809a378f9b2e332a7"));

    // Writer: values, then overflow sets the flag and writes nothing.
    uint8_t buf[16];
    wire_writer_t w;
    wire_writer_init(&w, buf, sizeof buf);
    put_u8(&w, 0x14);
    put_bool(&w, 1);
    put_u32(&w, 0x01020304);
    put_cstring(&w, "ab");
    CHECK(!w.error && w.len == 12 && memcmp(buf, "\x14\x01\x01\x02\x03\x04\x00\x00\x00\x02" "ab", 12) == 0);
    put_u64(&w, 1);   // 8 more bytes: does not fit
    CHECK(w.error && w.len == 12);
    put_u8(&w, 1);    // stays failed
    CHECK(w.error && w.len == 12);
    wire_writer_init(&w, buf, sizeof buf);
    put_u64(&w, 0x0102030405060708ULL);
    CHECK(!w.error && memcmp(buf, "\x01\x02\x03\x04\x05\x06\x07\x08", 8) == 0);

    // Reader: values, then every getter's overrun sets the flag and gives zeros.
    static const uint8_t msg[] = {0x14, 0x02, 0, 0, 1, 0, 0, 0, 0, 3, 'x', 'y', 'z', 0, 0, 0, 2, 'h', 'i'};
    wire_reader_t r;
    wire_reader_init(&r, msg, sizeof msg);
    const uint8_t *p;
    size_t n;
    char s[8];
    CHECK(get_u8(&r) == 0x14 && get_bool(&r) && get_u32(&r) == 0x100);
    get_string(&r, &p, &n);
    CHECK(!r.error && n == 3 && memcmp(p, "xyz", 3) == 0 && p == msg + 10);
    get_cstring(&r, s, sizeof s);
    CHECK(!r.error && strcmp(s, "hi") == 0 && r.pos == sizeof msg);
    CHECK(get_u8(&r) == 0 && r.error);
    wire_reader_init(&r, msg, 1);
    CHECK(get_bool(&r) && !get_bool(&r) && r.error);
    wire_reader_init(&r, msg, 3);
    CHECK(get_u32(&r) == 0 && r.error);
    wire_reader_init(&r, msg + 6, 6);   // length 3, only 2 bytes there
    get_string(&r, &p, &n);
    CHECK(r.error && n == 0);
    wire_reader_init(&r, msg + 6, 7);
    get_cstring(&r, s, 3);              // "xyz" does not fit in 3 bytes
    CHECK(r.error && s[0] == '\0');
    static const uint8_t nul[] = {0, 0, 0, 2, 'a', 0};
    wire_reader_init(&r, nul, sizeof nul);
    get_cstring(&r, s, sizeof s);
    CHECK(r.error && s[0] == '\0');
    static const uint8_t huge[] = {0xff, 0xff, 0xff, 0xff, 'a'};
    wire_reader_init(&r, huge, sizeof huge);
    get_string(&r, &p, &n);
    CHECK(r.error && n == 0);

    // Name-lists: the client's order wins.
    const char *list = "curve25519-sha256,curve25519-sha256@libssh.org,ext-info-c";
    CHECK(namelist_has(list, strlen(list), "ext-info-c"));
    CHECK(namelist_has(list, strlen(list), "curve25519-sha256"));
    CHECK(!namelist_has(list, strlen(list), "curve25519"));
    CHECK(!namelist_has(list, strlen(list), "sha256"));
    CHECK(!namelist_has("", 0, "a"));
    char out[32];
    const char *client = "chacha20-poly1305@openssh.com,aes128-ctr";
    const char *server = "aes128-ctr,chacha20-poly1305@openssh.com";
    CHECK(namelist_first_common(client, strlen(client), server, strlen(server), out, sizeof out)
          && strcmp(out, "chacha20-poly1305@openssh.com") == 0);
    CHECK(namelist_first_common(server, strlen(server), client, strlen(client), out, sizeof out)
          && strcmp(out, "aes128-ctr") == 0);
    CHECK(!namelist_first_common("a,b", 3, "c,d", 3, out, sizeof out) && out[0] == '\0');
    CHECK(!namelist_first_common("", 0, "", 0, out, sizeof out));
}

static const char HOSTPUB[] = "0bbc346a57667c380120bd9c7fd7e51d2c5fdfea37cd2f5bf405b2c6bf6f2d78";
static const char H_WANT[] = "b1b3c1c86d8b16d8411abf601862582ae0ef10d79f8c99da4f1a500e3f9c9901";
static const char DERIVE_C[] =
    "cadb2a8b23422e33ff34b22b3f1c12f98900b65d0cb75804526eb5fc2897ef95"
    "35efe2930ced07f63e20d6b8c82910728603fff474c1f39e34ab6c15076520ad";
static const char SIG[] =
    "932e6e4b8f8acf2edc93772c4907c86e9f2ab972c61924ffe80ccb9ff9f9f0d6"
    "744a6a281133779d95288d178c8b1d8df3265fb8ee433c81831c43423e51e80b";

static kex_bytes_t bytes(const void *p, size_t n)
{
    return (kex_bytes_t){p, n};
}

// An ssh-ed25519 blob: string "ssh-ed25519", string part.
static size_t ed_blob(const uint8_t *part, size_t n, uint8_t *out, size_t cap)
{
    wire_writer_t w;
    wire_writer_init(&w, out, cap);
    put_cstring(&w, "ssh-ed25519");
    put_string(&w, part, n);
    return w.len;
}

static void test_kex(void)
{
    uint8_t a_seed[32], b_seed[32], a_priv[32], q_c[32], b_priv[32], q_s[32], k[32];
    unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a_seed);
    unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b_seed);
    kex_keypair_from(a_seed, a_priv, q_c);
    kex_keypair_from(b_seed, b_priv, q_s);
    CHECK(kex_shared(a_priv, q_s, k) == 0);

    uint8_t hostpub[32], k_s[64], i_c[64], i_s[64], h[32], want[64];
    unhex(HOSTPUB, hostpub);
    size_t k_s_n = ed_blob(hostpub, 32, k_s, sizeof k_s);
    CHECK(k_s_n == 51);
    size_t i_c_n = 0, i_s_n = 0;
    i_c[i_c_n++] = 20;
    for (int i = 0; i < 16; i++)
        i_c[i_c_n++] = (uint8_t)i;
    memcpy(i_c + i_c_n, "client kexinit", 14);
    i_c_n += 14;
    i_s[i_s_n++] = 20;
    for (int i = 16; i < 32; i++)
        i_s[i_s_n++] = (uint8_t)i;
    memcpy(i_s + i_s_n, "server kexinit, longer", 22);
    i_s_n += 22;
    const char *v_c = "SSH-2.0-AceSSH_0.1", *v_s = "SSH-2.0-OpenSSH_9.6";
    kex_hash(bytes(v_c, strlen(v_c)), bytes(v_s, strlen(v_s)), bytes(i_c, i_c_n), bytes(i_s, i_s_n),
             bytes(k_s, k_s_n), q_c, q_s, k, h);
    unhex(H_WANT, want);
    CHECK(memcmp(h, want, 32) == 0);

    uint8_t key[64];
    kex_derive(k, h, h, 'C', key);
    unhex(DERIVE_C, want);
    CHECK(memcmp(key, want, 64) == 0);
    uint8_t key_d[64];
    kex_derive(k, h, h, 'D', key_d);
    CHECK(memcmp(key, key_d, 64) != 0);

    // The host key signed H; malformed blobs and a wrong H fail.
    uint8_t sig[64], sig_blob[96];
    unhex(SIG, sig);
    size_t sig_n = ed_blob(sig, 64, sig_blob, sizeof sig_blob);
    CHECK(hostkey_verify(bytes(k_s, k_s_n), bytes(sig_blob, sig_n), h) == 0);
    h[0] ^= 1;
    CHECK(hostkey_verify(bytes(k_s, k_s_n), bytes(sig_blob, sig_n), h) == -1);
    h[0] ^= 1;
    CHECK(hostkey_verify(bytes(k_s, k_s_n - 1), bytes(sig_blob, sig_n), h) == -1);   // short
    CHECK(hostkey_verify(bytes(k_s, k_s_n), bytes(sig_blob, sig_n - 1), h) == -1);
    k_s[4] = 'S';                                                                    // other name
    CHECK(hostkey_verify(bytes(k_s, k_s_n), bytes(sig_blob, sig_n), h) == -1);
    k_s[4] = 's';
    uint8_t long_ks[64];
    memcpy(long_ks, k_s, k_s_n);
    long_ks[k_s_n] = 0;                                                              // trailing byte
    CHECK(hostkey_verify(bytes(long_ks, k_s_n + 1), bytes(sig_blob, sig_n), h) == -1);
    sig_n = ed_blob(sig, 63, sig_blob, sizeof sig_blob);                             // 63-byte sig
    CHECK(hostkey_verify(bytes(k_s, k_s_n), bytes(sig_blob, sig_n), h) == -1);
}

static void test_b64(void)
{
    // RFC 4648 section 10, 0 to 5 bytes and back.
    static const char *want[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE="};
    const char *foo = "fooba";
    for (size_t n = 0; n <= 5; n++) {
        char out[16];
        uint8_t back[8];
        CHECK(b64_encode((const uint8_t *)foo, n, out) == strlen(want[n]) && strcmp(out, want[n]) == 0);
        CHECK(b64_decode(out, strlen(out), back, sizeof back) == (long)n && memcmp(back, foo, n) == 0);
    }
    uint8_t back[8];
    CHECK(b64_decode("Zm9vYg", 6, back, sizeof back) == 4);   // padding optional
    CHECK(b64_decode("Zm9v!g==", 8, back, sizeof back) == -1);
    CHECK(b64_decode("Zm9vY", 5, back, sizeof back) == -1);   // bad length
    CHECK(b64_decode("Z===", 4, back, sizeof back) == -1);
    CHECK(b64_decode("Zm9v", 4, back, 2) == -1);              // out too small

    // The key's blob from its .pub line, and ssh-keygen -lf's fingerprint.
    const char *pub = "AAAAC3NzaC1lZDI1NTE5AAAAIO/07lcV/OqEUqrh2Do9eUFUCfnbNZWauVaLQ4k/9x8Z";
    uint8_t blob[64];
    long n = b64_decode(pub, strlen(pub), blob, sizeof blob);
    CHECK(n == 51);
    char fp[FINGERPRINT_LEN];
    fingerprint(blob, (size_t)n, fp);
    CHECK(strcmp(fp, "SHA256:LolhNf9p1JgLflm57Xmqv2nAw1XMqqYPoGTyc3I/5bo") == 0);
}

int main(void)
{
    test_sha256();
    test_x25519();
    test_ed25519();
    test_cipher();
    test_wire();
    test_kex();
    test_b64();
    printf("test_ssh_crypto: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
