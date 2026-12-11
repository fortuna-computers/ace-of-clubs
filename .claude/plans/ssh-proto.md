# Plan: SSH protocol engine (task 8.12b)

Second of three tasks for the SSH client (8.12). Needs 8.12a (`ssh-crypto.md`:
Monocypher in `sdk/monocypher/`, `programs/ssh/` sha256, wire, cipher, kex,
b64). 8.12c (`ssh-client.md`) wraps this engine in the `ssh` program.
Decisions: DECISIONS "SSH client (8.12)". Read it first.

## Goal

An I/O-free SSH-2 client engine in `programs/ssh/ssh_proto.c/.h`, fed bytes
from the network and handing back bytes to send plus events for the program,
like `telnet_proto.c`. It does: version exchange, the binary packet layer,
key exchange, host-key check (signature only; trust is the program's
question), user authentication by password and keyboard-interactive, one
session channel (pty or not, shell or exec), data both ways with flow
control, window changes, EOF, exit status. Host-tested against a fake server
built in the test from the same crypto.

Plus `programs/ssh/known_hosts.c/.h` (pure: parsing and matching lines,
formatting a new one), since it is pure text logic and fits here.

## Engine interface (internal to the program; DEVELOP may refine names)

```c
typedef struct ssh ssh_t;
typedef struct {
    const char *user;
    const char *command;      // NULL: interactive shell
    bool        pty;          // ask for a pty (8.12c: no command and stdin is a tty)
    const char *term;         // TERM for pty-req
    int         cols, rows;
} ssh_opts_t;

ssh_t *ssh_new(const ssh_opts_t *o);       // NULL: out of memory
void   ssh_free(ssh_t *s);                 // wipes keys
int    ssh_feed(ssh_t *s, const uint8_t *p, size_t n);   // network bytes in; -1: fatal, see ssh_error
size_t ssh_output(ssh_t *s, const uint8_t **p);          // bytes waiting for the network
void   ssh_output_done(ssh_t *s, size_t n);
bool   ssh_next_event(ssh_t *s, ssh_event_t *ev);        // one event at a time
const char *ssh_error(ssh_t *s);                         // "what failed", for the user
// answers and actions
void   ssh_hostkey_ok(ssh_t *s);                         // after SSH_EV_HOSTKEY
void   ssh_auth_answer(ssh_t *s, const char *const *answers, int n); // after SSH_EV_PROMPT
size_t ssh_send(ssh_t *s, const uint8_t *p, size_t n);   // accepted bytes (window-limited)
void   ssh_send_eof(ssh_t *s);
void   ssh_window_change(ssh_t *s, int cols, int rows);
void   ssh_disconnect(ssh_t *s, const char *why);
```

Events: `SSH_EV_HOSTKEY` (key blob, type name, fingerprint; the engine waits
until `ssh_hostkey_ok` or the program frees it), `SSH_EV_BANNER` (text),
`SSH_EV_PROMPT` (name, instruction, up to 8 prompts with echo flags; for
password auth one prompt "user@host's password: " with echo off; the program
fills host in the text through `ssh_opts_t`, add a `host` field),
`SSH_EV_AUTH_FAILED` (a try failed, tries left), `SSH_EV_READY` (session
open, pty and shell/exec accepted), `SSH_EV_DATA` (stdout or stderr, bytes),
`SSH_EV_EXIT` (status or signal name), `SSH_EV_CLOSED` (reason). The random
source is `kex_keypair` / `getentropy` from 8.12a (the test seam replaces it).

## Protocol (what the engine does, in order)

1. **Version.** Send `SSH-2.0-AceOfClubs_1.0\r\n` at once. Read lines until
   one starts with `SSH-2.0-` (or `SSH-1.99-`); other lines before it are
   ignored (RFC 4253 4.2), at most 255 bytes each and 32 lines, else fail
   "not an SSH server". Keep V_S without CR LF.
