# 8.18a-d: SDK mail library `sdk/mail/` (for the e-mail client)

## Goal
A library for MIME, IMAP4rev1 and SMTP, used by the `mail` window app (8.18e-i, `mail-app.md`).
Decisions: mail.md "E-mail client (8.18)" (`.claude/modules/apps/mail.md`). Each subtask is one
tested commit; 8.18a fills mail.md's Code map and each later one adds its files.

## Facts from the code
- Library pattern: `sdk/http/` (`ACE_HTTP` in `sdk/ace.mk:91` and `sdk/ace-program.cmake:104`,
  used by `rom.cmake:80` `program_sources_fetch`); its host tests in `test/host.mk`. Page
  `doc/developer/http.md`, linked from `doc/developer/libs.md` and `doc/README.md`.
- `programs/sh/ssh/b64.[ch]` (RFC 4648, `b64_encode`, `b64_decode`, plus the SSH fingerprint)
  is included by `known_hosts.c:8`, `ssh_proto.c:9` and two ssh tests; built by `test/host.mk:281,289`.
- Sockets: `net_connect_to(ai, timeout_ms, cancel_fd)` in `sdk/util/net_util.h:13`.
  TLS: `ace_tls_start(fd, &opts, err, errlen)` upgrades a connected socket in place and blocks
  through the handshake (`doc/developer/ace/ace-tls.md`), so STARTTLS is: plain socket, the
  SMTP `STARTTLS` exchange, then `ace_tls_start` on the same fd.
- Fake-server host tests on the loopback: `sdk/util/test/test_net_util.c`; the 14.3b plan
  (`web-http.md`) uses a server thread with canned answers.
- The 14.3d plan (`web-html.md` step 3) writes a UTF-8/ISO-8859-1/Windows-1252 decoder inside
  `sdk/ui/md/`. If it exists when 8.18a starts, reuse it (move it to `sdk/util/` if it must be
  shared outside the UI); otherwise write a small one in `sdk/mail/` and note the duplication
  in OPEN_QUESTIONS for a later merge.

## 8.18a: b64 move and MIME (M, Sonnet)
1. `git mv programs/sh/ssh/b64.[ch]` to `sdk/util/`; the SSH fingerprint part stays in ssh
   (split it out to `ssh/fingerprint.[ch]` if b64.c holds it). Fix ssh's includes, `rom.cmake`
   (`ACE_UTIL_B64` recipe in `ace.mk` and `ace-program.cmake`, as `ACE_UTIL_NET`) and `test/host.mk`.
2. `sdk/mail/mime.[ch]`, pure:
   - `mime_header_get(hdrs, len, name, out, size)`: unfolded value of a header (case-blind name).
   - `mime_decode_words(in, out, size)`: RFC 2047 `=?charset?B|Q?...?=` to UTF-8 (adjacent
     encoded words joined without the space between them; unknown charset kept as is).
   - `mime_param(value, name, out, size)`: `charset=`, `boundary=`, `filename=`, `name=`
     (quoted or bare; RFC 2231 `filename*=UTF-8''...` too).
   - `mime_qp_decode`, `mime_b64_decode` (streaming over line breaks, on `sdk/util/b64`), and
     `mime_to_utf8(charset, in, len, out)`.
   - `mime_strip_html(in, len, out)`: tags dropped, `script`/`style` skipped, `<br>`, `<p>`,
     `<div>`, `<li>` to line breaks, common entities; used until 14.3e.
3. Host test `sdk/mail/test/test_mime.c`: folded headers, two adjacent encoded words, a Q word
   with `_`, a bad base64 word (kept raw), Latin-1 and 1252 (0x93) text, QP soft breaks and
   `=3D`, RFC 2231 filename, a boundary in quotes, HTML with a script and entities.
4. Create the Code map in `.claude/modules/apps/mail.md`; add mail to `.claude/design.md`'s
   module index (next to the HTTP library line). Page `doc/developer/mail.md` (follow
   `.claude/DOCUMENTATION.md`) with `mime.h`; `doc/developer/util.md` gains b64.
