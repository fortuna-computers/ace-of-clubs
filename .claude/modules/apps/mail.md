# E-mail client `mail` (task 8.18)

A GUI e-mail client that reads mail over IMAP4rev1 and sends it over SMTP, both over TLS, with
Gmail as the main target. It is built on a new SDK mail library (`sdk/mail/`: MIME, an IMAP
client, an SMTP client and a message composer). Plans: `mail-app.md` (8.18e-i, the program). Behavior goes in `doc/developer/mail.md` (the
library, written by 8.18a-d) and `doc/user/apps/gui/mail.md` (the program, written by 8.18f-h).

## Code map
Library `sdk/mail/` (each subtask adds its files; build variable `ACE_MAIL` in `sdk/ace.mk` and `ace-program.cmake`; host tests in `test/host.mk`):
- `sdk/mail/mime.[ch]` (8.18a): pure MIME helpers (headers, RFC 2047, parameters, QP, base64 stream, charsets to UTF-8, `mime_strip_html`). Test: `sdk/mail/test/test_mime.c`.
- `sdk/mail/imap_parse.[ch]` (8.18b): pure IMAP response parser (tokenizer, status/LIST/SEARCH/FETCH, ENVELOPE, BODYSTRUCTURE into `mime_part_t`, modified UTF-7, `imap_quote`, `imap_literal_len`). Test: `sdk/mail/test/test_imap_parse.c`.
- `sdk/mail/mail_conn.[ch]` (8.18c): the connection layer shared with SMTP (8.18d): `mail_server_t`, TCP + TLS (implicit on 993/465, `mconn_starttls` otherwise), a read-ahead reader with inactivity timeout and cancel fd, `mbuf_t`. Test through `test_imap.c`.
- `sdk/mail/imap.[ch]` (8.18c): blocking IMAP client on `mail_conn` and `imap_parse` (`imap_open`, list, select, search, fetch headers/flags/structure, streamed `imap_fetch_part`, store flags, move, noop). Test: `sdk/mail/test/test_imap.c` (fake server thread on the loopback, TLS stubbed).
- `sdk/mail/smtp.[ch]` (8.18d): blocking SMTP client on `mail_conn` (`smtp_send`: EHLO, STARTTLS or implicit TLS, AUTH PLAIN/LOGIN, MAIL, RCPT, DATA with dot-stuffing). Test: `sdk/mail/test/test_smtp.c` (fake server thread, TLS stubbed).
- `sdk/mail/compose.[ch]` (8.18d): message builder (`compose_build`: headers, RFC 2047, 7bit/QP body, multipart with base64 attachments), `compose_parse_addrs`, `compose_reply_quote`, `compose_forward`, `compose_mime_type`. Test: `sdk/mail/test/test_compose.c`.
Program `programs/wm/mail/`:
- `programs/wm/mail/cache.[ch]` (8.18e): header cache, one `.idx` file per folder (`cache_path`, `cache_load`/`cache_save` through a temp file and rename, `cache_merge_headers`, `cache_set_flags`, `cache_drop_missing`, `cache_reset`, 500 cap). Test: `programs/wm/mail/test/test_cache.c`.
- `programs/wm/mail/body.[ch]` (8.18f): which MIME part to show (`body_pick`), its bytes to UTF-8 (`body_decode`), the header block and text as escaped Markdown for `ui_md` (`body_render`, cut at 256 KB), `body_parse_internaldate`. Test: `programs/wm/mail/test/test_body.c`.
- `programs/wm/mail/net.[ch]` (8.18f): the network thread: one `imap_t` kept open, a job queue (`NJ_FOLDERS`, `NJ_SYNC`, `NJ_BODY`), results through a queue and a pipe the UI watches (`net_fd`).
- 8.18g: `net.c` also runs `NJ_FLAGS`, `NJ_DELETE`, `NJ_MORE` and `NJ_SAVE` (attachments streamed through `body_stream_*` in `body.c` to a file; `net_progress`, `net_stop_job`); `cache_remove`; `imap_delete` in `sdk/mail/imap.c`; `mail.c` has the Message menu and the attachment list `app.att`.
- `programs/wm/mail/mail.c` (8.18f): the window (folder `ui_tree`, `ui_list` with columns, `ui_md` reading pane, status line), the Account dialog, the cache glue. Board test: `test/board/mail.t` (window and dialog only; IMAP is a check by hand). Stack 32 KB in `rom.cmake` (peak not measured).
- `sdk/util/b64.[ch]`: base64, moved from `programs/sh/ssh/` (the SSH fingerprint stayed there as `fingerprint.[ch]`). `ACE_UTIL_B64`.
- Charset tables are a copy of `sdk/ui/md/html_tok.c`'s cp1252 (private to the HTML tokenizer): see OPEN_QUESTIONS "E-mail client (8.18)".

## Decisions

