# Plan: Usenet newsreader (17.20a-d)

## Goal
A GUI newsreader `usenet` (`programs/wm/usenet/`, `/sys/wm/usenet`, Start menu `[Internet]`
"Usenet") that reads and posts text articles over NNTP, on a new NNTP client in the mail library.

## Decisions
All choices and their reasons: `modules/apps/usenet.md`, entry "Usenet newsreader (17.20)". Read it
first. What the code needs beyond it:

- NNTP reply codes used (RFC 3977, RFC 4643): greeting 200 (posting allowed) / 201 (not);
  `MODE READER` -> 200/201 (use this code when the server answers it; some answer 500: keep the
  greeting's); `AUTHINFO USER` -> 381, `AUTHINFO PASS` -> 281 (481/482 rejected, 502 not allowed);
  `GROUP` -> `211 count low high name` (411 no such group); `OVER lo-hi` -> 224 + lines
  (`XOVER` when 500; 423 empty range: zero entries, not an error); `ARTICLE <n>` -> 220 + text
  (423/430 no such article); `LIST ACTIVE <wildmat>` -> 215 + `name high low status`; `POST` ->
  340, then the article, then 240 (441 failed, 440 not allowed); `QUIT` -> 205. Any 480 -> EACCES.
- Multi-line replies end with a line `.`; a line starting with `.` has it doubled (dot-stuffing)
  both ways.
- Overview line: tab-separated `number, Subject, From, Date, Message-ID, References, bytes, lines`
  (the RFC 3977 fixed order; extra fields ignored, LIST OVERVIEW.FMT not asked).

### `sdk/mail/nntp.h` (17.20a)
```c
typedef struct {
    mconn_t c;
    bool can_post;          // greeting (or MODE READER) said 200
    mbuf_t line;            // last reply line, reused
} nntp_t;

typedef struct { long count, low, high; } nntp_group_t;

typedef struct {            // fields point into the line: valid during the callback only
    long num, bytes, lines;
    const char *subject, *from, *date, *msgid, *refs;   // raw (RFC 2047 not decoded); "" if empty
} nntp_over_t;

// Return non-zero to stop early (the rest of the reply is read and dropped).
typedef int (*nntp_over_cb)(const nntp_over_t *o, void *arg);
typedef int (*nntp_list_cb)(const char *name, long low, long high, char status, void *arg);

int  nntp_open(nntp_t *n, const mail_server_t *s, char *why, size_t whylen);   // greeting, MODE READER, AUTHINFO if s->user
int  nntp_group(nntp_t *n, const char *group, nntp_group_t *out, char *why, size_t whylen);
int  nntp_over(nntp_t *n, long lo, long hi, nntp_over_cb cb, void *arg, char *why, size_t whylen);
int  nntp_list_active(nntp_t *n, const char *wildmat, size_t max, nntp_list_cb cb, void *arg,
                      char *why, size_t whylen);                                // stops after max entries
int  nntp_article(nntp_t *n, long num, mbuf_t *out, size_t max, char *why, size_t whylen); // unstuffed, CRLF kept
int  nntp_post(nntp_t *n, const char *article, size_t len, char *why, size_t whylen);      // stuffs, sends, ".\r\n"
void nntp_close(nntp_t *n);                                                     // QUIT, then close; safe twice
// Pure, exposed for tests:
int  nntp_over_parse(char *line, nntp_over_t *out);  // splits in place; -1 EINVAL when < 8 fields
```
All return 0, or -1 with errno and a one-line `why` naming the command and the server's text:
ENOENT (411, 423, 430), EACCES (480, 481, 482, 502), EPERM (440, or POST when `!can_post`),
EIO (441, any other unexpected code, connection closed), EMSGSIZE (article over `max`), and
mconn's ETIMEDOUT, ECANCELED, EHOSTUNREACH, EPROTO.

### `compose_t.newsgroups` (17.20d)
`const char *newsgroups;` in `sdk/mail/compose.h`: when non-NULL and non-empty, `compose_build`
writes `Newsgroups: <value>` after `From` and accepts an empty `to`. Everything else unchanged.

## Steps

### 17.20a: NNTP client in the mail library (S)
1. `sdk/mail/mail_conn.c:42`: `mconn_implicit_tls` also true for port 563; update its comment in
   `mail_conn.h` ("Port 993 (IMAP) and 465 (SMTP)").
2. `sdk/mail/nntp.[ch]` as above. One reader for multi-line replies (dot-unstuffing, the `.`
   end) used by OVER, LIST ACTIVE and ARTICLE; one sender with dot-stuffing for POST (normalise
   bare LF to CRLF). Lines over 8 KB in OVER: EMSGSIZE for that call (do not crash).
3. Add `nntp.c` to `ACE_MAIL` in `sdk/ace.mk:131` and `sdk/ace-program.cmake:138`.
4. `sdk/mail/test/test_nntp.c` with a fake server thread (copy the frame of `test_imap.c` /
   `test_smtp.c`), entry in `test/host.mk` next to `test_smtp` (`-I ../sdk/http/test/include`
   for the TLS stub). Cases below.
5. Module file `modules/apps/mail.md`: add `nntp.[ch]` and `test_nntp.c` to the Code map.
6. Docs: `doc/developer/lib-mail.md` gets an NNTP section (functions, errors, limits).

### 17.20b: the program's pure parts (S)
Files in `programs/wm/usenet/`, host tests in `programs/wm/usenet/test/` (entries in `test/host.mk`
like mail's `test_body`):
1. `newsrc.[ch]`: load/save `$HOME/.newsrc` (path passed in for tests). Per group: name,
   subscribed flag, sorted list of read ranges. `newsrc_is_read`, `newsrc_mark(read/unread, num)`,
   `newsrc_mark_upto(num)` (Mark group read), `newsrc_unread(low, high)` count, subscribe/
   unsubscribe (unsubscribed keeps its ranges with `!`). Unknown lines and option lines
   (`options ...`) kept as they are. Save writes `.newsrc.tmp` then `rename`. Ranges below the
   group's `low` may be merged into `1-low-1` on save to keep lines short.
2. `threads.[ch]`: from an array of overview entries (num, msgid, refs, date as `time_t`,
   subject) build parent links: the parent is the last `References` id present in the set, else
   the nearest earlier one present, else root. Roots ordered by the newest date in their thread,
   newest first; children by date, oldest first. Loops (bad References) broken. Date parse: reuse
   `programs/wm/mail/mail_date.c` if it reads RFC 5322 dates (as news reuses `rss_images.c`:
   `rom.cmake` adds the file and `-I`), else a small parser here.
3. `article.[ch]`: split an article into header text and body; `article_text`: when
   `Content-Type` is multipart (boundary via `mime_param`), take the first text/plain part and
   count the others; decode `Content-Transfer-Encoding` (QP, base64 with `mime_qp_decode`,
   `mime_b64_decode`) and the charset (`mime_to_utf8`, default UTF-8, invalid bytes as Latin-1);
   replace yEnc (`=ybegin` .. `=yend`) and uuencode (`begin NNN name` .. `end`) blocks with
   "[binary data not shown]". `article_render`: the header block (From, Date, Newsgroups, Subject,
   decoded with `mime_decode_words`), "[N attachments not shown]" when N > 0, a rule, then the
   text as escaped Markdown, line breaks kept, leading `>` runs (also `> >`) as blockquotes by
   depth. mail's `body_render` is not reused: its header list is fixed to mail's and its escape is
   private; the escape (~40 lines) is written here.
4. `post.[ch]`: the follow-up's groups (`Followup-To`, else `Newsgroups`; `poster`: -1 with
   a reason), `Re: ` subject (not doubled), `References` (the article's plus its Message-ID,
   trimmed from the front to stay under 998 bytes), and the quoted text with the signature, via
   `compose_reply_quote`.
5. Module file `modules/apps/usenet.md`: write the Code map with these files.

### 17.20c: the reading window (M)
1. `usenet_conf.[ch]`: `[usenet]` keys, password and signature files, `host:port` parse
   (model: `programs/wm/mail/mail_conf.[ch]`; default port 563).
2. `usenet_net.[ch]`: one NNTP connection on a network thread, jobs and results through a pipe,
   a cancel fd (model: `programs/wm/mail/mail_net.c`). Jobs: CONNECT, LIST (pattern), GROUP+OVER
   (page), ARTICLE, POST (17.20d). Reconnect once on EIO and repeat the job.
3. `usenet_options.[ch]`: the Options dialog (server, user, password, name, email, page,
   signature), Test connection on its own connection after closing the main one (mail's 18.16.2
   decision), the clear-text warning for a non-563 port with a user. Opened on the first run
   (no `[usenet] server` set yet) with the default server filled in.
4. `usenet_sub.[ch]`: the Subscribe dialog: pattern box, Search, a list of at most 500 groups
   (names with `binaries` dropped), Subscribe/Unsubscribe; writes `.newsrc`.
5. `usenet.c`: the window: menus (Usenet: Options..., Subscribe..., Quit; Group: Mark group
   read, Refresh; Article: Mark unread, plus New post and Follow-up disabled until 17.20d), the
   group list with unread counts, the thread tree (unread marked), "Load older", the `ui_view`,
   status line. Read marks saved on group change and on quit.
6. Build: `rom.cmake` (`program_sources_usenet ${ACE_MAIL}` plus any shared mail file; stack
   32 KB like mail, note it as unmeasured), `programs/etc/start.menu` (`Usenet = /sys/wm/usenet`
   after `Mail`). Code map in the module file.
7. Board test `test/board/usenet.t` (model `mail.t`): no WM message; with the WM, the window opens,
   the Options dialog on first run, the Subscribe dialog opens; remove the config and the files
   after. Update `COVERAGE.md` and add "Usenet against a real server" to its "Checks by hand".
8. Docs: new `doc/user/apps/gui/usenet.md`, listed in `doc/user/apps/gui/README.md` and
   `doc/README.md`; `make doc-check`.

### 17.20d: posting (M)
1. `compose_t.newsgroups` in `sdk/mail/compose.[ch]`, test cases in `test_compose.c`; doc line in
   `doc/developer/lib-mail.md`.
2. `usenet_compose.[ch]`: a non-modal compose window (one at a time): Newsgroups (read-only for a
   follow-up, the current group for a new post), Subject, text with the signature (after `-- `),
   Send, Cancel (asks when changed). Builds with `compose_build`, POST job in `usenet_net.c`.
   Errors (441 with the server's text) in a message box; the window stays open.
3. Enable New post and Follow-up in `usenet.c`; disabled with a status-line reason when
   `!can_post` or `Followup-To: poster`.
4. `usenet.t`: the compose window opens and closes; docs updated.

## Tests

### test_nntp.c (17.20a)
- Greeting 200 -> `can_post`; 201 -> not; `MODE READER` answered 500 keeps the greeting's.
- Greeting 400/502 -> EACCES/EIO with the server text in `why`.
- With a user: USER 381, PASS 281 -> ok; PASS 481 -> EACCES; no user: no AUTHINFO sent.
- GROUP 211 parsed (count, low, high); 411 -> ENOENT; empty group `211 0 0 0`.
- OVER: three lines, one with empty References and one with a UTF-8 subject; callback stops
  early and the next command still works (rest drained); 500 -> retried as XOVER; 423 -> 0
  entries, success; a line with 5 fields: `nntp_over_parse` gives EINVAL and `nntp_over`
  skips that line and goes on (a bad server line must not lose the page).
- ARTICLE: a body line `..hidden` comes out `.hidden`; a lone `..` becomes `.`; 430 -> ENOENT;
  over `max` -> EMSGSIZE, connection still usable.
- LIST ACTIVE: `max` = 2 of 5 entries stops after 2, the next command works.
- POST: 340 then 240; the sent body has a leading `.` doubled and ends `\r\n.\r\n`; bare LF sent
  as CRLF; 441 -> EIO with the text; 440 -> EPERM; `!can_post` -> EPERM without sending.
- Server closes mid-reply -> EIO; silence -> ETIMEDOUT; cancel fd -> ECANCELED.
- `mconn_implicit_tls` true for 563.

### Program pure parts (17.20b)
- newsrc: round trip of `a: 1-5,7`, `b! 1-3`, an `options -n` line and a blank line; mark 6
  joins `1-7`; unmark 3 splits `1-2,4-7`; unread count of low 1 high 10 with `1-7` is 3; a
  group absent from the file is unsubscribed with nothing read; a malformed range is dropped
  and the rest of the line kept.
- threads: reply chain A <- B <- C; C whose References name an unknown id first and B last -> B;
  a missing parent (only grandparent present) -> grandparent; a cycle -> both roots; root order
  by newest descendant.
- article: plain 8bit UTF-8; Latin-1 with charset; QP; multipart/mixed with text/plain and an
  image -> text and N = 1; multipart/alternative picks text/plain; yEnc block replaced; uuencode
  block replaced; text with `>` and `>>` -> blockquotes; Markdown characters (`*_#[` and leading
  digits with `.`) escaped; encoded-word subject decoded.
- post: `Followup-To` wins; `poster` refused; `Re: Re: x` stays; long References trimmed under
  998 bytes keeping the first and last ids.

### Board (17.20c-d)
`usenet.t` as above. Real server (Eternal September account): by hand, listed in `COVERAGE.md`.

## Open
- The default server is fixed in the decision; whether Eternal September is still running in
  2026 is checked by hand in 17.20c (if not, pick another free text server and say so).
- The program's stack and peak heap are unmeasured (as mail).
- Big groups: 200 overview lines of ~300 bytes each are ~60 KB of PSRAM plus the tree; no limit
  beyond `page` (max 1000 in Options).
