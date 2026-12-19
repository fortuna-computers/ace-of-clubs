# Mail library (`sdk/mail/`)

The pieces of an e-mail client as an SDK library, for the `mail`
window app (task 17.4): MIME parsing and decoding (`mime.h`), the IMAP response parser
(`imap_parse.h`) and the IMAP client (`imap.h`). The parts
that do no I/O are pure C and host-tested. Its sources are compiled into each program
that uses them (a static part of your program, not the kernel's ABI, no stability promise
beyond the SDK's).

## Using it

Add `ACE_MAIL` to the program's sources: `SOURCES ${ACE_MAIL}` in CMake, `$(ACE_MAIL)` as
a prerequisite in make, as for [WAV](wav.md). It holds `mime.c`, `imap_parse.c`, the IMAP client with its connection layer, and the
[base64](util.md) and network helpers (`net_util.c`) they use. The header path (`-I sdk/mail`) is already in the SDK's flags.

```c
#include <mime.h>
```

## `<mime.h>`

Every function that writes text takes the size of `out`, writes at most `size - 1` bytes
plus a NUL and cuts at a character boundary, so a result is always valid UTF-8 when the
input was.

### Headers

```c
long   mime_header_get(const char *hdrs, size_t len, const char *name, char *out, size_t size);
size_t mime_decode_words(const char *in, char *out, size_t size);
long   mime_param(const char *value, const char *name, char *out, size_t size);
```

- `mime_header_get` looks `name` up (case-blind) in the header block `hdrs[0..len)` and
  gives its unfolded value: a fold (line break plus blanks) becomes one space, the ends
  are trimmed. It stops at the first empty line. It returns the length of the value, or
  -1 when the header is absent.
- `mime_decode_words` turns RFC 2047 encoded words (`=?UTF-8?B?...?=`, `=?ISO-8859-1?Q?...?=`)
  into UTF-8. White space between two adjacent encoded words is dropped. A word with
  an unknown charset or bad encoding stays as written. Returns the length written.
- `mime_param` reads a parameter of a header value such as `text/plain; charset="utf-8"`:
  bare or quoted (with `\` escapes), `filename*=UTF-8''caf%C3%A9.txt` and `filename*0=`,
  `filename*1=` continuations (RFC 2231; `name*=` wins over `name=`). Encoded words inside
  the value are decoded too (`filename="=?UTF-8?B?...?="` is common). Returns the length
  of the result, or -1 when the parameter is absent. Results are limited to 511 bytes.

### Bodies

```c
size_t mime_qp_decode(const char *in, size_t len, uint8_t *out, size_t size, size_t *used);

typedef struct { char group[4]; int n; bool done; } mime_b64_t;
void mime_b64_init(mime_b64_t *st);
long mime_b64_feed(mime_b64_t *st, const char *in, size_t len, uint8_t *out, size_t size);
long mime_b64_decode(const char *in, size_t len, uint8_t *out, size_t size);

long mime_to_utf8(const char *charset, const char *in, size_t len, char *out, size_t size);
```

- `mime_qp_decode` decodes quoted-printable (`=3D`, soft line breaks `=` CRLF; a `=` not
  followed by two hex digits stays). The output is never longer than the input. It stops
  early if `out` is full or if the chunk ends inside an escape; `*used` says how many
  input bytes were consumed, so a caller reading in chunks keeps the rest for the next call.
  Returns the bytes written (no NUL).
- `mime_b64_feed` decodes a base64 body in chunks of any size; CR, LF, spaces and tabs are
  skipped. A character outside the alphabet, or an `out` that is too small, returns -1
  (`out` needs `len * 3 / 4 + 3` bytes to be safe). Whatever follows the padding is
  ignored. `mime_b64_decode` does a whole text at once and also fails on a truncated last group.
- `mime_to_utf8` converts `in` from a charset to UTF-8 (NUL-terminated) and returns the
  length written, or -1 for a charset it does not know. Known: `utf-8` and `us-ascii`
  (invalid bytes become `?`), `iso-8859-1`, `iso-8859-15`, `windows-1252` and their
  usual aliases (`latin1`, `cp1252`, ...).

### HTML

```c
size_t mime_strip_html(const char *in, size_t len, char *out, size_t size);
```

The text of an HTML body, for mail readers until they show HTML: tags are dropped,
`<script>`, `<style>` and comments skipped, block tags (`br`, `p`, `div`, `li`, `tr`,
headings, ...) become line breaks (never more than one blank line), runs of white space
collapse to one blank, and the common entities (`&amp; &lt; &gt; &quot; &nbsp; &#233; &#x20AC;`,
quotes, dashes, ...) are decoded. The input must already be UTF-8 (convert with
`mime_to_utf8` first). Returns the length written.

## `<imap_parse.h>`

```c
#include <imap_parse.h>
```

The parser for what an IMAP4rev1 server sends. It does no I/O: the client reads the
socket, and when a line ends with a literal announcement (`{342}` CRLF) it reads that
many bytes and the rest of the line, so each response it hands over is whole.
All strings in the results are UTF-8, NUL-terminated, and cut at a character boundary
when they do not fit their field.

```c
int  imap_parse(const char *buf, size_t len, imap_resp_t *out, char *err, size_t errlen);
void imap_resp_free(imap_resp_t *r);
long imap_literal_len(const char *line, size_t len);
bool imap_has_cap(const char *caps, const char *name);
```

- `imap_parse` parses one whole response. It returns 0 and fills `*out` (always call
  `imap_resp_free` on it), or -1 with `errno = EPROTO` and a reason in `err` such as
  `"short literal"` or `"unbalanced parenthesis"`; `*out` is then empty and needs no free.
  Nesting deeper than 16 lists is refused.
- `imap_literal_len` returns `n` when the bytes end with `{n}` CRLF, else -1.
- `imap_has_cap` looks a word up (case-blind) in the space separated `caps` string.

### What a response holds

`imap_resp_t.kind` is `IMAP_TAGGED` (`tag`, `status` OK/NO/BAD, `code`, `text`),
`IMAP_UNTAGGED` or `IMAP_CONTINUE` (`text`). An untagged response is either a status
(`OK`, `NO`, `BAD`, `PREAUTH`, `BYE`: `status`, `code`, `text`; `data` is `IMAP_D_NONE`) or
data, named by `data`:

| `data` | Response | Result in |
|---|---|---|
| `IMAP_D_EXISTS`, `_RECENT`, `_EXPUNGE` | `* 172 EXISTS` | `num` |
| `IMAP_D_CAPABILITY` | `* CAPABILITY ...` | `caps` |
| `IMAP_D_FLAGS` | `* FLAGS (...)` | `flags` |
| `IMAP_D_LIST` | `* LIST (attrs) "/" name` (and `LSUB`) | `folder` |
| `IMAP_D_SEARCH` | `* SEARCH 4 9 10` | `uids`, `nuids` |
| `IMAP_D_FETCH` | `* 12 FETCH (...)` | `fetch` |
| `IMAP_D_OTHER` | anything else (`STATUS`, `ESEARCH`, ...) | ignored |

A status response's `[CODE]` is upper-cased in `code`; when a number follows it
(`[UIDVALIDITY 3857529045]`, `[UIDNEXT 4392]`) it is in `code_num` with `has_code_num` set.
A `[CAPABILITY ...]` code fills `caps` like the data response does.

`FETCH` items: `UID`, `FLAGS` (`IMAP_F_SEEN`, `_ANSWERED`, `_FLAGGED`, `_DELETED`, `_DRAFT`,
`_RECENT`), `INTERNALDATE`, `RFC822.SIZE`, `ENVELOPE`, `BODYSTRUCTURE` (or `BODY`) and one
`BODY[section]` with its bytes (`data`, `data_len`; `data` is NUL-terminated and may hold
NULs). Other items (Gmail's `X-GM-MSGID`, ...) are skipped.

- `imap_envelope_t`: `date`, `subject` and `message_id`, `in_reply_to` as sent; the subject
  and display names are RFC 2047 decoded with `mime_decode_words`. `from`, `reply_to`, `to`
  and `cc` are `imap_addrs_t` (`v[0..n)` of `imap_addr_t {name, addr}`, `addr` being
  `mailbox@host`); group markers are left out and at most 100 addresses are kept.
- `mime_part_t` (`fetch.body`, the root of the tree): `type`, `subtype`, `encoding` in lower
  case, `charset`, `id`, `disposition` (`attachment`, `inline` or empty), `filename` (the
  disposition's `filename`, else the type's `name`; RFC 2231 and encoded words decoded), `size`
  and the `section` to fetch it with (`"1"`, `"2.1"`; empty for a multipart root, `"1"` for a
  single-part message). A multipart has `kids[0..nkids)`. A `message/rfc822` part is a leaf: fetch
  it whole as `BODY[section]`. Free the tree with `imap_part_free`; `imap_resp_free` does it too.
- `imap_folder_t`: `attrs` (`IMAP_L_NOSELECT`, `_HASCHILDREN`, `_TRASH`, `_SENT`, `_DRAFTS`,
  `_JUNK`, `_ALL`, `_ARCHIVE`, ...), `delim` (0 for NIL), `raw` (as sent: use it in commands)
  and `name` (decoded from modified UTF-7; the raw name if it does not decode).

### Helpers

```c
long imap_utf7_decode(const char *in, char *out, size_t size);
long imap_quote(const char *in, char *out, size_t size, bool *literal);
```

- `imap_utf7_decode` turns a mailbox name in modified UTF-7 (RFC 3501 5.1.3: `Entw&APw-rfe`)
  into UTF-8, surrogate pairs included. Returns the length, or -1 for a malformed name.
- `imap_quote` writes `in` as a command argument: a quoted string (`"` and `\` escaped), or a
  literal when the text has CR, LF or bytes above 0x7F. A literal comes out as `{n}` CRLF plus
  the data, and `*literal` is true: the client sends up to and including the first CRLF, waits
  for the server's `+` line, then sends the rest. Returns the length, or -1 if `out` is too small.

## `<imap.h>`

```c
#include <imap.h>
```

A blocking IMAP4rev1 client on `imap_parse.h`: one connection per `imap_t`, used from one
thread at a time. It needs a TLS-capable system (it calls [`ace_tls_start`](ace/ace-tls.md)).

```c
typedef struct {
    const char *host;
    int port;
    const char *user, *pass;
    int timeout_ms;     // longest wait for the server (connect, or between bytes); <= 0: none
    int cancel_fd;      // becomes readable to abort a wait; -1: none
} mail_server_t;

imap_t *imap_open(const mail_server_t *s, char *err, size_t errlen);
void    imap_close(imap_t *m);
const char *imap_error(imap_t *m);
const char *imap_caps(imap_t *m);
```

`imap_open` connects, reads the greeting, logs in with `LOGIN` and reads the capabilities
again (they can grow after login: Gmail adds `MOVE`). Port 993 starts with TLS; any other
port starts in plain text and must offer `STARTTLS` (else the open fails with `EPROTO` before
the password is sent). The certificate is checked against the built-in CA bundle and the host
name. On failure it returns NULL, sets `errno` and writes a sentence in `err`.
`imap_close` sends `LOGOUT` and frees everything; NULL is fine.

### Commands

```c
typedef struct { uint32_t uidvalidity, uidnext, exists; } imap_sel_t;
typedef void (*imap_msg_cb)(void *user, const imap_fetch_t *m);

int imap_list(imap_t *m, imap_folder_t **out, size_t *n);
int imap_select(imap_t *m, const char *raw_name, imap_sel_t *st);
int imap_search_uids(imap_t *m, const char *criteria, uint32_t **uids, size_t *n);
int imap_fetch_headers(imap_t *m, const char *uid_set, imap_msg_cb cb, void *user);
int imap_fetch_flags(imap_t *m, const char *uid_set, imap_msg_cb cb, void *user);
int imap_fetch_structure(imap_t *m, uint32_t uid, mime_part_t **root);
int imap_fetch_part(imap_t *m, uint32_t uid, const char *section, size_t max,
                    int (*sink)(void *user, const char *buf, size_t n), void *user);
int imap_store_flags(imap_t *m, const char *uid_set, const char *flags, bool add);
int imap_move(imap_t *m, const char *uid_set, const char *raw_folder);
int imap_delete(imap_t *m, const char *uid_set);
int imap_append(imap_t *m, const char *raw_folder, const char *flags,
                const char *msg, size_t len, uint32_t *uid);
int imap_noop(imap_t *m);
```

| Call | Sends |
|---|---|
| `imap_list` | `LIST "" "*"`; `*out` is an array to `free()` |
| `imap_select` | `SELECT "name"` (the raw modified UTF-7 name from `imap_folder_t.raw`) |
| `imap_search_uids` | `UID SEARCH criteria` (`"ALL"`, `"UID 10:*"`); `*uids` to `free()` |
| `imap_fetch_headers` | `UID FETCH set (UID FLAGS INTERNALDATE RFC822.SIZE ENVELOPE)`; `cb` is called for each message |
| `imap_fetch_flags` | `UID FETCH set (UID FLAGS)` |
| `imap_fetch_structure` | `UID FETCH uid (BODYSTRUCTURE)`; `*root` to `imap_part_free` |
| `imap_fetch_part` | `UID FETCH uid (BODY.PEEK[section]<0.max+1>)` |
| `imap_store_flags` | `UID STORE set +FLAGS.SILENT (flags)` or `-FLAGS.SILENT` |
| `imap_delete` | `+FLAGS.SILENT (\Deleted)`, then `UID EXPUNGE` (`EXPUNGE` without `UIDPLUS`): removes the messages for good |
| `imap_move` | `UID MOVE` if the server has `MOVE`; else `UID COPY`, `+FLAGS.SILENT (\Deleted)` and `UID EXPUNGE` (`EXPUNGE` without `UIDPLUS`) |
| `imap_append` | `APPEND "folder" (flags) {len}`, then the message after the server's `+` |
| `imap_noop` | `NOOP` |

`uid_set` and `criteria` go into the command as they are (`"5"`, `"10:20"`, `"3,7,9"`); quotes,
backslashes and control characters in them are refused with `EINVAL`. `imap_fetch_part` hands the
bytes to `sink` as they arrive, so a large attachment needs no buffer: `section` is `"1.2"`,
`"HEADER"`, or `""` for the whole message. At most `max` bytes go to the sink; it returns 0 and
the call returns 0 when the whole part fitted, 1 when it was cut at `max`, -1 on an error. A sink
that returns nonzero stops the delivery: the call fails with `ECANCELED` (the connection stays usable).

`imap_append` stores `msg[0..len)` (a whole RFC 5322 message with CRLF line ends) in the folder
`raw_folder` (the raw name) with `flags` such as `"\\Draft \\Seen"` (`""` for none). If the server
answers with `[APPENDUID validity uid]` (UIDPLUS) `*uid` gets the new message's UID, else 0; `uid`
may be NULL. The message goes as a synchronizing literal: the client waits for the server's `+`,
so a server that refuses (a `NO` such as `[TRYCREATE]`) gets no bytes and the call fails with
`ENOENT`; a `NO` after the bytes (quota) is `ENOENT` too, and the connection stays usable.
A connection lost while the bytes go out is `EIO` and breaks the connection. A folder name or
flags that cannot be sent (control characters, non-ASCII, parentheses or quotes in the flags)
are `EINVAL`, with nothing sent.

### Errors

Every call returns -1 (or NULL) and sets `errno`; `imap_error` has a sentence naming the
command and the server's text (`SELECT: NO [NONEXISTENT] Unknown Mailbox`).

| `errno` | Meaning |
|---|---|
| `ECONNREFUSED`, `EHOSTUNREACH` | nothing listens; the name does not resolve |
| `ETIMEDOUT` | no answer within `timeout_ms` |
| `ECANCELED` | `cancel_fd` became readable (the byte stays unread) |
| `EACCES` | `LOGIN` refused: check the user name and the App Password |
| `ENOENT` | the server answered `NO` to another command (no such folder, no such part) |
| `EPROTO` | `BAD`, an answer that does not parse, TLS failure, or no `STARTTLS` on a plain port |
| `EIO` | the connection is lost |
| `EINVAL`, `ENOMEM` | an argument that cannot be sent; out of memory |

After a timeout, a cancel, or a lost connection the stream is out of step: the client marks
the connection broken, every later call fails with `EIO`, and the caller closes it and opens a new one.
A `NO` leaves the connection usable. One response is limited to 512 KB (literals included).