- **2026-12-16, E-mail client (8.18).** (Andre, planning interview.)
  - **Gmail first; IMAP4rev1 and SMTP**, since Gmail has no POP-only or "IMAP3" path worth
    having: `imap.gmail.com:993` and `smtp.gmail.com:465` (or 587 with STARTTLS).
  - **App Password login** (IMAP LOGIN, SMTP AUTH PLAIN then LOGIN, all inside TLS), not
    OAuth2: Google refuses plain account passwords, and OAuth2 would need a Google Cloud
    client, a PC browser for the first token (the device flow refuses the full-mail scope) and
    token refresh. An App Password needs 2-Step Verification on the Google account. OAuth2
    (XOAUTH2) is a possible later task.
  - **A window app** `mail` (`programs/wm/mail/`, `/sys/wm/mail`, Start menu "Mail"), not a
    text program: it reuses `ui_tree`, `ui_list` (columns) and `ui_md` (HTML once 14.3e lands).
  - **A new SDK library `sdk/mail/`** (not code inside the program), like `sdk/http/` for 14.3:
    pure host-tested parsers plus blocking clients on `net_util` and `ace_tls_start`, so a Lua
    binding or a `sendmail` tool can reuse it later.
  - **Header cache on /sd** (not online only, not a full offline cache): Gmail folders are big
    and a folder should reopen at once; bodies are always fetched on demand.
  - Defaults (Andre "ok"): one account. Settings `[mail] imap`, `smtp` (`host:port`), `user`,
    `name`, `check` (minutes, default 5); the App Password in `$HOME/.mail-password` (one line),
    not in `system.conf`, which `config` lists. First run opens an Account dialog with Gmail
    pre-filled. IMAP subset: CAPABILITY, LOGIN, LIST (modified UTF-7 names decoded), SELECT,
    UID FETCH/STORE/SEARCH, UID MOVE (else COPY + `\Deleted` + EXPUNGE), NOOP, LOGOUT; no IDLE
    (Refresh plus the timed check). Window: folder tree, message list (From, Subject, Date;
    unread and flagged marks), reading pane; newest 50 first, "Load more" for 50 older. Cache
    `/sd/var/mail/<user>/<folder>.idx`: a UIDVALIDITY line and one line per message, wiped on a
    UIDVALIDITY change, synced by UIDs above the highest cached one plus a flags refresh, 500
    per folder. Bodies: BODYSTRUCTURE first, then only the shown part; text/plain in `ui_md`;
    HTML tag-stripped until `ui_md_set_html` (14.3e), then HTML; UTF-8, ISO-8859-1,
    Windows-1252; over 1 MB cut with a note. Attachments listed, Save... through the file
    dialog. Opening marks read; Delete (to `[Gmail]/Trash`, else the server's Trash), Mark
    unread, Flag; no archive. Compose: New, Reply, Reply all, Forward (quoted inline),
    plain-text UTF-8 (quoted-printable when needed), attachments as base64 multipart/mixed, no
    address book, no APPEND to Sent (Gmail keeps the copy). Networking on a C11 thread with a
    pipe to the UI loop, as `web`; one IMAP connection kept open and reopened on error.
    `programs/sh/ssh/b64.[ch]` moves to `sdk/util/` to be shared. Tests: host tests and fake
    servers; real Gmail is a check by hand.
  - Later, not 8.18: OAuth2, IDLE, a full offline cache, APPEND to Sent, an address book,
    several accounts, archive.

- **2026-12-17, 8.18a-g as built.**
  - **Library.** The charset tables are copied from `html_tok.c`; `iso-8859-15` added. QP decode returns the bytes consumed, so chunked callers keep a split escape. The base64 stream is strict (a bad character is an error). Parameter results are capped at 511 bytes. The parser takes one whole response and returns an `imap_resp_t` the client frees; `message/rfc822` parts are leaves; unknown untagged data is `IMAP_D_OTHER`, not an error.
  - **IMAP client.** `mail_conn` is the layer shared with SMTP. The SELECT result is `imap_sel_t`. `imap_fetch_part` returns 0 whole, 1 cut at max, -1 error. NO is `ENOENT` except LOGIN's `EACCES`. After an I/O error the connection is broken and later calls fail `EIO`. Credentials needing a literal, and uid sets or criteria with quotes or control characters, are refused (`EINVAL`). `imap_delete` is STORE `\Deleted` + UID EXPUNGE, and `imap_move` uses it.
  - **SMTP and compose.** The password never goes in the clear (STARTTLS refused if not offered). Only the wire copy changes (LF to CRLF, dot-stuffing). One refused recipient fails the send and names it; 535/534 is `EACCES`. No Bcc header (hidden recipients go in RCPT only). CR/LF in header text become spaces. Attachments capped at 6 MB (built in memory), To and Cc at 32 addresses each.
  - **Cache.** First line `MAILIDX1<TAB>uidvalidity`, then `uid flags date from subject` lines in ascending UID; any bad line empties the whole cache. From and subject cut to 96/160 bytes at a UTF-8 boundary; the date is epoch seconds.
  - **Window.** Plain text goes to `ui_md` with every ASCII punctuation escaped and backslash line breaks. Unread is `*` and flagged `!` in a narrow first column (the font has no bullet). No splitters: fixed layout (tree 140 px, list 150 px), recomputed on resize. Text cut at 256 KB after decoding, 1 MB of a part fetched.
  - **Actions (g).** Flag changes show at once (cache and list) and are sent after; a failure shows in the status line and the next sync restores the server's state. Attachments are any leaf part that is not the shown text and has a name, is an attachment, or is not `text/*`. Stop is a flag the save sink checks and drops the IMAP connection (the next job reopens it). Load older searches UID `1:low-1` each time and fetches the last 50. Trash is the folder LIST's `\Trash`, else `[Gmail]/Trash`, `Trash`, `INBOX.Trash`; none: confirm and expunge.

## Open questions
- Provisional picks: OPEN_QUESTIONS "E-mail client (8.18)".
