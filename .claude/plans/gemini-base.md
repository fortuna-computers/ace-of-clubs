# Plan: Gemini base (17.19a kernel fingerprint, 17.19b `sdk/gemini`)

Goal: what the Gemini browser (`gemini-app.md`, 17.19c-d) stands on: a certificate fingerprint
from the kernel and a tested Gemini library. Decisions: gemini.md "Gemini browser (17.19)" and
networking.md "TLS certificate fingerprint (17.19a)". Read them first.

Gemini in one paragraph (spec: `gemini://geminiprotocol.net/docs/protocol-specification.gmi`):
TCP port 1965, TLS (1.2 or 1.3, SNI required); the client sends the absolute URL and CRLF
(at most 1024 bytes); the server answers `<2 digits><space><meta>CRLF` (meta at most 1024
bytes; for 2x the MIME type, default `text/gemini; charset=utf-8` when empty), then for 2x the
body until the server closes. Gemtext lines: `=>` link (`=>[ws]URL[ws TEXT]`), `` ``` `` toggles
preformatted (text after it on the opening line is alt text), `#`/`##`/`###` headings, `* ` list
item, `>` quote, anything else plain text. Every line is one wrapped paragraph.

## 17.19a Kernel: SHA-256 fingerprint in `ace_tls_info`. Effort S.

1. `sdk/include/ace/tls.h`: append `uint8_t fingerprint[32];  // SHA-256 of the peer
   certificate (DER); all zero without one` after `verified` (line 60). The kernel's
   `net_tls_info_t` gets the same field; extend the `_Static_assert` in
   `kernel/proc/proc_tls.c:18` to the new field, and the copy in `proc_ace_tls_info`
   (`proc_tls.c:119`).
2. `kernel/net/net_tls.c` `net_tls_info` (line 328): when `peer != NULL`, hash
   `peer->raw.p`, `peer->raw.len`. mbedTLS 4 hides the legacy `mbedtls_sha256*` calls: use
   `psa_hash_compute(PSA_ALG_SHA_256, ...)` (`psa/crypto.h`; `net_tls.c` has no `psa_crypto_init` call today: call it, it is
   idempotent, if `psa_hash_compute` gives `PSA_ERROR_BAD_STATE`). This stays the only file with
   mbedTLS headers.
3. `tlstest get` (`programs/tests/tlstest/tlstest.c`): print one more line,
   `fingerprint: <64 lowercase hex>`. The loopback errno checks: `ace_tls_info` on a failed fd
   leaves no fingerprint to check, nothing new there.
4. Lua `ssl` (`programs/luassl/ssl_core.c:59`): add `fingerprint` (64-char lowercase hex) to
   `info`'s table, so Lua sees it too (the table grows from 6 to 7 fields). Doc: 
   `doc/developer/lua/lua-ssl.md`.
5. Docs: `doc/developer/ace/ace-tls.md` (the struct, one sentence: "the SHA-256 of the
   certificate's DER bytes, as `openssl x509 -noout -fingerprint -sha256` prints it, for pinning
   self-signed servers"; and that programs built against the older, smaller struct must be
   rebuilt). Module `networking.md` TLS section: one line in **Interface**.

Tests:
- `test/board/test_tls.py`: a new `test_fingerprint`: `tlstest get PI PORT -k` against the
  `good` certificate; the printed fingerprint equals
  `openssl x509 -in CERT -noout -fingerprint -sha256` (colons removed, lowercased).
  One `test_lua_fingerprint` the same through `ssl.info`.
- `tls.t` unchanged (loopback cannot finish a handshake).

## 17.19b `sdk/gemini`: URLs, header, gemtext, known hosts, fetch. Effort M.

Files, as `sdk/gopher/` (recipe `ACE_GEMINI` in `sdk/ace.mk:112` and `sdk/ace-program.cmake:117`,
next to `ACE_GOPHER`, with `$(ACE_UTIL_NET)`):

