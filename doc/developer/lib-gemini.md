# Gemini library (`sdk/gemini/`)

The Gemini protocol as an SDK library: URLs, the response header, the `text/gemini` line classifier, the trust-on-first-use store of server certificates and a blocking fetch over TLS. The test program `gemfetch` (in `/sd/tests`, from `/sys/tests`) is built on it, and so is the `gemini` browser. Its sources are compiled into each program that uses them (a static part of your program, not the kernel's ABI, no stability promise beyond the SDK's).

Gemini in short: TCP port 1965 and TLS (SNI required); the client sends the absolute URL and CRLF (at most 1024 bytes); the server answers `<2 digits><space><meta>` CRLF (meta at most 1024 bytes), then, for a 2x status, the body until it closes the connection.

## Using it

Add `ACE_GEMINI` to the program's sources: `SOURCES ${ACE_GEMINI}` in CMake, `$(ACE_GEMINI)` as a prerequisite in make, as for [HTTP](http.md). It holds `gemini_url.c`, `gemini_resp.c`, `gemini_text.c`, `gemini_known.c`, `gemini_net.c` and the [network helpers](util.md) the fetch needs to connect. The header path (`-I sdk/gemini`) is already in the SDK's flags. A program that fetches needs a stack of 16 KB or more (the TLS handshake runs on the caller's stack).

```c
#include <gemini_url.h>
#include <gemini_resp.h>
#include <gemini_text.h>
#include <gemini_known.h>
#include <gemini_net.h>
```

## `<gemini_url.h>`

```c
typedef struct {
    char host[256];     // lowercase
    int port;           // 1..65535, 1965 by default
    char path[1024];    // with its leading '/', percent-encoded as received
    char query[1024];   // without the '?', percent-encoded as received
} gemini_url_t;

int gemini_url_parse(const char *text, gemini_url_t *u, const char **err);
size_t gemini_url_format(const gemini_url_t *u, char *buf, size_t size);
int gemini_url_resolve(const gemini_url_t *base, const char *ref, char *out, size_t size);
const char *gemini_url_scheme(const char *ref, char *buf, size_t size);
void gemini_query_encode(const char *in, char *out, size_t size);
```

- `gemini_url_parse` accepts `gemini://host[:port][/path][?query]` only; a fragment is dropped and a missing path becomes `/`. It returns 0, or -1 with `*err` (may be NULL) set to `"not a gemini URL"`, `"no host"`, `"bad port"`, `"userinfo not supported"`, `"IPv6 not supported"` or `"URL too long"`.
- `gemini_url_format` writes the URL (`?query` when there is one, `:1965` left out) and returns the length the full text needs, like `snprintf`.
- `gemini_url_resolve` resolves `ref` against `base` as RFC 3986 section 5.2 says (dot segments removed, never above the root, the fragment dropped) and writes the absolute URL to `out`. A reference with another scheme (`https:`, `mailto:`) is copied as it is. Returns 0, or -1 when `out` is too small.
- `gemini_url_scheme` copies the lowercase scheme of `ref` into `buf` and returns `buf`, or NULL for a relative reference.
- `gemini_query_encode` percent-encodes everything outside RFC 3986's unreserved set (letters, digits, `-._~`), spaces as `%20`; use it for the answer to a status 10 or 11. It cuts the text before an escape that does not fit.

## `<gemini_resp.h>`

```c
int gemini_header_parse(const char *line, size_t len, int *status, char *meta, size_t meta_size);
const char *gemini_status_text(int status);
void gemini_mime(const char *meta, char *type, size_t type_size, char *charset, size_t charset_size);
```

- `gemini_header_parse` takes the header line without its CRLF: two digits from 10 to 69, a space, the meta (up to `GEMINI_META_MAX`, 1024, bytes). The space may be missing when the meta is empty. Anything else, or a `meta` buffer too small, gives -1.
- `gemini_status_text` names a status: `"Input"`, `"Success"`, `"Not found"`, `"Slow down"`, `"Certificate not valid"` and so on; an unlisted code is named by its first digit.
- `gemini_mime` takes the meta of a 2x answer: the MIME type in lowercase (an empty meta means `text/gemini`) and the charset from `charset=` (quotes removed, lowercase), `utf-8` when there is none.

## `<gemini_text.h>`

```c
typedef enum { GT_TEXT, GT_LINK, GT_H1, GT_H2, GT_H3, GT_ITEM, GT_QUOTE,
               GT_PRE_START, GT_PRE, GT_PRE_END } gt_kind;
typedef struct { gt_kind kind; const char *text; size_t text_len;
                 const char *url; size_t url_len; } gt_line;
typedef struct { int pre; } gt_state;

int gemini_text_next(gt_state *st, const char **p, const char *end, gt_line *out);
```

Classifies a `text/gemini` body one line per call, without allocating: start with `gt_state st = {0}` and `p` at the body, call until it returns 0. `text` and `url` point into the body and are not NUL-terminated. A line ends with LF or CRLF (the last may have none).

- `GT_LINK`: `=>`, blanks, the URL (the first word), blanks and the description; `text_len` is 0 when there is no description (show the URL). `=>` with nothing after it is a `GT_TEXT` line.
- `GT_H1`..`GT_H3`: one to three `#`; more `#` stay in the text. `GT_ITEM`: `* ` and the text (without the space, `*x` is text). `GT_QUOTE`: `>` and the text.
- A line starting with three backticks opens a preformatted block (`GT_PRE_START`, `text` is the alt text) and the next one closes it (`GT_PRE_END`, no text); in between every line is `GT_PRE`, whole. A block still open at the end of the body ends with it.

## `<gemini_known.h>`

The trust-on-first-use store: a Gemini server's certificate is usually self-signed, so a client pins the SHA-256 of what it saw ([`ace_tls_info_t.fingerprint`](ace/ace-tls.md)) the first time. A file has one line per server: `host:port`, a tab, 64 hex digits, a tab and the certificate's expiry as a decimal `time_t`.

```c
typedef struct { char hostport[262]; uint8_t sha[32]; int64_t not_after; } gemini_known_t;
typedef struct { gemini_known_t *v; size_t n, cap; } gemini_known_list;   // start zeroed
typedef enum { GK_NEW, GK_KNOWN, GK_CHANGED, GK_EXPIRED_REPLACED } gk_verdict;

int gemini_known_load(gemini_known_list *l, const char *path);
int gemini_known_save(const gemini_known_list *l, const char *path);
gk_verdict gemini_known_check(const gemini_known_list *l, const char *hostport, const uint8_t sha[32], int64_t now);
int gemini_known_set(gemini_known_list *l, const char *hostport, const uint8_t sha[32], int64_t not_after);
void gemini_known_free(gemini_known_list *l);
```

- `hostport` is always `host:port`, the port written even when it is 1965.
- `gemini_known_load` adds the file's entries to `l`. A missing file is an empty store; a bad line is skipped with `gemini: PATH:LINE: bad line` on stderr. Returns 0, or -1 with `errno`.
- `gemini_known_save` writes `PATH.tmp` and renames it over `path`, so a failure leaves the old file. Returns 0 or -1.
- `gemini_known_check`: `GK_NEW` (not in the list), `GK_KNOWN` (same fingerprint), `GK_CHANGED` (another fingerprint, the stored certificate had not expired at `now`: ask the user), `GK_EXPIRED_REPLACED` (another fingerprint and the stored one had expired: take the new one). `now` is the board's clock (UTC, see [time](posix/time.md)): with no clock set, an old certificate looks unexpired.
- `gemini_known_set` adds an entry or replaces the one of the same `hostport` in place. Returns 0, or -1 (`ENOMEM`; `EINVAL` for a `hostport` that is too long).

## `<gemini_net.h>`

```c
#define GEMINI_BODY_MAX (1024 * 1024)
typedef int (*gemini_sink_t)(void *ctx, const char *data, size_t n);
typedef int (*gemini_trust_t)(void *ctx, const char *hostport, const ace_tls_info_t *info);
typedef struct { int status; char meta[1025]; ace_tls_info_t tls; } gemini_resp_t;
enum { GEMINI_OK = 0, GEMINI_CANCELLED = 1, GEMINI_UNTRUSTED = 2 };

int gemini_fetch(const gemini_url_t *u, int cancel_fd, gemini_trust_t trust, void *tctx,
                 gemini_sink_t sink, void *ctx, gemini_resp_t *r, char *err, size_t err_size);
```

`gemini_fetch` blocks: it looks the host up, connects (10 s), upgrades to TLS with the host as SNI and **without checking the certificate** (`ACE_TLS_NO_VERIFY`: the trust decision is yours), calls `trust`, sends the request, reads the header into `r` and, for a status from 20 to 29, passes the body to `sink` until the server closes (30 s of silence is an error). Other statuses have no body read. Redirects are not followed.

- `trust` (may be NULL) is called once the handshake is done and before the request is sent, with `"host:port"` and the session's details (`info->fingerprint`, `info->not_after`). Return 0 to go on, -1 to stop: the fetch returns `GEMINI_UNTRUSTED` and nothing was sent. `r->tls` holds the same details afterwards.
- `sink` (may be NULL) gets each piece of the body: return 0 to go on, 1 to stop and count it a success, -1 for an error (`errno` set; it fails the fetch). Pieces are at most 4 KB.
- With `cancel_fd >= 0`, a byte that arrives there cancels the fetch (it is read and dropped; the fetch returns `GEMINI_CANCELLED`). The handshake cannot be cancelled: the 10 s receive timeout bounds it.
- Returns `GEMINI_OK` (also for a 4x or 5x answer: look at `r->status`), `GEMINI_CANCELLED`, `GEMINI_UNTRUSTED`, or -1 with `"HOST: reason"` in `err` (`"HOST: TLS: why"`, `"HOST: timed out"`, `"HOST: bad response header"` for a header that is too long, has no CRLF or does not parse, `"HOST: URL too long"` for a request over 1024 bytes).
- A server that drops the connection without TLS's close notice after some body is not an error: what came is the page.

```c
typedef struct { char *p; size_t len, cap; int truncated;
                 void (*progress)(void *ctx, size_t total); void *progress_ctx; } gemini_mem_t;
int gemini_mem_sink(void *ctx, const char *data, size_t n);
```

`gemini_mem_sink` keeps the body in memory (`malloc`ed, `p` is the caller's to free), up to `GEMINI_BODY_MAX`; at the cap it sets `truncated` and stops the fetch with success. `progress`, if set, is called after each piece.

## `gemfetch`

`gemfetch [-k KNOWN_FILE] URL` (`/sd/tests/gemfetch`, stack 16 KB) fetches one URL and prints `status: NN`, `meta: ...`, `fingerprint: HEX` and, with `-k`, `trust: new|known|changed|expired-replaced`, then the body of a 2x answer. With `-k` the store is `KNOWN_FILE`: a new or expired-replaced certificate is saved, a changed one stops the fetch. It follows no redirects and cuts the body at 1 MB (saying so on stderr). Exit 0 for a 2x answer, 1 for another status or an error (one line on stderr), 2 for a usage error, 3 when the certificate changed.
