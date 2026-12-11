# Plan: SSH crypto and `getentropy` (task 8.12a)

First of three tasks for the SSH client (8.12). 8.12b (`ssh-proto.md`) builds the
protocol on this; 8.12c (`ssh-client.md`) builds the `ssh` program. Key login and
`ssh-keygen` are a later task (8.12d, not planned).
Decisions: DECISIONS "SSH client (8.12)" (Andre, 2026-12-11). Read it first.

## Goal

1. Programs get a secure random source: `getentropy(buf, len)` (POSIX 2024).
2. The crypto the SSH client needs, as pure C with no syscalls (beyond
   `getentropy` in one place), host-tested in `make test`:
   Monocypher 4.0.2 (vendored, upstream unchanged) for X25519, Ed25519,
   ChaCha20 and Poly1305; our own SHA-256; the
   `chacha20-poly1305@openssh.com` packet cipher; the curve25519-sha256 exchange
   hash and key derivation; base64 and host-key fingerprints; a bounds-checked
   SSH wire-format buffer.

Nothing user-visible besides `getentropy`. No `ssh` program yet.

## Decisions taken (from the interview)

- Our own SSH client on Monocypher (CC0 / BSD-2, approved as a new dependency).
  Only the modern subset: kex `curve25519-sha256`, host key `ssh-ed25519`,
  cipher `chacha20-poly1305@openssh.com`.
- `getentropy` backed by the hardware RNG (`esp_fill_random`). Wi-Fi is on
  whenever `ssh` runs, so the RNG is truly random then (the radio is an entropy
  source; without it the RNG is only seeded at boot by the SAR ADC). No
  `/dev/random` for now.

## Steps

