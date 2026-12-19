# Plan: SSH server engine (14.12a, 14.12b1, 14.12b2)

## Goal
Lay the base for `sshd` (the program is 14.12c, plan `sshd.md`):
- 14.12a: the SSH code that the client and server share moves to a private library, `programs/lib/ssh/`. The `ssh` client works exactly as before.
- 14.12b1: an I/O-free **server** engine, transport layer: version exchange, server-side key exchange, and host-key signing. It also reads and writes the host key file format.
- 14.12b2: the server engine's login (publickey, password) and its one session channel.

Each subtask is one tested commit. Host tests only; no board run is needed until 14.12c.

## Decisions
See networking.md "SSH server (14.12) planned" (`.claude/modules/kernel/networking.md`, Decisions), and the client's entries "SSH client (8.12) planned" and "SSH client as built (8.12a-c)". What the code needs and the entries don't say:
- The library is private, like `programs/lib/remote/`: compiled into each program through `program_sources_*` in `kernel/main/rom.cmake`, not packed in `/sys`, not public SDK. The `lib` folder is already skipped as a program (`kernel/main/rom.cmake:80-84` shows the remote pattern).
- Monocypher stays in `sdk/monocypher/`, built with `-w` (`rom.cmake:55-60`). Server signing uses `crypto_ed25519_sign` and `crypto_ed25519_key_pair` from `monocypher-ed25519.h`.
- Server version line: `SSH-2.0-AceOfClubs_1.0` (the client's `SSH_VERSION`, `programs/sh/ssh/ssh_proto.h`).
- Server KEXINIT:
  - kex: `curve25519-sha256,kex-strict-s-v00@openssh.com`
  - host key: `ssh-ed25519`
  - ciphers: `chacha20-poly1305@openssh.com` both ways
  - MACs: empty name-lists are not allowed in KEXINIT, so offer `hmac-sha2-256` as a never-chosen placeholder. Check what the client sends and use the same.
  - compression: `none`
  - Strict KEX applies when the client's list has `kex-strict-c-v00@openssh.com`.
- A second KEXINIT after the first exchange ends the connection (no rekeying), the same rule as the client.

## 14.12a Shared library (S/M)
1. `git mv` these files from `programs/sh/ssh/` to `programs/lib/ssh/`: `wire.[ch]`, `cipher.[ch]`, `kex.[ch]`, `sha256.[ch]`, `fingerprint.[ch]`.
2. Move the packet layer out of `programs/sh/ssh/ssh_proto.c` into `programs/lib/ssh/ssh_packet.[ch]`. It covers:
   - the buffer `grow`
   - reading the version line (`read_version`, minus anything client-specific)
   - `read_packet` and `send_packet`
   - sequence numbers, the in/out/next ciphers, and switching on NEWKEYS
   - strict-KEX sequence resets
   - `be32`

   Suggested shape:
   - a `ssh_packet_t` struct holding the in/out buffers, the ciphers, the sequence numbers and the flags (`enc_in`, `enc_out`, `strict`)
   - `pkt_init`/`pkt_free` (the free wipes the keys)
   - `pkt_feed` (append bytes)
   - `pkt_version`: take the peer's version line; returns 1 for done, 0 for need more, -1 for bad. Junk lines are allowed before it only on the client side, so the caller passes `allow_junk`.
   - `pkt_next`: the next decrypted payload, or 0 for need more, or -1 for a bad MAC or bad length
   - `pkt_send` (payload → framed and sealed bytes in out)
   - `pkt_output` and `pkt_output_done`
   - `pkt_newkeys_out`/`pkt_newkeys_in` (install the next ciphers)

   The client's `struct ssh` (`ssh_int.h:78`) embeds one `ssh_packet_t` in place of its current fields. Keep the error text style of `ssh_fail`.
3. Fix the include paths:
   - `rom.cmake`: the `ssh` program gets `-I programs/lib/ssh`, and its sources come from there.
   - `test/host.mk:291-304`: `test_ssh_crypto` and `test_ssh_proto` get the new paths. Move `test_ssh_crypto.c` to `programs/lib/ssh/test/`. `test_ssh_proto.c` stays with the client.
4. `make test` passes unchanged. Build the firmware. On the board, run `BOARD_TEST_ARGS="ssh"` and `test_ssh.py`, both unchanged, to show the client still works.
5. Update the Code map in `.claude/modules/kernel/networking.md` ("SSH client" section): new paths, plus `ssh_packet.[ch]`.

## 14.12b1 Server engine: transport and host key (M)
Files go in `programs/lib/ssh/`, because the server program lives in `programs/sh/sshd/` (14.12c):
- `kex.[ch]`: add `hostkey_sign(const uint8_t sk[64], const uint8_t pk[32], const uint8_t h[SHA256_LEN], uint8_t *blob, size_t cap)`. It writes the `ssh-ed25519` signature blob (string `"ssh-ed25519"` + string sig[64]) and returns its length, or -1. Also add `hostkey_blob(pk, out, cap)` for K_S, unless the client already builds it.
- `hostkey_file.[ch]` (pure, no file I/O): OpenSSH's unencrypted private-key format for Ed25519.
  - `hk_format_private(sk, pk, comment, char *out, size_t cap)`: writes `-----BEGIN OPENSSH PRIVATE KEY-----`, then base64 wrapped at 70 columns, then the END line. The bytes inside are, in order:
    - `"openssh-key-v1\0"`
    - string `"none"` (cipher), string `"none"` (KDF), string `""` (KDF options), uint32 1 (number of keys)
    - string pubkey blob
    - string private section: uint32 checkint twice (same random value), string `"ssh-ed25519"`, string pk, string sk(64 bytes = seed‖pk), string comment, then padding bytes 1,2,3,... up to a multiple of 8
  - `hk_parse_private(text, len, sk, pk)`: the reverse. Return 0, or -1 for: wrong magic, a cipher that isn't `none`, a checkint mismatch, a key type other than ed25519, or bad lengths.
  - `hk_format_public(pk, comment, out, cap)`: the `ssh-ed25519 AAAA... comment` line.

  8.12d (`ssh-keygen`, client key login) will reuse this file.
- `sshd_proto.[ch]` plus `sshd_int.h`: the engine, mirroring the client's API style (`ssh_proto.h`).

  In b1:
  - `sshd_t *sshd_new(const sshd_opts_t *o)`. The opts hold the host key (sk, pk) and `max_tries` (3). On creation, the version line and KEXINIT wait in the output.
  - `sshd_free`, `sshd_feed`, `sshd_output`/`sshd_output_done`, `sshd_next_event`, `sshd_error`, `sshd_done`, `sshd_disconnect(why)`
  - KEX handling: read the client's KEXINIT and choose (no common algorithm → DISCONNECT 3 naming which list). On ECDH_INIT (msg 30) with Q_C: `kex_keypair`, `kex_shared`, and `kex_hash` with V_C, V_S, I_C, I_S, K_S, Q_C, Q_S, K (the server's own KEXINIT is I_S). Sign H and send ECDH_REPLY (msg 31: K_S, Q_S, signature blob), then NEWKEYS.
  - Derive keys with `kex_derive`. The server *receives* with the client-to-server letters (C for IV, E for the encryption key) and *sends* with D and F; the client uses the reverse.
  - Then SERVICE_REQUEST `ssh-userauth` → SERVICE_ACCEPT. Any other service → DISCONNECT 7 (service not available). b2 adds the auth messages.
  - Events in b1: `SSHD_EV_CLOSED` (text).
