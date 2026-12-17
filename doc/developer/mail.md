# Mail library (`sdk/mail/`)

The pieces of an e-mail client as an SDK library, for the `mail`
window app (task 8.18): MIME parsing and decoding today (`mime.h`); the IMAP parser and
client, the SMTP client and the message composer come with the next subtasks. The parts
that do no I/O are pure C and host-tested. Its sources are compiled into each program
that uses them (a static part of your program, not the kernel's ABI, no stability promise
beyond the SDK's).

## Using it

Add `ACE_MAIL` to the program's sources: `SOURCES ${ACE_MAIL}` in CMake, `$(ACE_MAIL)` as
a prerequisite in make, as for [WAV](wav.md). It holds `mime.c` and the [base64](util.md)
code it uses. The header path (`-I sdk/mail`) is already in the SDK's flags.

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