2. **Packets.** RFC 4253 6. Before NEWKEYS: plain, `packet_length` + padding
   aligned to 8 including the length field, padding >= 4, random padding not
   needed (zeros OK, the spec says random: use `getentropy` bytes; cheap).
   After: `chacha20-poly1305@openssh.com` (alignment excludes the 4 length
   bytes, 16-byte tag). Incoming `packet_length` > 35000 or < 5, or padding
   out of range → fail "bad packet from server". Sequence numbers per
   direction, u32, counting every packet from the first (wrap OK).
3. **KEXINIT.** Ours: random cookie; kex `curve25519-sha256,curve25519-sha256@libssh.org,kex-strict-c-v00@openssh.com`;
   host key `ssh-ed25519`; ciphers `chacha20-poly1305@openssh.com` both ways;
   MACs `hmac-sha2-256` both ways (a required non-empty list, ignored with an
   AEAD cipher, as OpenSSH does); compression `none`; languages empty;
   first_kex_packet_follows false. Choose each with
   `namelist_first_common`; none common → fail naming it ("no common host key
   algorithm: server offers ssh-rsa,rsa-sha2-256").
   - **Strict KEX** (Terrapin, CVE-2023-48795): when the server's kex list has
     `kex-strict-s-v00@openssh.com`, the server's KEXINIT must be its first
     packet and any other message before the first NEWKEYS is fatal; both
     sequence numbers reset to 0 right after sending / receiving NEWKEYS.
4. **ECDH** (RFC 8731): send `SSH_MSG_KEX_ECDH_INIT` (30) with Q_C; read
   `KEX_ECDH_REPLY` (31): K_S, Q_S, signature. Shared K (all zeros → fail),
   H = `kex_hash`, verify the signature (fail "host key signature is wrong").
   The first H is the session id. Then `SSH_EV_HOSTKEY`, and after
   `ssh_hostkey_ok` send NEWKEYS (21); keys from `kex_derive` ('C' ours, 'D'
   theirs); switch our direction after sending NEWKEYS and theirs after
   receiving it.
5. **Rekey.** A KEXINIT from the server after the first kex: disconnect with
   "server asked to rekey: not supported" (OpenSSH rekeys chacha20 after about
   1 GB; see Open).
6. **Auth** (RFC 4252, 4256): `SERVICE_REQUEST "ssh-userauth"` → ACCEPT; then
   method `none` to learn the list from `USERAUTH_FAILURE`. If `password` is
   listed use it, else `keyboard-interactive` (lang "", submethods ""), else
   fail "server accepts none of our login methods: publickey,..." (that is
   the key-login case, 8.12d). Three tries in all, then fail "Permission
   denied". `USERAUTH_BANNER` → event. `PASSWD_CHANGEREQ` (60 during a
   password try) → fail "the server wants a new password: not supported".
   `INFO_REQUEST` with 0 prompts gets an empty `INFO_RESPONSE` at once.
   Answers are wiped after sending.