- `gemini_url.[ch]`: `typedef struct { char host[256]; int port; char path[1024]; char
  query[1024]; } gemini_url_t;` (path with its leading `/`, query without `?`, both kept
  percent-encoded as received). `int gemini_url_parse(const char *text, gemini_url_t *u, const
  char **err)` (only `gemini://`; no userinfo; a missing path becomes `/`; port default 1965;
  host lowercased; IPv6 literals `[...]` refused with "IPv6 not supported"),
  `size_t gemini_url_format(const gemini_url_t *u, char *buf, size_t size)` (`:1965` left out),
  `int gemini_url_resolve(const gemini_url_t *base, const char *ref, char *out, size_t size)`
  (RFC 3986 section 5.2 with dot-segment removal; a ref with another scheme is copied as it
  is; returns 0, or -1 when `out` is too small), `const char *gemini_url_scheme(const char *ref,
  char *buf, size_t size)` (the lowercase scheme, or NULL for a relative ref),
  `void gemini_query_encode(const char *in, char *out, size_t size)` (percent-encodes
  everything outside RFC 3986's unreserved set; spaces as `%20`).
- `gemini_resp.[ch]`: `int gemini_header_parse(const char *line, size_t len, int *status,
  char *meta, size_t meta_size)`: `line` without the CRLF; two digits 10-69, then a space (a
  missing space is accepted when meta is empty), meta up to 1024 bytes; -1 for anything else.
  `const char *gemini_status_text(int status)` ("Input", "Sensitive input", "Success",
  "Temporary redirect", "Permanent redirect", "Temporary failure", "Server unavailable", "CGI
  error", "Proxy error", "Slow down", "Permanent failure", "Not found", "Gone", "Proxy request
  refused", "Bad request", "Client certificate required", "Certificate not authorised",
  "Certificate not valid"; else by the first digit). `void gemini_mime(const char *meta, char
  *type, size_t type_size, char *charset, size_t charset_size)`: lowercased type, empty meta
  means `text/gemini`; charset from `;charset=` (case-insensitive, quotes stripped), else
  `utf-8`.
- `gemini_text.[ch]`: a line classifier, pure, no allocation:
  `typedef enum { GT_TEXT, GT_LINK, GT_H1, GT_H2, GT_H3, GT_ITEM, GT_QUOTE, GT_PRE_START,
  GT_PRE, GT_PRE_END } gt_kind;` `typedef struct { gt_kind kind; const char *text; size_t
  text_len; const char *url; size_t url_len; } gt_line;` `typedef struct { int pre; } gt_state;`
  `int gemini_text_next(gt_state *st, const char **p, const char *end, gt_line *out)` (one line
  per call, CRLF or LF; returns 0 at the end). Link: URL is the first word after `=>` and
  blanks; text is the rest with leading blanks dropped (empty means "use the URL"). Headings
  take the text after `#`s and blanks; `* ` items the text after `* `; quote the text after
  `>` and blanks; inside a pre block every line is `GT_PRE` up to the closing fence; an
  unclosed block ends with the text. `GT_PRE_START`'s text is the alt text.
- `gemini_known.[ch]`: the TOFU store, pure except for its two file calls.
  `typedef struct { char hostport[262]; uint8_t sha[32]; int64_t not_after; } gemini_known_t;`
  `typedef struct { gemini_known_t *v; size_t n, cap; } gemini_known_list;`
  `int gemini_known_load(gemini_known_list *l, const char *path)` (a missing file is an empty
  list; bad lines are skipped with one stderr line each: `gemini: PATH:LINE: bad line`),
  `int gemini_known_save(const gemini_known_list *l, const char *path)` (write `PATH.tmp`,
  rename), `typedef enum { GK_NEW, GK_KNOWN, GK_CHANGED, GK_EXPIRED_REPLACED } gk_verdict;`
  `gk_verdict gemini_known_check(const gemini_known_list *l, const char *hostport, const uint8_t
  sha[32], int64_t now)` (`GK_EXPIRED_REPLACED`: a different fingerprint and the stored
  `not_after` < `now`), `int gemini_known_set(gemini_known_list *l, const char *hostport, const
  uint8_t sha[32], int64_t not_after)`, `void gemini_known_free(gemini_known_list *l)`. Line
  format `host:port<TAB>64 hex<TAB>not_after decimal`. `hostport` is always `host:port`, port
  written even when 1965.
- `gemini_net.[ch]`, the fetch, blocking, as `gopher_net.h`:
  ```c
  #define GEMINI_BODY_MAX (1024 * 1024)
  typedef int (*gemini_sink_t)(void *ctx, const char *data, size_t n);   // gopher_sink_t's rules
  // Decides on the certificate before the request is sent: 0 go on, -1 stop (the fetch
  // returns GEMINI_UNTRUSTED). info is ace_tls_info's answer.
  typedef int (*gemini_trust_t)(void *ctx, const char *hostport, const ace_tls_info_t *info);
  typedef struct {
      int status;                 // 10-69, or 0 when no header came
      char meta[1025];
      ace_tls_info_t tls;         // filled once the handshake is done
  } gemini_resp_t;
  enum { GEMINI_OK = 0, GEMINI_CANCELLED = 1, GEMINI_UNTRUSTED = 2 };
  // Connect (SNI = host, ACE_TLS_NO_VERIFY), ask trust, send the URL, read the header into
  // r, then for status 20-29 the body into sink. cancel_fd as gopher_fetch.
  // Returns GEMINI_OK, GEMINI_CANCELLED, GEMINI_UNTRUSTED; -1 failed with "HOST: reason" in err
  // (header too long or malformed: "HOST: bad response header").
  int gemini_fetch(const gemini_url_t *u, int cancel_fd, gemini_trust_t trust, void *tctx,
                   gemini_sink_t sink, void *ctx, gemini_resp_t *r, char *err, size_t err_size);
  ```
  Copy `gopher_net.c`'s connect, cancel and timeout handling (and its memory sink, as
  `gemini_mem_t`/`gemini_mem_sink`, capped at `GEMINI_BODY_MAX`). The header is read byte-wise
  up to 1029 bytes; a body that starts in the same read goes to the sink. Request: the URL
  from `gemini_url_format` plus `?query` and CRLF; over 1024 bytes is an error before connecting
  ("URL too long").