5. Tests: `make test`, `make`, `make board-test BOARD_TEST_ARGS="ssh"`.

## 8.18b: IMAP response parser (M, Opus)
1. `sdk/mail/imap_parse.[ch]`, pure, fed whole responses (a line plus its `{n}` literals):
   - A tokenizer for atoms, quoted strings, literals, NIL, and nested lists.
   - `imap_parse_line`: tagged (`A12 OK|NO|BAD text`, with `[CODE]`), untagged (`* n EXISTS`,
     `* OK [UIDVALIDITY n]`, `[UIDNEXT n]`, `CAPABILITY`, `LIST`, `FETCH`, `SEARCH`), `+` continuation.
   - FETCH items: UID, FLAGS, INTERNALDATE, RFC822.SIZE, ENVELOPE (date, subject, from, to, cc,
     reply-to, message-id, in-reply-to; names and subjects through `mime_decode_words`),
     BODYSTRUCTURE into a tree (`mime_part_t`: type/subtype, params, id, encoding, size, disposition,
     filename, section path "1.2"), BODY[section] with its literal.
   - LIST: flags (`\HasChildren`, `\Noselect`, `\Trash`, `\Sent`, ...), delimiter, name
     decoded from modified UTF-7 (RFC 3501 5.1.3) plus the raw name kept for commands.
   - `imap_quote(in, out, size)`: a quoted string, or a literal when the text needs it.
2. Host test `sdk/mail/test/test_imap_parse.c` with Gmail-style transcripts (copy realistic
   lines: Gmail's `* LIST (\HasNoChildren \Trash) "/" "[Gmail]/Trash"`, an ENVELOPE with NIL
   fields and an encoded subject, a multipart/alternative with an attachment inside
   multipart/mixed, a single-part text/plain BODYSTRUCTURE, a literal inside an ENVELOPE, a
   folder name `Entw&APw-rfe`), and bad input (unbalanced parens, a short literal: an error, no crash).
3. Docs: `doc/developer/mail.md` gains the parser types (`mime_part_t`, the envelope).

## 8.18c: IMAP client (M, Opus)
1. `sdk/mail/imap.[ch]`, blocking, one connection per `imap_t`. Proposed API (DEVELOP may
   rename, keeping the shape; it is a module interface, so a change of shape goes to Andre):
   ```c
   typedef struct { const char *host; int port; const char *user, *pass;
                    int timeout_ms; int cancel_fd; } mail_server_t;  // cancel_fd -1: none
   imap_t *imap_open(const mail_server_t *s, char *err, size_t errlen); // TCP, TLS, CAPABILITY, LOGIN
   int  imap_list(imap_t *, imap_folder_t **out, size_t *n);           // caller frees with imap_folders_free
   int  imap_select(imap_t *, const char *raw_name, imap_status_t *st); // UIDVALIDITY, EXISTS, UIDNEXT
   int  imap_search_uids(imap_t *, const char *criteria, uint32_t **uids, size_t *n); // "ALL", "UID 10:*"
   int  imap_fetch_headers(imap_t *, const char *uid_set, imap_msg_cb cb, void *user); // UID FLAGS DATE SIZE ENVELOPE
   int  imap_fetch_flags(imap_t *, const char *uid_set, imap_msg_cb cb, void *user);
   int  imap_fetch_structure(imap_t *, uint32_t uid, mime_part_t **root);
   int  imap_fetch_part(imap_t *, uint32_t uid, const char *section, size_t max,
                        int (*sink)(void *user, const char *buf, size_t n), void *user); // BODY.PEEK
   int  imap_store_flags(imap_t *, const char *uid_set, const char *flags, bool add);
   int  imap_move(imap_t *, const char *uid_set, const char *raw_folder); // MOVE, else COPY+\Deleted+EXPUNGE
   int  imap_noop(imap_t *);
   void imap_close(imap_t *);                                          // LOGOUT, close
   const char *imap_error(imap_t *);                                   // last server text or local reason
   ```
   Every call returns -1 with errno: ECONNREFUSED, ETIMEDOUT, ECANCELED, EACCES (LOGIN
   NO, the message says "check the App Password"), EPROTO (BAD or unparsable), EIO (connection
   lost: the caller reopens). `imap_error` names the command and the server's text. Ports:
   993 is implicit TLS; others start plain and need `STARTTLS` in CAPABILITY (else refused:
   no plain-text login). Tags `A1`, `A2`, ... Reads go through a buffered reader that
   collects `{n}` literals before handing a response to the parser.