- Host test `programs/lib/ssh/test/test_sshd_proto.c` (registered in `test/host.mk`):
  - Pump the **client engine** (`ssh_proto.c` and `ssh_conn.c` from `programs/sh/ssh/`) against the server engine in memory, feeding in chunks of 1, 7 and the whole buffer. The client reaches `SSH_EV_HOSTKEY`, and the key matches the test host key's fingerprint. After `ssh_hostkey_ok`, both reach the auth stage: in b1 the client's "none" request gets an UNIMPLEMENTED reply or the connection closes; assert whichever is coded and replace this in b2.
  - Negative cases, with hand-built packets through a test helper that frames plain packets before NEWKEYS:
    - a KEXINIT with no curve25519 → DISCONNECT 3
    - a client version line that is not `SSH-2.0-`
    - a second KEXINIT after keys → closed
    - a bad MAC after NEWKEYS → closed
    - an ECDH_INIT with a wrong Q_C length
    - strict KEX: an IGNORE before NEWKEYS → closed
  - `hostkey_file`: format then parse round trip; parse of a key made by OpenSSH's `ssh-keygen -t ed25519 -N ''`, kept as a fixture string in the test (make it on the Pi and note the command in a comment); refuse an encrypted key (cipher `aes256-ctr`); refuse a bad checkint.
- Code map: add the new files to `networking.md` (under a new "SSH server (14.12)" section next to "SSH client").