- `/sys/tests/gemfetch` (`programs/tests/gemfetch/gemfetch.c`, stack 16 KB as `tlstest`,
  `kernel/main/rom.cmake:34`): `gemfetch [-k KNOWN_FILE] URL` prints `status: NN`,
  `meta: ...`, `fingerprint: <hex>`, `trust: new|known|changed|expired-replaced` (with `-k`,
  from the store; new and expired-replaced are saved, changed refuses: exit 3), then the body.
  Exit 0 for 2x, 1 for other statuses or errors (one stderr line), 2 for usage. No redirects
  followed (the window does that).
- `doc/developer/gemini.md` (new page, in `doc/developer/libs.md`'s list and `doc/README.md`'s
  tree), written as `doc/developer/gopher.md`: each header and function.
- Module file `gemini.md` Code map: the library files, the test program, the host test.

### Tests
- Host `sdk/gemini/test/test_gemini_lib.c` (in `test/host.mk` as `test_gopher_lib`, line 345):
  - URL: default port and path; `:1965` dropped on format; uppercase host; userinfo, other
    schemes, IPv6, empty host refused; resolve: the RFC 3986 5.4.1 normal examples with
    `gemini://a/b/c/d;p?q` as base, `..` above the root, a `//host/x` ref, an absolute `https:`
    ref copied, a fragment dropped; query encode of a space, `?`, `&`, `é` (UTF-8 bytes).
  - Header: `20 text/gemini`, `20` with no meta, `20\t...` refused, `2` and `200 x` refused,
    `09`/`70` refused, meta of 1024 accepted and 1025 refused; mime and charset cases
    (`text/gemini; charset=ISO-8859-1`, `TEXT/Plain;Charset="utf-8"`, `; lang=en` only).
  - Gemtext: every kind; `=>` without a blank (`=>/x`); `=>` with only blanks (a text line,
    not a link); a link with tabs; `#####` (a heading of level 3 with `##` in the text);
    `*item` without a space is text; a fence with alt text; an unclosed fence; CRLF and LF;
    a final line without a newline; an empty body.
  - Known hosts: load of good, bad and blank lines; check gives new, known, changed,
    expired-replaced; set replaces in place; save then load round trip; a missing file.
- Board `test/board/test_gemini.py` (new, skipped as `test_tls.py` without Wi-Fi; reuse its
  `setup`, `listener` and `openssl` helpers by import, not a copy): a Gemini server in a thread
  (Python `ssl`, two self-signed certificates A and B made with `openssl` at the start, and C,
  already expired) whose handler answers by path: `/` `20 text/gemini` and a small body,
  `/big` 2 MB (cut at 1 MB: gemfetch says so on stderr, exit 0), `/in` `10 Name`, `/red`
  `31 /`, `/gone` `52 Gone`, `/bad` a header without CRLF then close, `/long` a 2,000-byte
  header. Cases: each path's status and meta; `-k` new then known; the server switched to B:
  changed, exit 3, file unchanged; a store holding C's fingerprint with a past `not_after`:
  expired-replaced, file updated; the fingerprint equals openssl's.
- `test/board/gemini.t` (no network): `gemfetch` usage (exit 2), a bad URL
  (`http://x`, exit 1 with the message), a refused port on loopback (exit 1).
- COVERAGE: a `test_gemini.py` entry and the `gemini.t` lines.

## Open
- The `GK_EXPIRED_REPLACED` rule trusts the board's clock, which runs on local time read as UTC
  (networking.md "Limits"): a certificate near its expiry may be judged an hour or so off. Not
  worth handling now.