1. **`getentropy` in the ABI.**
   - `kernel/proc/proc_libc.c`: `int proc_getentropy(void *buf, size_t len)`.
     `len > 256` → errno EINVAL (POSIX; ESP-IDF's own `getentropy` says EIO, so
     don't pass it through); `buf == NULL` → EFAULT (only when `len > 0`);
     else `esp_fill_random(buf, len)`, return 0. Set errno the way the file's
     other calls do.
   - `sdk/symbols.txt`: `getentropy  proc_getentropy  # <unistd.h>; hardware RNG, max 256 bytes (task 8.12a)`
     (only add lines: the ABI rule at the top of the file).
   - The declaration comes from newlib's `<sys/unistd.h>` under `__BSD_VISIBLE`,
     which `-std=gnu23` sets: check that a program including `<unistd.h>` sees it
     with no warning. If not, add it to an SDK header and say why.
   - `.claude/modules/kernel/syscalls.md`: add `getentropy` to the ABI list.
   - `programs/tests/acetest/`: checks: 0 bytes → 0; 256 → 0; 257 → -1 EINVAL;
     NULL with 16 → -1 EFAULT; two 32-byte draws differ; a 32-byte draw is not
     all zero. (acetest runs in `programs.t`; update the check count there if it
     is matched.)

2. **Monocypher**, vendored in `sdk/monocypher/` (a library other programs may
   link later, like `sdk/vterm/`): `monocypher.c`, `monocypher.h`,
   `monocypher-ed25519.c`, `monocypher-ed25519.h` (from the tarball's `src/`
   and `src/optional/`), `LICENCE.md`, and a short `README` saying the version,
   the URL (`https://monocypher.org/download/monocypher-4.0.2.tar.gz`), the
   tarball's SHA-256 and "upstream unchanged". Check the tarball's signature or
   checksum against the site before committing. The Ed25519 we need is the
   optional SHA-512 one (`crypto_ed25519_check`), not the core BLAKE2b one.
   ChaCha20 for OpenSSH is the original 64-bit-nonce variant:
   `crypto_chacha20_djb`.

3. **`programs/ssh/sha256.c/.h`**: our own FIPS 180-4 SHA-256 with an
   incremental API (`sha256_init`, `sha256_update`, `sha256_final`) and a
   one-shot `sha256()`. About 120 lines.

4. **`programs/ssh/wire.c/.h`**: SSH data types (RFC 4251 section 5).
   - Writer over a caller buffer with a capacity and an overflow flag:
     `put_u8`, `put_bool`, `put_u32`, `put_u64`, `put_string(p, n)`,
     `put_cstring`, `put_mpint_be(bytes, n)` (unsigned big-endian bytes →
     mpint: strip leading zeros, add a 0x00 byte when the top bit is set,
     zero → empty string).
   - Reader over a byte range with an error flag: `get_u8`, `get_bool`,
     `get_u32`, `get_string(&p, &n)` (points into the buffer, no copy),
     `get_cstring` into a bounded buffer. Any overrun sets the flag and returns
     zeros; callers check the flag once at the end of a message.
   - `namelist_has(list, n, name)` and `namelist_first_common(client, server)`
     (client's order wins, RFC 4253 7.1).

5. **`programs/ssh/cipher.c/.h`**: `chacha20-poly1305@openssh.com`
   (OpenSSH's `PROTOCOL.chacha20poly1305`). Key is 64 bytes: K_2 (main) =
   bytes 0-31, K_1 (length) = bytes 32-63. Nonce = the packet sequence number
   as a big-endian u64.
   - `cipher_init(c, key64)`.
   - `cipher_len(c, seq, enc4)` → the plain packet length (ChaCha20 K_1,
     counter 0).
   - `cipher_open(c, seq, buf, len, tag)` → 0 or -1: Poly1305 key = the first
     32 bytes of ChaCha20 K_2 counter 0; tag over the 4 encrypted length bytes
     + the encrypted payload; constant-time compare (`crypto_verify16`); only
     then decrypt the payload in place with K_2 counter 1.
   - `cipher_seal(c, seq, buf, len, tag_out)` the other way.
   - Wipe keys on `cipher_wipe` (`crypto_wipe`).

6. **`programs/ssh/kex.c/.h`** (math only; the message flow is 8.12b):
   - `kex_keypair(priv, pub)`: 32 bytes from `getentropy`, X25519 public key.
     The only place with a syscall; host tests replace it with a test seam (a
     function pointer or a separate `kex_keypair_from(seed)`).
   - `kex_shared(priv, peer_pub, k)` → -1 when the result is all zeros
     (RFC 7748 6.1, RFC 8731 3).
   - `kex_hash(v_c, v_s, i_c, i_s, k_s, q_c, q_s, k, h)`: SHA-256 over the
     strings V_C, V_S, I_C, I_S, K_S, Q_C, Q_S and mpint K (RFC 8731 3: K's 32
     bytes read as an unsigned big-endian number). V_* without CR LF; I_* the
     whole KEXINIT payloads.
   - `kex_derive(k, h, session_id, letter, out64)`: RFC 4253 7.2,
     `HASH(mpint K || H || letter || session_id)` then extended with
     `HASH(mpint K || H || K1)` to 64 bytes. Letters: 'C' client→server key,
     'D' server→client key (the IVs and MAC keys are unused with this cipher).
   - `hostkey_verify(k_s, sig_blob, h)` → 0 / -1: parses K_S as
     `string "ssh-ed25519", string pub32` and the signature as
     `string "ssh-ed25519", string sig64`, then `crypto_ed25519_check(sig, pub, h, 32)`.

7. **`programs/ssh/b64.c/.h`**: base64 encode / decode (decode rejects bad
   characters), and `fingerprint(blob, n, out)` → `SHA256:` + unpadded base64
   of SHA-256(blob), as `ssh-keygen -l` prints it.

8. **Host tests.** `programs/ssh/test/test_ssh_crypto.c`, a rule in
   `kernel/Makefile` like `test_telnet_proto`'s (Monocypher compiled with
   `-w`, our files with `HOST_CFLAGS`):
   - SHA-256: NIST vectors ("", "abc", the 448-bit message, one million 'a'
     fed in odd-sized pieces).
   - X25519: RFC 7748 6.1 (Alice/Bob keys and shared secret); an all-zero peer
     key → -1.
   - Ed25519: RFC 8032 7.1 test 1 and test 2 verify; one flipped bit fails.
   - Cipher: a known-answer vector made once with Python's `cryptography`
     (installed on the Pi, 48.0.1: ChaCha20 with a 64-bit nonce + Poly1305,
     built per PROTOCOL.chacha20poly1305) and pasted into the test with the
     script in a comment; round trip; a flipped bit in the length, the payload
     or the tag fails `cipher_open`; seq 0 vs 1 give different output.
   - mpint: 0, 0x7f, 0x80 (gets 0x00), leading zeros stripped.
   - kex_hash / kex_derive: a vector computed with the same Python script from
     fixed inputs.
   - wire: every getter's overrun sets the flag; name-list choice
     (client order wins, no common → none).
   - base64 round trips (0-5 bytes); fingerprint of a known `ssh-ed25519`
     key equals `ssh-keygen -lf` on the Pi's output (paste both).
   - `make test` passes.

9. **Board**: `BOARD_TEST_ARGS="programs" make board-test` (acetest's
   `getentropy` checks) plus `make test`.

10. **Docs in the same commit**: start an "SSH client (8.12)" section in
    `.claude/modules/kernel/networking.md` with a Code map of
    `programs/ssh/` and `sdk/monocypher/` (file → one-line purpose); 8.12b
    and 8.12c add their files to it.

## Tests summary

`make test` (`test_ssh_crypto`), acetest's `getentropy` checks on the board.

## Open

- Post-quantum kex (`mlkem768x25519-sha256`, OpenSSH 10's default) is not
  offered; OpenSSH still accepts curve25519-sha256. Later, if wanted.
- `/dev/random` for scripts: later, if a need shows up.