2. Host test `sdk/mail/test/test_imap.c` with a fake server thread on the loopback
   (`SO_RCVTIMEO`, scripted lines): login OK and NO, LIST, SELECT, FETCH of headers in two
   responses with literals, fetch of a part larger than `max` (cut, flag set), MOVE present
   and absent (COPY path), a server closing mid-response (EIO), a stall cancelled through
   `cancel_fd` (ECANCELED within 1 s). TLS is not host-tested (no `ace_tls_start` on the host):
   the fake server uses a plain port with a test-only flag that skips TLS, and the TLS call
   sits in one small function the host build replaces (`sdk/http/` has no such stub yet;
   if 14.3b adds one, use the same).
3. Docs: `doc/developer/mail.md` gains `imap.h` (the commands it sends, the errors).
4. Tests: `make test`, `make`. A board check by hand: a tiny test program is not added; 8.18f
   is the first real-server use.

## 8.18d: SMTP and compose (M, Sonnet)
1. `sdk/mail/smtp.[ch]`: `int smtp_send(const mail_server_t *s, const char *from,
   const char *const *rcpt, size_t nrcpt, const char *msg, size_t len, char *err, size_t errlen)`.
   465: implicit TLS; 587 or other: EHLO, `STARTTLS`, `ace_tls_start`, EHLO again; no STARTTLS
   offered: refused. AUTH PLAIN (base64 of `\0user\0pass`), AUTH LOGIN if PLAIN is not offered.
   MAIL FROM, RCPT TO each (one refused recipient fails the send and names it), DATA with
   dot-stuffing and CRLF line ends, QUIT. Errors name the step and the server's reply line
   (`RCPT TO <x@y>: 550 5.1.1 ...`): EACCES for 535, EPROTO, ETIMEDOUT, ECANCELED.
2. `sdk/mail/compose.[ch]`, pure: builds a message from a struct (from name/address, to, cc,
   subject, in-reply-to and references for replies, a UTF-8 body, attachment paths). Date
   (RFC 5322, local time with offset), Message-ID (`<random@ace>` via `getentropy`),
   `MIME-Version`, the subject and names RFC 2047-encoded when not ASCII, the body as
   `text/plain; charset=utf-8` in 7bit or quoted-printable (lines over 78 or 8-bit bytes),
   attachments as base64 (76-column lines) in multipart/mixed with a random boundary, the
   content type guessed from the extension (a small table; else application/octet-stream).
   `compose_reply_quote` (the "On <date>, <name> wrote:" line and `> ` prefixes) and
   `compose_forward` (the original headers block) for 8.18h. Address list parsing
   (`a@b, "Name, X" <c@d>`) into the RCPT list.
3. Host tests `test_smtp.c` (fake server: success, 535, a refused RCPT, a line starting with
   "." stuffed, STARTTLS missing on a plain port: refused) and `test_compose.c` (ASCII body,
   UTF-8 subject, QP of a long line and of `=`, an attachment round-trip through
   `mime_b64_decode`, the address parser with quotes and commas).
4. Docs: `doc/developer/mail.md` gains `smtp.h` and `compose.h`.
5. Tests: `make test`, `make`.

## Open
- Charset decoder shared with 14.3d (see Facts). Provisional: reuse if present, else duplicate.