## 14.12b2 Server engine: login and session channel (M)
- **Login** (msg 50). The user name is kept but not checked. Methods offered in USERAUTH_FAILURE: `publickey,password`.
  - `none` → FAILURE (lists the methods; not a try).
  - `password`:
    - Event `SSHD_EV_AUTH_PASSWORD` (password, len; wiped after the next `sshd_next_event`).
    - The program answers `sshd_auth_reply(s, bool ok)`. It may answer later, which is where the 2 s pause lives. Input is held until then, as in the client's `ST_HOSTKEY`.
    - Wrong: a try counts. At `max_tries`, DISCONNECT 14 "too many tries".
    - A password-change request (the flag set) → FAILURE.
  - `publickey`, with an algorithm other than `ssh-ed25519` → FAILURE (not a try).
  - `publickey` without a signature (query) → event `SSHD_EV_AUTH_KEY` (key blob, `signed` false). The program answers `sshd_auth_reply`: true sends PK_OK (msg 60, with the algorithm and blob echoed); false sends FAILURE. Not a try.
  - `publickey` with a signature → the engine verifies it first, over:
    - string session_id
    - byte 50
    - string user
    - string "ssh-connection"
    - string "publickey"
    - bool TRUE
    - string alg
    - string key blob

    Use `hostkey_verify` or a sibling that takes raw data instead of H. A bad signature → FAILURE plus a try. A good one → `SSHD_EV_AUTH_KEY` (`signed` true); the reply true sends USERAUTH_SUCCESS, false sends FAILURE plus a try.
  - `keyboard-interactive` and anything else → FAILURE (not a try).
  - After SUCCESS: event `SSHD_EV_AUTH_OK` (method name, for the log).
- **Channel**:
  - CHANNEL_OPEN `session` → CONFIRMATION, with a local window of 64 KB and max packet of 32 KB (the client's constants, `ssh_int.h:71-74`).
  - A second session, or any other channel type (`direct-tcpip`, `x11`, ...) → OPEN_FAILURE 1 (administratively prohibited).
  - GLOBAL_REQUEST (`tcpip-forward`, `keepalive@openssh.com`, ...) → REQUEST_FAILURE when `want_reply` is set.
  - Channel requests, answered SUCCESS or FAILURE when `want_reply` is set:
    - `pty-req` → event `SSHD_EV_PTY` (term, cols, rows), SUCCESS
    - `shell` → `SSHD_EV_SHELL`
    - `exec` → `SSHD_EV_EXEC` (command)
    - `subsystem` → `SSHD_EV_SUBSYSTEM` (name). The program answers `sshd_request_reply(s, bool ok)`, because `sftp` is only known by the program.
    - `window-change` → `SSHD_EV_WINDOW` (cols, rows), no reply
    - `env`, `x11-req`, `auth-agent-req@openssh.com`, `signal` and unknown requests → FAILURE
    - A second shell, exec or subsystem → FAILURE.
  - Data events: `SSHD_EV_DATA` (data, len) and `SSHD_EV_EOF`. The engine sends WINDOW_ADJUST once half the local window is consumed, as the client does.
  - Calls:
    - `size_t sshd_send(s, int stream, p, n)`: stream 0 sends DATA, 1 sends EXTENDED_DATA type 1. It is limited by the peer's window and max packet and returns how much it took.
    - `sshd_send_eof`
    - `sshd_exit_status(s, int status)`: `exit-status` request, no reply wanted
    - `sshd_close_channel`: CLOSE; the connection ends after the client's CLOSE
  - Client CLOSE → `SSHD_EV_CLOSED`.
- Host test `test_sshd_proto.c`: client engine against server engine:
  - Password right on the first try → session; wrong ×3 → client sees `SSH_EV_AUTH_FAILED` twice, then closed.
  - Pty plus shell: `SSH_EV_READY`, then data both ways, including 100 KB from the server in one `sshd_send` loop (window adjusts). Window change reaches `SSHD_EV_WINDOW`. Exit status 3 reaches `SSH_EV_EXIT` status 3.
  - Exec without a pty: stderr as stream 1 reaches the client's stream 1.
  - Hand-built publickey packets: a query → PK_OK; a signed request with a good signature and an accepted key → SUCCESS; a bad signature → FAILURE and a try; an `ssh-rsa` query → FAILURE and no try.
  - Refusals: a second session, `direct-tcpip`, `env`, `tcpip-forward`.
  - Delayed `sshd_auth_reply`: input held, nothing lost.
- Code map: add to the "SSH server" section.

## doc/
None in 14.12a and b (no behavior visible to users). 14.12c writes `doc/user/apps/shell/sshd.md`.

## Open
- The MAC placeholder name: check against `send_kexinit` in `ssh_proto.c:187` and copy what the client offers.
- Whether `hostkey_verify` splits into a raw-data verify used by both the client and publickey auth: DEVELOP's call.