7. **Channel** (RFC 4254): `CHANNEL_OPEN "session"`, our id 0, window 64 KB,
   max packet 32 KB. On confirmation: if `pty`, `pty-req` (want reply; TERM,
   cols, rows, 0, 0, modes = a single TTY_OP_END byte); then `exec` with the
   command or `shell` (want reply). Failures → fail ("the server refused a
   pty" / "... the command"). Then `SSH_EV_READY`.
8. **Data.** `CHANNEL_DATA` → event stdout; `EXTENDED_DATA` type 1 →
   stderr; data beyond our window → fail. Send `WINDOW_ADJUST` once half the
   window is consumed. `ssh_send` splits by the peer's max packet and stops at
   its window (`WINDOW_ADJUST` from the server reopens it). `ssh_send_eof` →
   `CHANNEL_EOF`. `window-change` request (no reply).
9. **End.** `exit-status` → `SSH_EV_EXIT` status; `exit-signal` → event with
   the signal name (8.12c exits 255 as OpenSSH does). On server `CHANNEL_CLOSE`
   send our CLOSE, then `SSH_MSG_DISCONNECT` (11 by-application) and
   `SSH_EV_CLOSED`. Server `DISCONNECT` → closed with its reason text.
10. **Other messages.** IGNORE, DEBUG, UNIMPLEMENTED: dropped.
    `GLOBAL_REQUEST` with want-reply → `REQUEST_FAILURE`; channel requests
    with want-reply (e.g. `keepalive@openssh.com`) → `CHANNEL_FAILURE`.
    Unknown message numbers → `SSH_MSG_UNIMPLEMENTED` with their sequence
    number. Text from the server shown to the user (banner, disconnect reason,
    prompts) has control characters other than CR, LF, TAB replaced by `?`
    (terminal escape injection).

## known_hosts (`known_hosts.c/.h`, pure)

OpenSSH's format, one file `$HOME/.ssh/known_hosts` (8.12c does the I/O).
- `kh_host_name(host, port, out)`: `host` for port 22, `[host]:port` else.
- `kh_check(text, host_name, type, blob, n)` → `KH_OK`, `KH_UNKNOWN`,
  `KH_CHANGED` (an `ssh-ed25519` entry for this name with another key), and
  `KH_OTHER_TYPES` (only entries of other types for the name; treated as
  unknown, with a note). Lines: `names type base64 [comment]`; names a comma
  list, matched case-insensitively and exactly (no wildcards); `#` comments,
  blank lines, hashed names (`|1|...`), `@cert-authority`/`@revoked` lines and
  unparsable lines are skipped (never an error).
- `kh_line(host_name, blob, n, out)` → `name ssh-ed25519 AAAA...\n`.

## Steps

1. `known_hosts.c/.h` with its host test.
2. `ssh_proto.c/.h`: the engine. Keep it one file if under ~900 lines, else
   split the transport (version, packets, kex) from auth + channel
   (`ssh_conn.c`) behind a small internal header.
3. Host test `programs/ssh/test/test_ssh_proto.c` with a fake server (below),
   rule in `kernel/Makefile`.
4. Add the files to the Code map in `networking.md` "SSH client (8.12)".

## Tests (host, `make test`)

The fake server lives in the test: it uses 8.12a's wire, cipher, kex and
Monocypher's Ed25519 signing with a fixed host key, and a scripted list of
what to send. Engine and server pass bytes in memory, in odd-sized chunks
(1, 7, 4096 bytes) to exercise reassembly.
- Happy path: version → kex → hostkey event (fingerprint as expected) →
  password prompt → answer → READY → data both ways → exit-status 3 → closed.
- Version: banner lines before the version; 33 junk lines → fail; an SSH-1.5
  server → fail.
- Negotiation: server offers only `ssh-rsa` host keys → the message names
  them; no common cipher → the message names them.
- Strict kex: a server IGNORE before KEXINIT with strict on → fail; with
  strict off → accepted; sequence numbers reset (the fake server encrypts
  with seq 0 after NEWKEYS; the engine must decrypt).
- Wrong signature (server signs another hash) → fail, no hostkey event.
- Tampered packet after NEWKEYS → fail "bad packet" (MAC); length > 35000 →
  fail.
- Auth: `none` succeeds at once (no prompt); password refused 3 times →
  "Permission denied"; only keyboard-interactive → prompts with echo flags;
  INFO_REQUEST with 0 prompts; only publickey → the methods message;
  PASSWD_CHANGEREQ; banner with an ESC byte → shown as `?`.
- Channel: open failure; pty-req refused; exec refused; window: the engine
  sends no more than the window, resumes after WINDOW_ADJUST, sends its own
  adjust after 32 KB in; stderr data; keepalive want-reply → CHANNEL_FAILURE;
  global request → REQUEST_FAILURE; unknown message → UNIMPLEMENTED with the
  right sequence number; exit-signal; server DISCONNECT with reason.
- Rekey KEXINIT → the "not supported" disconnect.
- known_hosts: match on one name of a comma list; `[h]:2222` vs `h`; a
  changed key; other types only; hashed, comment, marker, garbage lines
  skipped; `kh_line` round trip with `kh_check`.

No board test in this task (no program yet); `make test` must pass.

## Open

- Rekeying is refused (disconnect). Only matters after ~1 GB in one session.
- Only one channel; no port forwarding, agent, X11, or `env` requests.
